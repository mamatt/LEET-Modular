// ***********************************************************************************
// LEET modular - a versatile, easy to build, affordable and powerful eurorack module!
// ***********************************************************************************

// todo:
// * integrate midi to cv code
// * implement s&h
// * implement vca, attenuverter etc
// * transparent image for dual color intro
// * rainbow intro?
// * why is one ouput affecting the other in calibration manual cv? (variations in AD or vcc -> pots?)
// * improve potentiometer calibration
// * design and print dual attenuated output (with improved clip)

// done:
// * move generated contents (python scripts) to external files (with .h)
// * clean up code 
// * implement vcf and a few different filters
// * implement primitive delay
// * add dead zone for pot controling ammount of modulation
// * add logo for playback
// * invert tempo for playback
// * fix levels for am (enabling folding)
// * color code cv and pot levels
// * fix voltage levels for osc, adsr etc (not 20VPP)
// * implement adsr
// * add boot image
// * improve vco implementation (new menu with am,fm etc)
// * change AD range (amplification to allow 16 steps between each note (10V @1920 instead of 2048))
// * replace qLut with function (divide AD to get index)
// * switch to float xStep? (incl LUTs)
// * add quantization for cv-in
// * add pulsewidth for squarewave
// * add icons to modes
// * clean up code in modules
// * implement tft menu system with encoder interrupt
// * implement potentiometer filtering (running average)
// * replace waveform with 16 bit position (0-65534)
// * implement reliable rotation encoder support
// * implement ADC DMA reading
// * implement tmrIRQ for playback @ 44.1kHz
// * update spi and display to support 240x240 tft with st7789 driver
// * verify ADC resolution
// * optimize display update (remove flickering)
// note: calibration values for unconnected input (potentiometer calibration): 3238 // target 2473

//=====================================================================================================
// Config Section
//=====================================================================================================

// Which PBC 
// #define pcb_version 0 // the first 3dpcb version
#define pcb_version 1 // the first pcb version, marked rev 1 (menu and P2,P3 direction changed)

// pathThru IN1 -> OUT1 to easily duplicate CV in
#define  CVOut 0 

// Default mode at startup, see the list in modes.h 
#define defaultMain modeVCA
#define defaultSub  mode_VCA

#define version "MT.1.3.2"
#define hw_version "1.0" // rev1 PCB (pcb_version 1)
//=====================================================================================================
// End Config Section
//=====================================================================================================

/*  potentiometer and I/O mapping
    R  P2
    P4 P3
    C0 C1
    D0 D1
*/

// Encode wiring 
#if (pcb_version == 0)
  #define cw 'W'
  #define cc 'C'
#else
  #define cw 'C'
  #define cc 'W'
#endif

#include <stdio.h>

#include "drivers/SysTick.h"
#include "drivers/display.h"
#include "drivers/spi.h"
#include "drivers/timer.h"
#include "drivers/encoder.h"
#include "drivers/adc.h"
#include "drivers/dac.h"


#include "res/modes.h"
#include "res/colors.h"
#include "res/images.h"

#include "modules/module_vco.h"
#include "modules/module_noise.h"
#include "modules/module_vcf.h"
#include "modules/module_env.h"
#include "modules/module_delay.h"
#include "modules/module_vca.h"
#include "modules/module_lfo.h"
#include "modules/module_cal.h"
#include "modules/module_phaser.h"
#include "modules/module_chorus.h"

#include "lib/menu.h"
#include "lib/scope.h"
#include "lib/config.h"
#include "lib/calpage.h"

extern "C" { 
  #include "gd32vf103.h" 
}

timer Timer;
SysTick stk;
display Display;
spi SPI;
encoder Encoder;
adc ADC;
dac DACS ;
menu Menu;

module_vco vco;
module_noise noise;
module_vcf vcf;
module_env env;
module_delay delay;
module_vca vca ;
module_lfo lfo ;
module_cal cal ;
module_phaser phaser ;
module_chorus chorus ;

scope ch0(chan0Color);
scope ch1(chan1Color);
scope ch0old(blackColor);
scope ch1old(blackColor);

// hard coded song CV levels for debug purposes
/* const uint16_t song[] = {2458, 2526, 2577, 2662, 2731, 2577, 2662, 2731,
                         2458, 2526, 2577, 2662, 2731, 2577, 2662, 2731,
                         2458, 2492, 2611, 2697, 2748, 2611, 2697, 2748,
                         2458, 2492, 2611, 2697, 2748, 2611, 2697, 2748,
                         2441, 2492, 2577, 2697, 2748, 2577, 2697, 2748,
                         2441, 2492, 2577, 2697, 2748, 2577, 2697, 2748}; */



volatile int dispPos = 0; // counter for scope column (update screen when dispPos == 240)
uint8_t scopeTrig = 0;    // flag to init scope sampling
uint8_t cvOut = CVOut ;   // use dac0 as cv for vco?

// manual save (encoder long press): the ISR sets saveRequested, the main loop
// runs the whole sequence (fade, flash write, fade, message). uiLocked masks
// the encoder for the duration of the sequence.
config cfg ;
calpage calp ;                 // per-card I/O compensation (page 0x0801F800)
volatile uint8_t gCompIn = 1 ; // 0 = input compensation disabled (rms A/B test)
volatile uint8_t saveRequested = 0 ;
volatile uint8_t compSaveRequested = 0 ; // self-cal comp page write (Cal mode)
volatile uint8_t uiLocked      = 0 ;



void rcu_config(void)
{
  rcu_periph_clock_enable(RCU_AF); // GPIO IRQ
  rcu_periph_clock_enable(RCU_GPIOA);
  rcu_periph_clock_enable(RCU_ADC0);
  rcu_periph_clock_enable(RCU_DAC);
  rcu_periph_clock_enable(RCU_DMA0);
  // ADC clock = CKAPB2/2 = 96MHz/2 = 48 MHz. Bench data (see
  // documentation/diagnostic_bruit_C1_2026-12-13.md): the 48 MHz ADC is the
  // cleanest by far (5.5 mV on the shorted IN1 vs ~30-60 mV at 12-13.5 MHz).
  // It is 3.4x over the datasheet 14 MHz max, but the whole usbaudio fleet
  // has been measured at this rate for days with no conversion errors.
  rcu_adc_clock_config(RCU_CKADC_CKAPB2_DIV2);
}

