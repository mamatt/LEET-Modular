#ifndef __adc_h
#define __adc_h
extern "C"
{
    #include <gd32vf103.h>
}

#define MAX_AN 5 // number of analog filters

// ADC0, 5 channels sampled per audio tick (48 kHz) via DMA:
//   ch0 = IN0  (PA0)  - NOT usable in USB mode (PA0 = USB D+), kept for the
//         DMA sequence, value discarded (v2: measured with a USB pause)
//   ch3 = IN1  (PA3)  - the input path under test
//   ch6 = pot UR (PA6)
//   ch7 = pot LR (PA7)
//   ch8 = pot LL (PB0)
class adc
{
public:
    adc(){};
    void init(void);        // initialise ADC (uses usb_mdelay for settling)
    uint16_t anRaw[8];      // raw sampled values stored by DMA
    int anAvg[MAX_AN];      // analog average (256-sample downshifted oversample)
    int anPotRaw[3];        // pot averages pre rescale, for reference
    uint8_t anCount;        // counter for oversampling (@48kHz => ~187 Hz update)
    void update();          // average the last conversion + trigger the next

private:
    uint32_t anTotal[MAX_AN]; // the running total
    void updateAVG(uint8_t ch);
};
#endif
