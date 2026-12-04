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
};
#endif