void gpio_config(void)
{
  gpio_init(GPIOA, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, GPIO_PIN_0);     // ADC ch0
  gpio_init(GPIOA, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, GPIO_PIN_3);     // ADC ch1
  gpio_init(GPIOA, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, GPIO_PIN_6);     // ADC pot UR
  gpio_init(GPIOA, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, GPIO_PIN_7);     // ADC pot LR
  gpio_init(GPIOB, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, GPIO_PIN_0);     // ADC pot LL
  gpio_init(GPIOA, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, GPIO_PIN_4);     // DAC ch0
  gpio_init(GPIOA, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, GPIO_PIN_5);     // DAC ch1
  gpio_init(GPIOB, GPIO_MODE_IPU, GPIO_OSPEED_50MHZ, GPIO_PIN_5);     // rotary enc A
  gpio_init(GPIOB, GPIO_MODE_IPU, GPIO_OSPEED_50MHZ, GPIO_PIN_6);     // rotary enc B
  gpio_init(GPIOB, GPIO_MODE_IPU, GPIO_OSPEED_50MHZ, GPIO_PIN_4);     // rotary enc C
  gpio_init(GPIOC, GPIO_MODE_OUT_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_13); // red LED
  gpio_init(GPIOA, GPIO_MODE_OUT_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_1);  // green LED
  gpio_init(GPIOA, GPIO_MODE_OUT_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_2);  // blue LED
}

void dma_config(void)
{
  /* ADC_DMA_channel configuration */
  dma_parameter_struct dma_data_parameter;
  /* ADC DMA_channel configuration */
  dma_deinit(DMA0, DMA_CH0);
  /* initialize DMA single data mode */
  dma_data_parameter.periph_addr = (uint32_t)(&ADC_RDATA(ADC0));
  dma_data_parameter.periph_inc = DMA_PERIPH_INCREASE_DISABLE;
  dma_data_parameter.memory_addr = (uint32_t)(&ADC.anRaw);
  dma_data_parameter.memory_inc = DMA_MEMORY_INCREASE_ENABLE;
  dma_data_parameter.periph_width = DMA_PERIPHERAL_WIDTH_16BIT;
  dma_data_parameter.memory_width = DMA_MEMORY_WIDTH_16BIT;
  dma_data_parameter.direction = DMA_PERIPHERAL_TO_MEMORY;
  dma_data_parameter.number = 5;
  dma_data_parameter.priority = DMA_PRIORITY_HIGH;
  dma_init(DMA0, DMA_CH0, &dma_data_parameter);
  dma_circulation_enable(DMA0, DMA_CH0);
  /* enable DMA channel */
  dma_channel_enable(DMA0, DMA_CH0);
}

void addScope(uint16_t c0, uint16_t c1, uint8_t trig)
{
  if (dispPos < 240)
  {
    if (dispPos > 0 || trig == 1)
    {
      ch0.insert((4095 - c0) / 64);
      ch1.insert((4095 - c1) / 64);
      dispPos++;
    }
  }
}

// Small value bar for the generic pot / I/O readout (same style as the
// pot cal bar: dark track, colored fill, white position marker).
// val 0..4095. The 40x16 cell is cleared black first.
void drawValueBar(display &Display, uint16_t x, uint16_t y,
                  uint16_t val, uint16_t col)
{
  const uint16_t w = 36, h = 10 ;
  const uint16_t track = RGBToWord(0x40, 0x40, 0x40) ;
  Display.fillRectangle(x, y, 40, 16, blackColor) ;
  Display.fillRectangle(x, y + 3, w, h, track) ;
  uint16_t fw = (uint32_t)val * w / 4095 ;
  if (fw > 0) Display.fillRectangle(x, y + 3, fw, h, col) ;
  Display.fillRectangle(x + (uint32_t)val * w / 4095, y + 1, 2, h + 4,
                        whiteColor) ;
}

