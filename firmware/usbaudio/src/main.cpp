// LEET-Modular - USB test firmware (usbaudio)
//
// Bench tool to measure the hardware I/O paths of a card:
//   - OUT0/OUT1 (DAC + op-amp buffer): the card generates a tone / DC
//     offset, the PC soundcard records the output, the script measures
//     offset / gain / SNR / THD.
//   - IN1 (ADC + input buffer): the PC soundcard injects a signal, the
//     card streams the ADC samples over USB CDC.
//   - pots: reference values (P command).
//
// IN0 is NOT measurable in this firmware: PA0 is USB D+. The input
// section is symmetric on the PCB, so IN1 is representative (noted in
// the report). v2: measure IN0 with a USB pause/resume.
//
// Clocks: system 96 MHz (HXTAL PLL), USB 48 MHz (CKUSB = PLL/2),
// audio 48 kHz (TIMER6 = 96 MHz / 2000, exact).
//
// USB CDC protocol (text lines, \n terminated):
//   G <freq_Hz> <dBfs> <s|sq|sa|tr>   tone on OUT0+OUT1
//   V <mV>                            DC offset on OUT0+OUT1
//   S                                 silence (0 V)
//   D 1|0                             start/stop the IN1 stream
//                                     (16-bit LE samples @ 48 kHz)
//   P                                 pot values
//   R                                 read the calibration page
//   W <56 hex>                        write the calibration page
//   B 0|1                             backlight off/on (off at boot)
//   ID                                identify
// Replies: "OK <cmd> ...\n" or "ERR <cmd> <reason>\n".
// The D 1 stream is raw 16-bit LE samples, no framing. The first byte is
// emitted ~100 ms AFTER the "OK D 1\n" ack (arm window, discarded): the PC
// reads the ack, sleeps > 100 ms, and its first byte read is sample 0, so
// the 2-byte pairing is unambiguous (the raw stream has no sync marker).
//
// Calibration page (W/R): 0x0801F800, 7 words, see CAL_* below.
// Written during bench measurement; read at boot by the product
// firmware (firmware/generic) and applied as per-card compensation.

// --- firmware versioning -----------------------------------------------------
// Bumped on every flashable change. Shown on the TFT at boot AND in the ID
// reply, so the exact image running on a card can be confirmed visually
// (independent of USB) and over the wire.
//   UA.1.0.0  initial CDC bench tool
//   UA.1.0.1  + G parser fix (multi-arg)
//   UA.1.0.2  + TX deadlock fix (packet_sent)
//   UA.1.0.3  + DMA channel enable (ADC was all-zero)
//   UA.1.0.4  + stream "byte-order" fix (actually a probe misalignment
//              phantom - reverted in UA.1.0.7)
//   UA.1.0.5  + stream arm window (sample-boundary start)
//   UA.1.0.6  + TFT version banner
//   UA.1.0.7  + byte-swap REMOVED: the DFIFO emits bytes in memory order,
//              so the raw (unswapped) sample puts the wire in little-endian
//   UA.1.0.8  + TIMER6 rate fix: GD32 counts 0..ARR and divides by PSC+1,
//              so prescaler 1999/period 1 was 96M/2000/2 = 24 kHz, not
//              48 (tones came out at half frequency). prescaler = 999.
//   UA.1.0.9  + backlight OFF at boot (noise floor test) + "B 0|1" command
//              to toggle it at runtime (A/B without reflashing).
//   UA.1.0.10 + calibration page v2: gain Q14 signed (16384 = 1.0) instead of
//              Q15 — a Q15 factor > 1.0 (needed to compensate a measured gain
//              < 1.0) does not fit in -1.0..+1.0.
//   UA.1.0.11 + ADC clock set to CKAPB2/8 (12 MHz) to match the product
//              firmware (13.5 MHz). Test of the "slow ADC clock is the noise
//              source" hypothesis: the product runs 13.5 MHz and measures
//              ~60 mV on the shorted IN1, while this firmware at the 48 MHz
//              reset default (3x over the 14 MHz spec!) measured ~5.5 mV.
//              RESULT: 5.48 -> 32 mV. Confirmed: the ADC clock is the main
//              noise source. (A 108 MHz core is NOT possible here: the USB
//              clock is CK_PLL/2 and must stay at 48 MHz, so the PLL is
//              pinned at 96.)
//              Also confirmed by this build's capture (240000 samp / 5 s =
//              48.000 kHz): TIMER6 runs at 2x APB1 = 96 MHz, like STM32F1.
//   UA.1.0.12 + audio rate 22.222 kHz (was 48): isolates the last remaining
//              difference vs the product firmware, whose 44.4 kHz timer
//              config silently runs at 22.2 kHz (formula forgot the
//              divide-by-period+1).
#define FW_VERSION "UA.1.0.12"

