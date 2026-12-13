#ifndef __dac_h
#define __dac_h
extern "C"
{
    #include <gd32vf103.h>
    #include "drivers/display.h"
}

class dac {
    public:
        void init(void) ;
        void dac_out(uint16_t d0, uint16_t d1) ;

        // global output fade (Q15, 32768 = unity), applied in dac_out.
        // fadeQ15 is stepped toward fadeTargetQ15 in dac_out (once per audio
        // sample): full range in ~256 samples (~6ms @ 44.4kHz). Used to fade
        // the audio out while the config page is written to flash.
        void setFadeQ15(uint32_t f) ;
        // volatile: stepped in the audio ISR, polled from the main loop
        volatile uint32_t fadeQ15 = 32768 ;
        volatile uint32_t fadeTargetQ15 = 32768 ;

        // per-card I/O compensation (calpage, set once at boot). Applied in
        // dac_out BEFORE the fade: d = (d + off) * gain / 16384, clamped
        // 0..4095 (a gain > 1.0 can push full scale past the DAC range).
        // calBypass is set by the Cal mode so its reference outputs
        // (-10 V / 0 V / 3 V3 / 10 V) stay exact.
        volatile uint8_t calEn = 0 ;
        volatile uint8_t calBypass = 0 ;
        int16_t calOff[2]  = {0, 0} ;
        int16_t calGain[2] = {16384, 16384} ;
};
#endif