void OnTimer() 
{
  // this is the main loop running @44K
  // it's handling audio processing
  // things should be kept simple and fast here !

  #if (pcb_version == 1)
    ADC.anRaw[2] = 4096 - ADC.anRaw[2]; // pot inverted in this pcb version
    ADC.anRaw[3] = 4096 - ADC.anRaw[3]; // pot inverted in this pcb version
  #endif

  // per-card input compensation (calpage: offset + gain Q14, clamped).
  // Applies to every mode: the jacks then deliver the true voltage.
  // gCompIn = 0 only during the rms A/B "off" window (bench parity: the
  // usbaudio test firmware has no compensation at all). The self-cal
  // sub-modes measure the RAW input (their own card must not bias itself).
  const bool scActive = (Menu.mainMode == modeCalibrate &&
                         Menu.subMode >= mode_sc_in1 && Menu.subMode <= mode_sc_out1) ;
  if (calp.valid && gCompIn && !scActive) {
    ADC.anRaw[0] = calp.applyIn(ADC.anRaw[0], CAL_IN0) ;
    ADC.anRaw[1] = calp.applyIn(ADC.anRaw[1], CAL_IN1) ;
  }

  // static float x;
  //static uint8_t songPos;  // position in song
  //static uint16_t tCount;  // temp for song

  int16_t tmp = 0;
  uint32_t cv2;

  // Handle some config options
  // Quantize
  /* if (moduleMode == mode_quantize) {
    vco.quantized ^= 1;
    moduleMode = prevMode;
  }
  // CV OUT if enable IN0 -> OUT0 to chain modules
  if (moduleMode == mode_cvout) {
    cvOut ^= 1;
    moduleMode = prevMode;
  } */
  
  // here are the core of the things 
  switch (Menu.mainMode) {
    // -------------------------- VCO ------------------------------------
    case modeVCO:
      // 12 sub-modes, see module_vco.h: sine/square/saw/triangle (+fm/pw/morph/3x)
      // IN 0 = note CV, IN 1 = modulation CV (role per sub-mode), pots: Note/Octv/Levl
      tmp = vco.process(Menu.subMode, ADC.anAvg[0], ADC.anRaw[1], ADC.anAvg[3], ADC.anAvg[4], ADC.anAvg[2]) ;
      DACS.dac_out(cvOut ? ADC.anRaw[0] : tmp, tmp);                 // output level on DAC1 & DAC0 if ! cvOut (else CV out on DAC0)
      addScope(ADC.anRaw[1], tmp * 2 - 2048, vco.phaseTrig);         // store levels in scope buffer (amplifies oscillator output 2x)
      break ;


    // -------------------------- Noise ----------------------------------
    case modeNoise:                                     // white noise generator (PRNG)
      tmp = noise.process(ADC.anRaw[0], ADC.anAvg[4], ADC.anRaw[1]) ;  // in0 (gate), level, cv (darken)
      DACS.dac_out(cvOut ? ADC.anRaw[0] : tmp, tmp);    // output level on DAC1 & DAC0 if ! cvOut (else CV out on DAC0)
      addScope(ADC.anRaw[1], tmp * 2 - 2048, 1);        // store levels in scope buffer (amplifies oscillator output 2x)
      break;
    
    // -------------------------- LFO ------------------------------------
    case modeLFO:
      // 10 sub-modes, see module_lfo.h: sine/square/saw/triangle (+fm via IN 1),
      // square duty, tri morph, 3x unison, sync, clock, random
      // IN 0 = rate CV, IN 1 = per sub-mode, pots: Rate/Octv/Levl (level)
      tmp = lfo.process(Menu.subMode, ADC.anAvg[0], ADC.anRaw[1], ADC.anAvg[3], ADC.anAvg[4], ADC.anAvg[2]) ;
      DACS.dac_out(tmp, tmp);                                                   // output level on DAC0 & DAC1
      addScope(ADC.anRaw[1], tmp * 2 - 2048, lfo.phaseTrig);                    // store levels in scope buffer (amplifies output 2x)
      break;

    // -------------------------- VCF ------------------------------------
    case modeVCF:
       // CV 1 (IN 1) modulates the cutoff (smoothed in the VCF module)
       switch(Menu.subMode) {
        case mode_4_pole_moog:                                              // VCF (Voltage Controled Filter)
          tmp = vcf.r4pole1(ADC.anRaw[0], ADC.anAvg[4], ADC.anAvg[3], ADC.anRaw[1]); // sample, cutoff, resonance, cv
          DACS.dac_out(tmp, tmp);                                      // output level on DAC0 & DAC1
          addScope(ADC.anRaw[0], tmp, vcf.phaseTrig);                  // store levels in scope buffer
          break;

        case mode_2_pole:                                           // VCF (Voltage Controled Filter)
          tmp = vcf.r2pole1(ADC.anRaw[0], ADC.anAvg[4], ADC.anAvg[3], ADC.anRaw[1]); // sample, cutoff, resonance, cv
          DACS.dac_out(tmp, tmp);                                      // output level on DAC0 & DAC1
          addScope(ADC.anRaw[0], tmp, vcf.phaseTrig);                  // store levels in scope buffer
          break;


        case mode_test:                                             // VCF (Voltage Controled Filter)
          tmp = vcf.test(ADC.anRaw[0], ADC.anAvg[4], ADC.anAvg[3], ADC.anRaw[1]); // sample, cutoff, resonance, cv
          DACS.dac_out(tmp, tmp);                                   // output level on DAC0 & DAC1
          addScope(ADC.anRaw[0], tmp, vcf.phaseTrig);               // store levels in scope buffer
          break;

       }
      break;

    // -------------------------- VCA ------------------------------------
    case modeVCA:                                                               // VCA (Voltage Controled Amplifier)
      tmp = vca.process(ADC.anRaw[0],ADC.anRaw[1],ADC.anAvg[3],ADC.anAvg[4]) ;  // sample, env (raw: smoothed in VCA), amp, offset
      DACS.dac_out(tmp, tmp);                                                   // output level on DAC0 & DAC1
      addScope(ADC.anRaw[0], tmp , 1);                                          // store levels in scope buffer
      break;

   // -------------------------- Env ------------------------------------
    case modeEnv:
      switch (Menu.subMode) {
        case mode_ADSR:                                                                                  // adsr
          tmp = env.int_adsr(ADC.anRaw[0], ADC.anAvg[2] << 1, ADC.anAvg[4] << 1, ADC.anAvg[3] << 2, 0); // trig, A,D,R,!S
          cv2 = 2048 + (((tmp - 2048) * (ADC.anRaw[1] - 2048)) >> 9);                                    //
          DACS.dac_out(tmp, cv2);                                                                             // output level on DAC0 & DAC1
          break;

        case mode_ADR:                                                                                   // adsr
          tmp = env.int_adsr(ADC.anRaw[0], ADC.anAvg[2] << 1, ADC.anAvg[4] << 1, ADC.anAvg[3] << 2, 1); // trig, A,D,R,!S
          cv2 = 2048 + (((tmp - 2048) * (ADC.anRaw[1] - 2048)) >> 9);                                    //
          DACS.dac_out(tmp, cv2);                                                                             // output level on DAC0 & DAC1
          break;

      } ; break ;

    // -------------------------- Delay ----------------------------------
    case modeDelay:                                                         // Delay
      tmp = delay.delay(ADC.anRaw[0], ADC.anAvg[4], ADC.anAvg[3], ADC.anRaw[1]); // sample, mix, length, cv
      DACS.dac_out(tmp, tmp);                                               // output level on DAC0 & DAC1
      addScope(ADC.anRaw[0], tmp * 2 - 2048, 1);                            // store levels in scope buffer (amplifies oscillator output 2x)
      break;

    // -------------------------- Phaser ---------------------------------
    case modePhaser:                                                        // Phaser (all-pass swept)
      tmp = phaser.process(ADC.anRaw[0], ADC.anAvg[2], ADC.anAvg[4], ADC.anAvg[3], ADC.anRaw[1]); // in0, rate, depth, mix, cv
      DACS.dac_out(tmp, tmp);                                               // output level on DAC0 & DAC1
      addScope(ADC.anRaw[0], tmp * 2 - 2048, 1);                            // store levels in scope buffer (amplifies oscillator output 2x)
      break;

    // -------------------------- Chorus ---------------------------------
    case modeChorus:                                                        // Chorus (stereo, 4 detuned voices, sine swept)
      tmp = chorus.process(ADC.anRaw[0], ADC.anAvg[2], ADC.anAvg[4], ADC.anAvg[3], ADC.anRaw[1]); // in0, rate, time, mix, cv
      DACS.dac_out(tmp, chorus.outR);                                       // stereo: OUT0 = L, OUT1 = R
      addScope(ADC.anRaw[0], tmp * 2 - 2048, 1);                            // store levels in scope buffer (amplifies oscillator output 2x)
      break;

    // -------------------------- Calibration ----------------------------
    case modeCalibrate:                                     // see module_cal.h for the sub-modes
      {
        uint16_t in0 = ADC.anRaw[0], in1 = ADC.anRaw[1] ;   // corrected (if valid page)
        uint16_t rawPot = 0 ;
        if (Menu.subMode >= mode_pot_cal_UR &&              // pot cal: pre rescale value
            Menu.subMode <= mode_pot_cal_LL)                // (rms 13 would read anPotRaw[3] OOB)
          rawPot = ADC.anPotRaw[Menu.subMode - mode_pot_cal_UR] ;

        if (Menu.subMode == mode_rms) {                     // IN level meter: DAC silent
          int32_t c0 = (int32_t)in0 - 2048 ;
          int32_t c1 = (int32_t)in1 - 2048 ;
          // SIGNED square: (uint32_t)c reinterprets a negative sample as a
          // huge unsigned value and c^2 would be ~1.8e19 instead of <= 2048^2
          // - one such sample blows the whole window sum (max ~1.9e11).
          // |c| <= 2048 so c*c fits int32 (max 4194304).
          uint32_t q0 = (uint32_t)(c0 * c0), q1 = (uint32_t)(c1 * c1) ;
          if (cal.rmsPhase == 0) {                          // comp-on window
            cal.rmsS[0] += q0 ; cal.rmsS[1] += q1 ;
            cal.rmsQ[0] += c0 ; cal.rmsQ[1] += c1 ;
            if (++cal.rmsN >= 44400u) {                     // 1 s window done
              cal.rmsN = 0 ;
              for (int ch = 0; ch < 2; ch++) {
                int32_t mean = (int32_t)(cal.rmsQ[ch] / 44400) ;
                int32_t var  = (int32_t)(cal.rmsS[ch] / 44400) - mean * mean ;
                cal.dcLsb[ch]  = mean ;
                cal.rmsVar[ch] = (var < 0) ? 0 : var ;
              }
              cal.rmsS[0] = cal.rmsS[1] = 0 ;
              cal.rmsQ[0] = cal.rmsQ[1] = 0 ;
              cal.rmsDone = 1 ;
            }
          } else {                                          // comp-off window
            cal.rmsS2[0] += q0 ; cal.rmsS2[1] += q1 ;
            cal.rmsQ2[0] += c0 ; cal.rmsQ2[1] += c1 ;
            if (++cal.rmsN2 >= 44400u) {
              cal.rmsN2 = 0 ;
              for (int ch = 0; ch < 2; ch++) {
                int32_t mean = (int32_t)(cal.rmsQ2[ch] / 44400) ;
                int32_t var  = (int32_t)(cal.rmsS2[ch] / 44400) - mean * mean ;
                cal.dcLsb2[ch]  = mean ;
                cal.rmsVar2[ch] = (var < 0) ? 0 : var ;
              }
              cal.rmsS2[0] = cal.rmsS2[1] = 0 ;
              cal.rmsQ2[0] = cal.rmsQ2[1] = 0 ;
              cal.rmsDone2 = 1 ;
            }
          }
          DACS.dac_out(2048, 2048) ;                        // silent
          break ;
        }

        if (Menu.subMode >= mode_sc_in1 && Menu.subMode <= mode_sc_out1) {
          // self cal: raw IN1 over 1 s windows (comp skipped above).
          // in1: one window (jack shorted). out0/out1: two windows, the
          // measured OUT steps 0 V then +1 V (192 LSB) between them.
          // NOTE hardware mapping: faceplate "OUT 0" (jack 7) is wired to
          // DAC1 and "OUT 1" (jack 8) to DAC0 (verified on C2, 16/12). The
          // sub-mode idx follows the FACEPLATE label (user-visible), so the
          // DAC driven here is the opposite one.
          uint8_t  scIdx = Menu.subMode - mode_sc_in1 ;
          uint16_t d0 = 2048, d1 = 2048 ;
          if (cal.scStep == 0) {
            if (scIdx >= 1 && cal.scWin == 1) {             // +1 V window
              if (scIdx == 1) d1 = 2240 ; else d0 = 2240 ;  // OUT0->DAC1, OUT1->DAC0
            }
            cal.scQ += (int32_t)in1 - 2048 ;
            if (++cal.scN >= 44400u) {                      // 1 s window done
              int32_t m = (int32_t)(cal.scQ / 44400) ;
              cal.scQ = 0 ; cal.scN = 0 ;
              if (scIdx == 0) {                             // IN1 short
                cal.scW[0] = m ;
                cal.in1Off = (int16_t)m ;
                cal.in1Ok  = 1 ;
                cal.scStep = 1 ;
              } else {
                cal.scW[cal.scWin] = m ;
                if (cal.scWin == 1) {                       // both windows done
                  int32_t d = cal.scW[1] - cal.scW[0] ;
                  if (d >= 128) {                           // ~0.66 V: real +1 V
                    // slot follows the DAC: faceplate OUT0 = DAC1 -> out1Off,
                    // faceplate OUT1 = DAC0 -> out0Off (see the mapping note
                    // above) - the page slot is the one the audio path applies
                    int16_t *off  = (scIdx == 1) ? &cal.out1Off  : &cal.out0Off  ;
                    int16_t *gain = (scIdx == 1) ? &cal.out1Gain : &cal.out0Gain ;
                    uint8_t  *ok  = (scIdx == 1) ? &cal.out1Ok   : &cal.out0Ok   ;
                    *off  = (int16_t)(cal.scW[0] - (int32_t)cal.in1Off) ;
                    int32_t g = 3145728L / d ;              // 16384*192/d = 1/g_rt
                    if (g > 32767) g = 32767 ;
                    *gain = (int16_t)g ;
                    *ok   = 1 ;
                    cal.scWin  = 0 ;
                    cal.scStep = 1 ;
                  } else {                                  // no cable / dead out
                    cal.scRetry = 1 ;
                    cal.scWin   = 0 ;                        // auto-retry the pair
                  }
                } else {
                  cal.scWin = 1 ;                            // start the +1 V window
                }
              }
            }
          }
          DACS.dac_out(d0, d1) ;
          break ;
        }

        cal.process(Menu.subMode, in0, in1,
                    ADC.anAvg[2], ADC.anAvg[3], ADC.anAvg[4], rawPot) ;
        DACS.dac_out(cal.out0, cal.out1) ;                  // reference level / test tone on DAC0 & DAC1
        addScope(cal.s0, cal.s1, cal.trig) ;                // store levels in scope buffer
      }
      break ;

     /*    case mode_CV_Play:
      tCount++;
      if (tCount < (4095 - ADC.anAvg[2]) * 5)  // genereate trig signal (50% duty)
        cv2 = 3008;                            // 5V trig signal (> 3.3V threshold)
      else                                     // no trig
        cv2 = 2048;                            // 0V
      if (tCount > (4095 - ADC.anAvg[2]) * 10) // playback speed / tempo
      {
        tCount = 0;
        songPos++;
        if (songPos >= 48)
          songPos = 0;
      }
      tmp = song[songPos];            // add pot + quantization?
      DACS.dac_out(tmp, cv2);              // output level on DAC0 & DAC1
      vco.phaseC = 0;                     // DC => 0Hz
      addScope(tmp, cv2, tCount ^ 1); // store levels in scope buffer
      break; */ /*    case mode_CV_Play:
      tCount++;
      if (tCount < (4095 - ADC.anAvg[2]) * 5)  // genereate trig signal (50% duty)
        cv2 = 3008;                            // 5V trig signal (> 3.3V threshold)
      else                                     // no trig
        cv2 = 2048;                            // 0V
      if (tCount > (4095 - ADC.anAvg[2]) * 10) // playback speed / tempo
      {
        tCount = 0;
        songPos++;
        if (songPos >= 48)
          songPos = 0;
      }
      tmp = song[songPos];            // add pot + quantization?
      DACS.dac_out(tmp, cv2);              // output level on DAC0 & DAC1
      vco.phaseC = 0;                     // DC => 0Hz
      addScope(tmp, cv2, tCount ^ 1); // store levels in scope buffer
      break; */

      /* case mode_SnH:                                              // SnH (Sample and Hold)
      tmp = vcf.test(ADC.anRaw[0], ADC.anAvg[4], ADC.anAvg[3]); // sample, cutoff, resonance
      DACS.dac_out(tmp, tmp);                                        // output level on DAC0 & DAC1
      addScope(ADC.anRaw[0], tmp * 2 - 2048, 1);                // store levels in scope buffer (amplifies oscillator output 2x)
      break;
    */
  } ;
  
  // update ADC averages and pull new values 
  ADC.update() ;

  // TODO: check if it can't be moved to the main loop to keep audio loop from jitters
  char encoderValue = Encoder.get() ;
  if (uiLocked)
    encoderValue = 0 ;    // masked during the save sequence (see main loop)
  switch  (encoderValue) {
    case cw : Menu.prev() ; break ;
    case cc : Menu.next() ; break ;
    case 'L' : saveRequested = 1 ; break ;  // 5 s long press -> manual save
    case 'S':
      // in a "pot cal" sub-mode the button captures the pot detent, in a
      // self-cal sub-mode it drives the capture / page write - instead of
      // switching the menu (main <-> sub select)
      if (Menu.mainMode == modeCalibrate && Menu.subMode >= mode_sc_in1 &&
          Menu.subMode <= mode_sc_out1) {
        if (cal.selfCalButton(Menu.subMode - mode_sc_in1))
          compSaveRequested = 1 ;
      }
      else if (Menu.mainMode == modeCalibrate && Menu.subMode >= mode_pot_cal_UR &&
               Menu.subMode <= mode_pot_cal_LL)
        cal.potCalButton(Menu.subMode - mode_pot_cal_UR,
                         ADC.anPotRaw[Menu.subMode - mode_pot_cal_UR]) ;
      else
        Menu.switchMode() ;
      break ;
  };

}