extern "C" {
#include "gd32vf103.h"
#include "drv_usb_hw.h"
#include "cdc_acm_core.h"
}
#include "drivers/adc.h"
#include "drivers/dac.h"
#include "drivers/spi.h"
#include "drivers/display.h"
#include "drivers/SysTick.h"
#include "modules/vco_gen.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

// --- globals provided by cdc_acm_core.c ----------------------------------
extern volatile uint8_t  packet_sent;
extern volatile uint8_t  packet_receive;
extern volatile uint32_t receive_length;
extern uint8_t usb_data_buffer[];

// USB device instance (used by the ISR in gd32vf103_it.c and the USBFS driver)
usb_core_driver USB_OTG_dev;

// --- hardware objects ------------------------------------------------------
static adc     ADC;
static dac     DACS;
static vco_gen GEN;
SysTick  stk;      // 64-bit core timer (display.cpp uses it via extern)
spi      SPI;      // SPI1 -> ST7789 TFT
display  Display;

// --- IN1 stream ring (ISR -> main loop) ------------------------------------
#define RING_SIZE 1024            // power of two, 21.3 ms @ 48 kHz
static uint16_t ring[RING_SIZE];
static volatile uint32_t ringHead = 0;   // written by the audio ISR
static uint32_t ringTail = 0;            // advanced by the main loop
static volatile uint8_t streamOn = 0;    // ring filling (since D 1)
static volatile uint8_t streamTxOn = 0;  // actually transmitting (after arm delay)
static volatile uint32_t armTicks = 0;
// after "OK D 1\n" the first stream byte must start exactly on a sample
// boundary, but the PC cannot tell where the ack ends and the stream
// begins. So the stream output is delayed by STREAM_ARM_TICKS: the PC
// reads the ack, sleeps longer, and its first byte read IS the first
// stream sample (the ring content of the arm window is discarded)
#define STREAM_ARM_TICKS 4800U            // 100 ms @ 48 kHz
static uint16_t streamBuf[512];          // 1024 B chunk

// --- USB text TX (one outstanding message at a time) -----------------------
static uint8_t  txBuf[160];
static uint32_t txLen = 0;
static volatile uint8_t txPending = 0;

static void msg_send(const char *s)
{
    uint32_t len = strlen(s);
    if (len > sizeof(txBuf)) len = sizeof(txBuf);
    memcpy(txBuf, s, len);
    txLen = len;
    txPending = 1;
}

// --- calibration page --------------------------------------------------------
#define CAL_FLASH_ADDR  0x0801F800U   // second-to-last 1 KB page (last = product config)
#define CAL_MAGIC       0x4C454554U   // "LEET"
// v2 : gain en Q14 signé (16384 = 1.0, plage -2.0..+2.0) — v1 était en Q15
// (32768 = 1.0) et ne pouvait pas stocker un facteur de compensation > 1.0
// (compenser un gain mesuré < 1.0 en exige un).
#define CAL_VERSION     2U
// Page layout (7 words, little-endian in flash):
//   [0] magic
//   [1] version
//   [2] OUT0: offset(int16, LSB) | gain(int16, Q14 signed, 16384 = 1.0)
//   [3] OUT1: offset | gain
//   [4] IN1:  offset | gain
//   [5] IN0:  offset | gain
//   [6] checksum (rotating sum of words 0..5)

// rotating sum (same scheme as the product config page, lib/config.cpp)
static uint32_t cal_sum(uint32_t a, uint32_t b, uint32_t c,
                        uint32_t d, uint32_t e, uint32_t f) {
    uint32_t s = a ;
    s = (s << 3) + (s >> 29) + b ;
    s = (s << 3) + (s >> 29) + c ;
    s = (s << 3) + (s >> 29) + d ;
    s = (s << 3) + (s >> 29) + e ;
    s = (s << 3) + (s >> 29) + f ;
    return s ;
}

static void cmd_read_cal(void)
{
    volatile uint32_t *p = (volatile uint32_t *)CAL_FLASH_ADDR ;
    char r[80];
    int off = snprintf(r, sizeof(r), "OK R");
    for (int i = 0; i < 7; i++)
        off += snprintf(r + off, sizeof(r) - (size_t)off, " %08lX", (unsigned long)p[i]);
    r[off++] = '\n';
    r[off] = 0;
    msg_send(r);
}

static void cmd_write_cal(const char *hex)
{
    if (strlen(hex) != 56) { msg_send("ERR W len\n"); return; }
    uint32_t w[7];
    for (int i = 0; i < 7; i++) {
        char t[9];
        memcpy(t, hex + i * 8, 8);
        t[8] = 0;
        w[i] = (uint32_t)strtoul(t, 0, 16);
    }
    if (w[0] != CAL_MAGIC) { msg_send("ERR W magic\n"); return; }
    if (w[1] != CAL_VERSION) { msg_send("ERR W ver\n"); return; }
    if (w[6] != cal_sum(w[0], w[1], w[2], w[3], w[4], w[5])) { msg_send("ERR W csum\n"); return; }

    // Flash write: the CPU stalls on flash fetches for the whole page
    // erase (tens of ms) - the audio freezes and the USB ISRs are
    // blocked. The PC script must not have a USB transfer pending
    // while this runs (it sleeps after sending W, then reads the ack).
    fmc_unlock() ;
    fmc_flag_clear(FMC_FLAG_END) ;
    fmc_flag_clear(FMC_FLAG_WPERR) ;
    fmc_flag_clear(FMC_FLAG_PGERR) ;

    fmc_page_erase(CAL_FLASH_ADDR) ;
    fmc_flag_clear(FMC_FLAG_END) ;
    fmc_flag_clear(FMC_FLAG_WPERR) ;
    fmc_flag_clear(FMC_FLAG_PGERR) ;

    for (int i = 0; i < 7; i++) {
        fmc_word_program(CAL_FLASH_ADDR + i * 4, w[i]) ;
        fmc_flag_clear(FMC_FLAG_END) ;
    }

    fmc_lock() ;
    msg_send("OK W\n");
}

// --- command handling ---------------------------------------------------------
// amplitude in LSB for a level in dBFS: 1920 * 10^(db/20), db = 0..-60
// (0 dBFS = 1920 LSB = 10 V peak = DAC full scale, 192 LSB/V)
static const uint16_t dbAmp[61] = {
    1920, 1711, 1525, 1359, 1211, 1079, 962, 858, 764, 681,   // 0..-10
    607, 542, 482, 430, 383, 342, 304, 271, 242, 215,         // -11..-20
    192, 171, 152, 136, 121, 108, 96, 86, 76, 68,             // -21..-30
    61, 54, 48, 43, 38, 34, 30, 27, 24, 22,                   // -31..-40
    19, 17, 15, 14, 12, 11, 10, 9, 8, 7,                      // -41..-50
    6, 5, 5, 4, 4, 3, 3, 3, 2, 2,                             // -51..-60
    2
};