int main() {

  uint8_t oldMainMode = 0 ;
  uint8_t needScope   = 1 ;
  char str[16] ;

  Menu.mainMode = defaultMain ;      // main mode VCO / VCA / VCF / ....
  Menu.subMode  = defaultSub ;       // sub mode : sine_am / triangle_fm / etc ....

  // restore the manual-saved config (main+sub mode, pot calibration).
  // A long encoder press saves; see the save sequence in the main loop.
  cfg.load() ;

  // per-card I/O compensation (written by the usbaudio test firmware).
  // Inputs are corrected in OnTimer (calpage::applyIn); outputs in dac_out
  // (values copied here, before the audio timer starts). A card without a
  // valid page runs uncorrected (identity).
  calp.load() ;
  if (calp.valid) {
    DACS.calEn    = 1 ;
    DACS.calOff[0]  = calp.off[CAL_OUT0] ;  DACS.calGain[0] = calp.gain[CAL_OUT0] ;
    DACS.calOff[1]  = calp.off[CAL_OUT1] ;  DACS.calGain[1] = calp.gain[CAL_OUT1] ;
  }
  if (cfg.valid && cfg.mainMode >= modeVCO && cfg.mainMode <= maxMode) {
    // reject an out-of-range subMode (e.g. firmware changed the sub-modes
    // since the save) -> fall back to the first sub-mode of that mode
    uint8_t subMax = 0 ;
    switch (cfg.mainMode) {
      case modeVCO       : subMax = vcoSubMenuMax     ; break ;
      case modeVCA       : subMax = vcaSubMenuMax     ; break ;
      case modeVCF       : subMax = vcfSubMenuMax     ; break ;
      case modeLFO       : subMax = lfoSubMenuMax     ; break ;
      case modeEnv       : subMax = envSubMenuMax     ; break ;
      case modeDelay     : subMax = delaySubMenuMax   ; break ;
      case modePhaser    : subMax = phaserSubMenuMax  ; break ;
      case modeChorus    : subMax = chorusSubMenuMax  ; break ;
      case modeNoise     : subMax = noiseSubMenuMax   ; break ;
      case modeCalibrate : subMax = calSubMenuMax     ; break ;
    }
    if (subMax && cfg.subMode >= subMax) cfg.subMode = 0 ;
    Menu.mainMode = cfg.mainMode ;
    Menu.subMode  = cfg.subMode  ;
    for (uint8_t i = 0; i < 3; i++) {
      cal.potCal.min[i] = cfg.potMin[i] ;
      cal.potCal.max[i] = cfg.potMax[i] ;
    }
    // potCal.state stays 0 (take min): the capture UI always starts fresh
  }


  SPI.begin();
  stk.begin(1000);
  rcu_config();
  gpio_config();
  dma_config();

  ADC.init(stk);
  DACS.init();
  
  Display.begin(&SPI);

  // Welcome screen
  Display.showImg(img_1337, sizeof(img_1337), 0, 50, 240, 86, welcomeUpperColor);
  Display.showImg(img_modular, sizeof(img_modular), 0, 150, 240, 32, welcomeLowerColor);
  sprintf(str, "FW: %s", version);
  Display.putStr(str,72,204,welcomeUpperColor,blackColor);
  sprintf(str, "HW: %s", hw_version);
  Display.putStr(str,92,220,welcomeUpperColor,blackColor);
  stk.delay(2000);

  //clean screen
  Display.fillRectangle(0, 0, 240, 240, blackColor );

  // create and attach main timer loop @44K
  // this loop is timer driven and handle audio part
  Timer.begin();
  Timer.attach(OnTimer);

  // endless loop which handle screen
  while (1) {
    // Snapshot the mode state ONCE per iteration. Menu.mainMode/subMode are
    // modified from the audio ISR (encoder, at 44 kHz). Reading them several
    // times per frame could mix two different modes within one iteration: a
    // main-mode change landing while drawSkel() is doing its blocking SPI left
    // oldMainMode out of sync with the mode that was actually drawn, so the old
    // mode's screen got stuck and the audio (in the ISR) ran a different module
    // than the one displayed. One consistent snapshot per frame keeps the
    // display coherent; a mid-frame ISR change is picked up next iteration.
    const uint8_t curMain = Menu.mainMode ;
    const uint8_t curSub  = Menu.subMode  ;
    // pot cal is the range [10..12] - mode_rms (13) must NOT match, otherwise
    // drawCal(3) early-returns and the scope area is never drawn
    const bool calPot = (curMain == modeCalibrate && curSub >= mode_pot_cal_UR &&
                         curSub <= mode_pot_cal_LL) ;
    const bool calRms = (curMain == modeCalibrate && curSub == mode_rms) ;
    const bool calSc  = (curMain == modeCalibrate && curSub >= mode_sc_in1 &&
                         curSub <= mode_sc_out1) ;
    const bool calOv  = calPot || calRms || calSc ;  // dedicated screen over the scope

    // ---------------- manual save (encoder long press, see OnTimer) --------
    // Runs here, in the main loop: the flash page erase stalls the CPU for
    // tens of ms (no code fetch), so the audio is faded to 0V first (the DAC
    // holds the last sample = silence) and faded back after. uiLocked freezes
    // the screen AND the encoder (see the OnTimer switch) for the whole
    // sequence, "CONFIG SAVED" is shown for 2 s, then the scope band is
    // cleared and the normal redraw takes over.
    if (saveRequested) {
      saveRequested = 0 ;
      uiLocked = 1 ;
      DACS.fadeTargetQ15 = 0 ;                    // fade out the audio
      while (DACS.fadeQ15 != 0) { }               // ~6 ms, the audio ISR steps it
      cfg.save(Menu.mainMode, Menu.subMode,
               cal.potCal.min, cal.potCal.max) ;  // SLOW: flash erase + program
      DACS.fadeTargetQ15 = 32768 ;                // fade in (unity)
      while (DACS.fadeQ15 != 32768) { }
      Display.fillRectangle(0, 108, 240, 24, blackColor) ;
      Display.putStr("CONFIG SAVED", 72, 112, whiteColor, blackColor) ;
      stk.delay(2000) ;                           // the audio ISR keeps running
      // full redraw (not just clearing the message band): the band covers
      // the scope frame (drawn once by drawSkel) and the scope / cal area,
      // which the per-frame update only repaints as a 1 px trace line - a
      // plain black fill would leave the frame broken and a dead stripe
      Menu.drawSkel(Display) ;                    // clears screen, logo, frame
      Menu.drawPotsName(Display) ;                // pot labels
      Menu.drawSubmode(Display) ;                 // submenu band + text
      if (curMain == modeEnv)
        env.reset() ;                             // force a full envelope redraw
      cal.scInvalidate() ;                        // the one-shot "CONFIG SAVED"
      uiLocked = 0 ;                              // text overwrote the rows
    }

    // ---------------- self-cal comp page write (Cal mode push) -------------
    // Same sequence as the config save: the page erase stalls the CPU for
    // tens of ms, so the audio is faded out first. The page values come from
    // the captured self-cal windows (raw measurements, IN0 = copy of IN1).
    if (compSaveRequested) {
      compSaveRequested = 0 ;
      uiLocked = 1 ;
      DACS.fadeTargetQ15 = 0 ;                    // fade out the audio
      while (DACS.fadeQ15 != 0) { }
      calp.off[CAL_OUT0] = -(int16_t)cal.out0Off ; calp.gain[CAL_OUT0] = cal.out0Gain ;
      calp.off[CAL_OUT1] = -(int16_t)cal.out1Off ; calp.gain[CAL_OUT1] = cal.out1Gain ;
      calp.off[CAL_IN1]  = -(int16_t)cal.in1Off  ; calp.gain[CAL_IN1]  = 16384 ;
      calp.off[CAL_IN0]  = calp.off[CAL_IN1]     ; calp.gain[CAL_IN0]  = 16384 ;
      calp.save() ;                               // SLOW: flash erase + program
      if (calp.valid) {                           // re-apply to the running path
        DACS.calEn    = 1 ;
        DACS.calOff[0]  = calp.off[CAL_OUT0] ;  DACS.calGain[0] = calp.gain[CAL_OUT0] ;
        DACS.calOff[1]  = calp.off[CAL_OUT1] ;  DACS.calGain[1] = calp.gain[CAL_OUT1] ;
      } else {
        cal.scStep = 0 ;                          // read-back failed: allow a retry
      }
      DACS.fadeTargetQ15 = 32768 ;                // fade in (unity)
      while (DACS.fadeQ15 != 32768) { }
      Display.fillRectangle(0, 108, 240, 24, blackColor) ;
      Display.putStr(calp.valid ? "COMP SAVED (OK)" : "COMP WRITE FAILED",
                     72, 112, calp.valid ? whiteColor : calColor, blackColor) ;
      stk.delay(2000) ;
      Menu.drawSkel(Display) ;                    // full redraw (see config save)
      Menu.drawPotsName(Display) ;
      Menu.drawSubmode(Display) ;
      cal.scInvalidate() ;                        // the one-shot "COMP SAVED"
      uiLocked = 0 ;                              // text overwrote the rows
    }

    // long-press feedback: the 4 px bar under the submenu label appears after
    // 1 s of hold (a quick menu click never shows it) and fills over the next
    // 4 s; the save sequence above starts when it's full (5 s). It is drawn
    // every frame so it tracks the hold; y=76..80 is inside the black submenu
    // band (60..80), below the 16 px text, clear of the scope (y>=96)
    uint8_t holdPct = 0 ;
    if (uiLocked)
      holdPct = 100 ;
    else if (Encoder.held())
      holdPct = Encoder.holdPct() ;
    Display.fillRectangle(0, 76, 240, 4, blackColor) ;
    if (holdPct)
      Display.fillRectangle(0, 76, (uint16_t)holdPct * 240u / 100u, 4, whiteColor) ;


    if (curMain != oldMainMode) {
        switch (curMain) {
          case modeVCO:
            needScope    = 1 ; 
            Menu.logoImage    = vcoImage ;
            Menu.imgSize      = sizeof(vcoImage) ;
            Menu.subModeColor = vcoColor ;
            Menu.subMenuTxt   = vco.subMenuText ;
            Menu.subMenuMax   = vcoSubMenuMax ;
            Menu.potsName     = vco.potsName  ;
            Menu.in0Name       = "Note" ;      // IN 0 = pitch CV
            Menu.in1Name       = "CV"   ;      // IN 1 = modulation CV
            break ;
          case modeVCA:
            needScope    = 1 ; 
            Menu.logoImage    = vcaImage ;
            Menu.imgSize      = sizeof(vcaImage) ;
            Menu.subModeColor = vcaColor ;
            Menu.subMenuTxt   = vca.subMenuText ;
            Menu.subMenuMax   = vcaSubMenuMax ;
            Menu.potsName     = vca.potsName  ;
            Menu.in0Name       = "Audio" ;     // IN 0 = signal
            Menu.in1Name       = "CV"    ;     // IN 1 = gain control CV
            break ;
          case modeVCF:
            needScope    = 1 ; 
            Menu.logoImage    = vcfImage ;
            Menu.imgSize      = sizeof(vcfImage) ;
            Menu.subModeColor = vcfColor ;
            Menu.subMenuTxt   = vcf.subMenuText ;
            Menu.subMenuMax   = vcfSubMenuMax ;
            Menu.potsName     = vcf.potsName  ;
            Menu.in0Name       = "Audio" ;     // IN 0 = signal
            Menu.in1Name       = "CV"    ;     // IN 1 = cutoff CV
            break ;
          case modeLFO:
            needScope    = 1 ;
            Menu.logoImage    = lfoImage ;
            Menu.imgSize      = sizeof(lfoImage) ;
            Menu.subModeColor = lfoColor ;
            Menu.subMenuTxt   = lfo.subMenuText ;
            Menu.subMenuMax   = lfoSubMenuMax ;
            Menu.potsName     = lfo.potsName  ;
            Menu.in0Name       = "Rate" ;      // IN 0 = rate CV
            Menu.in1Name       = "CV"   ;      // IN 1 = per sub-mode CV
            break ;
          case modeEnv:
            needScope    = 0 ; 
            Menu.logoImage    = envImage ;
            Menu.imgSize      = sizeof(envImage) ;
            Menu.subModeColor = envColor ;
            Menu.subMenuTxt   = env.subMenuText ;
            Menu.subMenuMax   = envSubMenuMax ;
            Menu.potsName     = env.potsName  ;
            Menu.in0Name       = "Gate" ;      // IN 0 = trigger gate
            Menu.in1Name       = "CV"   ;      // IN 1 = output gain
            env.reset() ;   // screen is about to be cleared -> force a full envelope redraw
            break ;
          case modeDelay:
            needScope    = 1 ; 
            Menu.logoImage    = delayImage ;
            Menu.imgSize      = sizeof(delayImage) ;
            Menu.subModeColor = delayColor ;
            Menu.subMenuTxt   = delay.subMenuText ;
            Menu.subMenuMax   = delaySubMenuMax ;
            Menu.potsName     = delay.potsName  ;
            Menu.in0Name       = "Audio" ;     // IN 0 = signal
            Menu.in1Name       = "CV"    ;     // IN 1 = delay time CV
            break ;
          case modePhaser:
            needScope    = 1 ;
            Menu.logoImage    = phaserImage ;
            Menu.imgSize      = sizeof(phaserImage) ;
            Menu.subModeColor = phaserColor ;
            Menu.subMenuTxt   = phaser.subMenuText ;
            Menu.subMenuMax   = phaserSubMenuMax ;
            Menu.potsName     = phaser.potsName  ;
            Menu.in0Name       = "Audio" ;     // IN 0 = signal
            Menu.in1Name       = "CV"    ;     // IN 1 = depth CV
            break ;
          case modeChorus:
            needScope    = 1 ;
            Menu.logoImage    = chorusImage ;
            Menu.imgSize      = sizeof(chorusImage) ;
            Menu.subModeColor = chorusColor ;
            Menu.subMenuTxt   = chorus.subMenuText ;
            Menu.subMenuMax   = chorusSubMenuMax ;
            Menu.potsName     = chorus.potsName  ;
            Menu.in0Name       = "Audio" ;     // IN 0 = signal
            Menu.in1Name       = "CV"    ;     // IN 1 = width CV
            break ;
          case modeNoise:
            needScope    = 1 ;
            Menu.logoImage    = noiseImage ;
            Menu.imgSize      = sizeof(noiseImage) ;
            Menu.subModeColor = noiseColor ;
            Menu.subMenuTxt   = noise.subMenuText ;
            Menu.subMenuMax   = noiseSubMenuMax ;
            Menu.potsName     = noise.potsName  ;
            Menu.in0Name       = "Gate" ;      // IN 0 = amplitude gate
            Menu.in1Name       = "CV"   ;      // IN 1 = darken CV
            break ;
          case modeCalibrate:
            needScope    = 1 ;
            Menu.logoImage    = calImage ;
            Menu.imgSize      = sizeof(calImage) ;
            Menu.subModeColor = calColor ;
            Menu.subMenuTxt   = cal.subMenuText ;
            Menu.subMenuMax   = calSubMenuMax ;
            Menu.potsName     = cal.potsName  ;
            // in0Name/in1Name stay the default "IN 0"/"IN 1" (cal uses both
            // jacks as pass-thru reference, not as a fixed semantic)
            break ;
        }

      Menu.drawSkel(Display) ;      // draw the basic mode skel
      Menu.drawPotsName(Display) ;  // draw pots Name
      oldMainMode = curMain ;       // update old mode (snapshot, not Menu.mainMode)

    }

    // DAC compensation is bypassed in the Cal mode: its reference outputs
    // (-10 V / 0 V / 3 V3 / 10 V) must stay exact. Set once per mode change.
    DACS.calBypass = (curMain == modeCalibrate) ? 1 : 0 ;

    // redraw submenu if needed 
    if (Menu.needUpdate == 1) Menu.drawSubmode(Display) ;

    // show AD(S)R
      if (curMain == modeEnv) {
        switch (curSub) {
          case mode_ADSR:
            env.draw(Display, ADC.anRaw[0], ADC.anAvg[2], ADC.anAvg[4], ADC.anAvg[3], 0); // display, gate, A, D, R, !S
            break;
          case mode_ADR:
            env.draw(Display, ADC.anRaw[0], ADC.anAvg[2], ADC.anAvg[4], ADC.anAvg[3], 1); // display, gate, A, D, R, !S
            break;
        }
      }

    if (dispPos >= 240 ) {

      // show scope (replaced by the dedicated cal screen in pot cal / rms
      // sub-modes)
      if (needScope == 1 && !calOv) {
        //scope.showScope(Display) ;
        for (uint32_t i = 1; i < SCOPE_BUFFER_SIZE - 1; i++) {
          
          ch0old.draw1(Display, i);     // clear old pixel
          ch0.draw1(Display, i);        // write new pixel
          ch0old.write(i, ch0.read(i)); // save old position

          ch1old.draw1(Display, i);
          ch1.draw1(Display, i);
          ch1old.write(i, ch1.read(i));
        }
        dispPos = 0;
      }

    }

    // pot cal / in rms: dedicated screen over the scope area (erased first,
    // the scope is not drawn in those sub-modes). Drawn EVERY frame - not in
    // the dispPos>=240 block above: entering with a half-filled scope buffer
    // would make dispPos reach 240 only once, and the page would then be
    // static forever (the dispPos reset happens only when the scope redraws).
    static bool wasCalOv = false ;
    if (wasCalOv && !calOv) {     // leaving: one-shot erase, the scope redraw
      Display.fillRectangle(0, 80, 240, 100, blackColor) ; // does not clear the
      Display.drawRectangle(0, 86, 239, 79, whiteColor) ;  // text
      dispPos = 240 ;             // and force a full scope frame (not a half)
      gCompIn = 1 ;               // the rms A/B may have left the comp off
    }
    wasCalOv = calOv ;
    // entering a self-cal sub-mode: start a fresh measurement window there
    // (the captured results - in1Ok / out0Ok / out1Ok - are kept)
    static uint8_t wasScSub = 0xFF ;
    if (calSc && curSub != wasScSub) {
      cal.scN = 0 ; cal.scQ = 0 ; cal.scW[0] = cal.scW[1] = 0 ;
      cal.scWin = 0 ; cal.scRetry = 0 ; cal.scStep = 0 ;
    }
    wasScSub = calSc ? curSub : 0xFF ;
    // any calOv entry / sub-mode change: the dedicated screen is cleared
    // ONCE (then rows are rewritten only on change - no per-frame flicker)
    static uint16_t wasCalOvSub = 0xFFFF ;
    const uint16_t calOvSub = calOv ? (uint16_t)curSub : 0xFFFF ;
    if (calOvSub != wasCalOvSub)
      cal.scInvalidate() ;
    wasCalOvSub = calOvSub ;
    if (calPot) {
      cal.drawCal(Display, curSub - mode_pot_cal_UR,
                  ADC.anPotRaw[curSub - mode_pot_cal_UR]) ;
    } else if (calRms) {
      // Comp A/B test: alternate every 1 s window (window end = trigger,
      // audio-rate referenced). Phase 0: input compensation ON (normal).
      // Phase 1: input compensation OFF (raw ADC, like the usbaudio bench
      // firmware which has no compensation). Screen traffic and backlight are
      // identical in both phases, so "on" vs "off" isolates the comp itself.
      if (cal.rmsPhase == 0 && cal.rmsDone) {
        cal.rmsDone = 0 ;
        cal.rmsPhase = 1 ;
        cal.rmsN2 = 0 ; cal.rmsS2[0] = cal.rmsS2[1] = 0 ;
        cal.rmsQ2[0] = cal.rmsQ2[1] = 0 ;
        gCompIn = 0 ;
      } else if (cal.rmsPhase == 1 && cal.rmsDone2) {
        cal.rmsDone2 = 0 ;
        cal.rmsPhase = 0 ;
        cal.rmsN = 0 ; cal.rmsS[0] = cal.rmsS[1] = 0 ;
        cal.rmsQ[0] = cal.rmsQ[1] = 0 ;
        gCompIn = 1 ;
      }
      cal.drawRms(Display, calp.valid) ;                 // both phases, readable
    } else if (calSc) {
      cal.drawSelfCal(Display, curSub - mode_sc_in1) ;
    }

    if (!calOv) {   // pot cal / rms: the dedicated screen takes the whole screen
      // generic pot / I/O readout
      // show AD values
      // --------------------------- Line 1 --------------------------------
      // Freq only for VCO
      if (curMain == modeVCO) {
        uint16_t freqency = (uint16_t)(((uint64_t)vco.phaseC * 44400) >> 32);   // f = step * FS / 2^32
        if (freqency < 1000)
          sprintf(str, "Freq : %dHz", freqency);
        else
          sprintf(str, "Freq : %d", freqency);
        Display.fillRectangle(64, 180, 72, 16, blackColor);
        Display.putStr(str, 0, 180, whiteColor, blackColor);
      } else {
        Display.fillRectangle(0, 180, 64, 16, blackColor);
      }

      // POT UR (only when the mode actually uses this pot)
      if (Menu.potsName[0][0] != ' ')
        drawValueBar(Display, 130+64, 180, ADC.anAvg[2], potUpperRightColor);

      // --------------------------- Line 2 --------------------------------
      // POT LL
      if (Menu.potsName[1][0] != ' ')
        drawValueBar(Display, 64, 200, ADC.anAvg[4], potLowerLeftColor);

      // POT LR
      if (Menu.potsName[2][0] != ' ')
        drawValueBar(Display, 130+64, 200, ADC.anAvg[3], potLowerRightColor);

      // --------------------------- Line 3 --------------------------------
      // IN 0 / IN 1, semantic label per mode (Menu.in0Name / Menu.in1Name):
      // Audio/CV (VCF, VCA, Delay, Phaser, Chorus), Note/CV (VCO), Rate/CV (LFO),
      // Gate/CV (Noise, Env), IN 0/IN 1 (Cal).
      Display.putStr(Menu.in0Name, 0, 220, in1Color, blackColor);
      drawValueBar(Display, 64, 220, ADC.anRaw[0], in1Color);

      Display.putStr(Menu.in1Name, 130, 220, in2Color, blackColor);
      drawValueBar(Display, 130+64, 220, ADC.anRaw[1], in2Color);
      } else {
        // clear the readout area so a previous mode's values don't linger
        Display.fillRectangle(0, 180, 240, 60, blackColor) ;
      }

    }
  
}