static void process_cmd(const char *line)
{
    // cmd = first token, arg = the rest of the line (G has 3 arguments)
    char cmd[8] = {0}, arg[120] = {0};
    const char *sp = line;
    while (*sp && *sp != ' ') sp++;
    if (*sp) {
        size_t n = (size_t)(sp - line);
        if (n >= sizeof(cmd)) n = sizeof(cmd) - 1;
        memcpy(cmd, line, n);
        cmd[n] = 0;
        while (*sp == ' ') sp++;
        snprintf(arg, sizeof(arg), "%s", sp);
    } else {
        snprintf(cmd, sizeof(cmd), "%s", line);
    }

    if (!strcmp(cmd, "G")) {
        uint32_t hz = 0; int db = 0; char wave[4] = {0};
        if (sscanf(arg, "%lu %d %3s", (unsigned long *)&hz, &db, wave) == 3 &&
            hz >= 1 && hz <= 24000 && db >= -60 && db <= 0) {
            GEN.setFreqHz(hz);
            if      (!strcmp(wave, "s"))  GEN.mode = GEN_SINE;
            else if (!strcmp(wave, "sq")) GEN.mode = GEN_SQUARE;
            else if (!strcmp(wave, "sa")) GEN.mode = GEN_SAW;
            else if (!strcmp(wave, "tr")) GEN.mode = GEN_TRIANGLE;
            else { msg_send("ERR G wave\n"); return; }
            GEN.ampLSB = dbAmp[-db];
            char r[48];
            snprintf(r, sizeof(r), "OK G %lu %d %s\n", (unsigned long)hz, db, wave);
            msg_send(r);
        } else {
            msg_send("ERR G args\n");
        }
    }
    else if (!strcmp(cmd, "V")) {
        long mv = strtol(arg, 0, 10);
        if (mv >= -10000 && mv <= 10000) {
            GEN.mode = GEN_DC;
            GEN.dcLSB = (int32_t)(mv * 192L / 1000L);   // 192 LSB/V
            char r[32];
            snprintf(r, sizeof(r), "OK V %ld\n", mv);
            msg_send(r);
        } else {
            msg_send("ERR V range\n");
        }
    }
    else if (!strcmp(cmd, "S")) {
        GEN.mode = GEN_SILENCE;
        msg_send("OK S\n");
    }
    else if (!strcmp(cmd, "D")) {
        long on = strtol(arg, 0, 10);
        if (on == 1) {
            ringHead = 0;
            ringTail = 0;
            armTicks = 0;
            streamTxOn = 0;
            streamOn = 1;   // ISR arms the TX after STREAM_ARM_TICKS
            msg_send("OK D 1\n");
        } else if (on == 0) {
            streamOn = 0;
            streamTxOn = 0;
            msg_send("OK D 0\n");
        } else {
            msg_send("ERR D arg\n");
        }
    }
    else if (!strcmp(cmd, "P")) {
        char r[48];
        snprintf(r, sizeof(r), "OK P %d %d %d\n", ADC.anAvg[2], ADC.anAvg[3], ADC.anAvg[4]);
        msg_send(r);
    }
    else if (!strcmp(cmd, "B")) {
        long on = strtol(arg, 0, 10);
        if (on == 1) {
            Display.BLKHigh();
            msg_send("OK B 1\n");
        } else if (on == 0) {
            Display.BLKLow();
            msg_send("OK B 0\n");
        } else {
            msg_send("ERR B arg\n");
        }
    }
    else if (!strcmp(cmd, "ID")) {
        char idline[64];
        snprintf(idline, sizeof(idline),
                 "OK ID LEET-USBAUDIO %s 96MHz 22.222kHz\n", FW_VERSION);
        msg_send(idline);
    }
    else if (!strcmp(cmd, "R")) {
        cmd_read_cal();
    }
    else if (!strcmp(cmd, "W")) {
        cmd_write_cal(arg);
    }
    else {
        msg_send("ERR cmd\n");
    }
}

static char cmdBuf[128];
static uint16_t cmdLen = 0;

// pull the received bytes into the command line (usb_data_buffer is stable
// until cdc_acm_data_receive re-arms the OUT endpoint)
static void pull_cmd(void)
{
    for (uint32_t i = 0; i < receive_length; i++) {
        char c = (char)usb_data_buffer[i];
        if (c == '\n') {
            if (cmdLen) {
                cmdBuf[cmdLen] = 0;
                cmdLen = 0;
                process_cmd(cmdBuf);
            }
        } else if (c != '\r') {
            if (cmdLen < sizeof(cmdBuf) - 1)
                cmdBuf[cmdLen++] = c;
        }
    }
}

// --- hardware init -------------------------------------------------------------

static void rcu_config(void)
{
    rcu_periph_clock_enable(RCU_GPIOA);
    rcu_periph_clock_enable(RCU_GPIOB);
    rcu_periph_clock_enable(RCU_GPIOC);
    rcu_periph_clock_enable(RCU_ADC0);
    rcu_periph_clock_enable(RCU_DAC);
    rcu_periph_clock_enable(RCU_DMA0);
    // UA.1.0.11: ADC clock = CKAPB2/8 = 96/8 = 12 MHz, matching the product
    // firmware (108/8 = 13.5 MHz). Previously left at the reset default
    // CKAPB2/2 = 48 MHz (3x over the datasheet 14 MHz max).
    rcu_adc_clock_config(RCU_CKADC_CKAPB2_DIV8);
}

static void gpio_config(void)
{
    // PA0/PA1 = USBFS D+/D- : fixed pins, NO GPIO config (must not be touched)
    gpio_init(GPIOA, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, GPIO_PIN_3);  // IN1 (ADC ch3)
    gpio_init(GPIOA, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, GPIO_PIN_4);  // OUT0 (DAC0)
    gpio_init(GPIOA, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, GPIO_PIN_5);  // OUT1 (DAC1)
    gpio_init(GPIOA, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, GPIO_PIN_6);  // pot UR (ch6)
    gpio_init(GPIOA, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, GPIO_PIN_7);  // pot LR (ch7)
    gpio_init(GPIOB, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, GPIO_PIN_0);  // pot LL (ch8)
    gpio_init(GPIOC, GPIO_MODE_OUT_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_13); // red LED: USB configured
    gpio_init(GPIOA, GPIO_MODE_OUT_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_2);  // blue LED: streaming (PA1 = USB D-, not usable)
}

static void dma_config(void)
{
    // ADC0 -> anRaw[], 5 x 16-bit, circular (same as the product firmware)
    dma_parameter_struct p;
    dma_deinit(DMA0, DMA_CH0);
    p.periph_addr  = (uint32_t)(&ADC_RDATA(ADC0));
    p.periph_inc   = DMA_PERIPH_INCREASE_DISABLE;
    p.memory_addr  = (uint32_t)(ADC.anRaw);
    p.memory_inc   = DMA_MEMORY_INCREASE_ENABLE;
    p.periph_width = DMA_PERIPHERAL_WIDTH_16BIT;
    p.memory_width = DMA_MEMORY_WIDTH_16BIT;
    p.direction    = DMA_PERIPHERAL_TO_MEMORY;
    p.number       = 5;
    p.priority     = DMA_PRIORITY_HIGH;
    dma_init(DMA0, DMA_CH0, &p);
    dma_circulation_enable(DMA0, DMA_CH0);
    dma_channel_enable(DMA0, DMA_CH0);   // REQUIRED: dma_init does not enable the channel
}

static void audio_timer_init(void)
{
    // TIMER6 @ 48 kHz: 96 MHz / 2000, exact.
    // GD32 convention: the counter runs 0..period (period+1 counts) and the
    // prescaler divides by (prescaler+1), so 48 kHz = 96M / 1000 / 2.
    // (TRGO = update event -> DAC0/DAC1 hardware trigger, one conversion per
    // audio sample, zero software jitter, both channels at the same instant.)
    rcu_periph_clock_enable(RCU_TIMER6);

    timer_parameter_struct p;
    timer_deinit(TIMER6);
    timer_struct_para_init(&p);
    // UA.1.0.12 test: 96 MHz / 2160 / 2 = 22.222 kHz, matching the product
    // firmware's effective audio rate (its "44.4 kHz" config actually runs
    // at 108 MHz / 2431 / 2 = 22.2 kHz - the period+1 division is missing
    // from the formula, see generic/src/drivers/timer.cpp).
    p.prescaler = 2159;            // 96 MHz / 2160 / 2 = 22.222 kHz
    p.alignedmode = TIMER_COUNTER_EDGE;
    p.counterdirection = TIMER_COUNTER_UP;
    p.period = 1;
    TIMER_CTL1(TIMER6) = (TIMER_CTL1(TIMER6) & ~(uint32_t)TIMER_CTL1_MMC)
                       | (uint32_t)TIMER_TRI_OUT_SRC_UPDATE;
    p.clockdivision = TIMER_CKDIV_DIV1;
    p.repetitioncounter = 0;
    timer_init(TIMER6, &p);
    timer_interrupt_enable(TIMER6, TIMER_INT_UP);
    timer_enable(TIMER6);
    // level 2 (above the USB ISR at level 1): the audio clock must not
    // be delayed by USB activity
    eclic_irq_enable(TIMER6_IRQn, 2, 0);
}

// --- audio ISR @ 48 kHz ---------------------------------------------------------
extern "C" void TIMER6_IRQHandler(void)
{
    if (timer_interrupt_flag_get(TIMER6, TIMER_INT_UP) == SET)
        timer_interrupt_flag_clear(TIMER6, TIMER_INT_UP);

    // generate + convert (DAC latches, TIMER6 TRGO converts at the tick)
    uint16_t s = GEN.gen();
    DACS.dac_out(s, s);

    // average the last ADC conversion + trigger the next one
    ADC.update();

    // stream IN1 to the USB ring (armed STREAM_ARM_TICKS after D 1, so the
    // first byte out on the wire starts exactly on a sample boundary)
    if (streamOn) {
        if (!streamTxOn) {
            if (++armTicks >= STREAM_ARM_TICKS) {
                streamTxOn = 1;
                ringTail = ringHead;   // discard the arm window
            }
        }
        ring[ringHead & (RING_SIZE - 1)] = ADC.anRaw[1];
        ringHead++;
    }
}

// --- boot screen: version banner -------------------------------------------------
// The TFT is the ground truth for "which image is running on THIS card":
// it is independent of USB, so it is immune to the cable/port/card
// confusion that made the DFU flashes ambiguous.
static void show_version_screen(void)
{
    char line[40];
    uint16_t fg = RGBToWord(255, 255, 255);
    uint16_t bg = RGBToWord(0, 0, 0);
    Display.putStr("LEET-USBAUDIO", 12, 24, fg, bg);
    snprintf(line, sizeof(line), "FW: %s", FW_VERSION);
    Display.putStr(line, 16, 56, fg, bg);
    snprintf(line, sizeof(line), "BUILD: %s", __DATE__);
    Display.putStr(line, 36, 88, fg, bg);
    Display.putStr("96MHz / 48kHz / CDC", 34, 120, fg, bg);
    Display.putStr("bench tool", 75, 168, fg, bg);
}

// --- main -------------------------------------------------------------------------
int main(void)
{
    eclic_global_interrupt_enable();
    eclic_priority_group_set(ECLIC_PRIGROUP_LEVEL2_PRIO2);

    rcu_config();
    gpio_config();

    // TFT version banner (ground truth for "which image is on this card").
    // The screen stays on the version for the whole session: this is a
    // bench tool, there is no other UI.
    SPI.begin();
    stk.begin(1000);
    Display.begin(&SPI);
    show_version_screen();
    Display.BLKLow();   // backlight OFF for noise-floor measurements
                       // (the backlight adds ~25 % to the IN1 noise).
                       // "B 1" turns it back on (e.g. to read the banner;
                       // the version is also in the ID reply).

    // USB (96 MHz system -> CKUSB = PLL/2 = 48 MHz)
    usb_rcu_config();
    usb_timer_init();      // TIMER2, used by usb_mdelay (ADC init settling)
    usb_intr_config();

    dma_config();
    ADC.init();
    DACS.init();
    audio_timer_init();

    // USB device (descriptors live in cdc_acm_core.c)
    USB_OTG_dev.dev.desc.dev_desc    = (uint8_t *)&device_descriptor;
    USB_OTG_dev.dev.desc.config_desc = (uint8_t *)&configuration_descriptor;
    USB_OTG_dev.dev.desc.strings     = usbd_strings;
    usbd_init(&USB_OTG_dev, USB_CORE_ENUM_FS, &usbd_cdc_cb);

    while (1) {
        if (USBD_CONFIGURED == USB_OTG_dev.dev.cur_status) {
            gpio_bit_set(GPIOC, GPIO_PIN_13);      // red: USB configured
            if (packet_receive) {
                pull_cmd();                        // usb_data_buffer -> cmdBuf
                cdc_acm_data_receive(&USB_OTG_dev); // re-arm the OUT endpoint
            }
            if (packet_sent) {
                // pick the next chunk to send (only consume the flag when a
                // transfer actually starts - the flag is set by the driver
                // when the previous IN transfer completes)
                uint8_t *txp = 0;
                uint16_t txl = 0;
                if (txPending) {
                    txPending = 0;
                    txp = txBuf;
                    txl = (txLen > sizeof(txBuf) - 1) ? (uint16_t)(sizeof(txBuf) - 1) : (uint16_t)txLen;
                } else if (streamTxOn) {
                    uint32_t avail = ringHead - ringTail;
                    if (avail >= 32) {
                        uint32_t n = avail > 512 ? 512 : avail;
                        if (n & 1) n--;   // keep n*2 a multiple of 4 (FIFO is word-written)
                        for (uint32_t i = 0; i < n; i++) {
                            // The USBFS DFIFO emits the 32-bit FIFO word in
                            // memory order (low address byte first), so the
                            // raw little-endian sample arrives on the wire
                            // as low-byte-first = the documented LE.
                            // (No byte-swap: verified byte-by-byte on the wire.)
                            streamBuf[i] = ring[ringTail & (RING_SIZE - 1)];
                            ringTail++;
                        }
                        txp = (uint8_t *)streamBuf;
                        txl = (uint16_t)(n * 2);
                    }
                }
                if (txp) {
                    packet_sent = 0;
                    usbd_ep_send(&USB_OTG_dev, CDC_ACM_DATA_IN_EP, txp, txl);
                }
            }
        } else {
            gpio_bit_reset(GPIOC, GPIO_PIN_13);
        }
        gpio_bit_write(GPIOA, GPIO_PIN_2,
                       streamTxOn ? SET : RESET);         // blue: streaming
    }
}
