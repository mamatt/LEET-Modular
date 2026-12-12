#ifndef __vco_gen_h
#define __vco_gen_h

#include "gd32vf103.h"

// Test tone generator (usbaudio firmware).
// Reuses the VCO's DSP primitives (256-entry Q15 sine table + Q16 phase,
// period 2^32) from module_vco, but with a scalable amplitude and a direct
// frequency setting (the product VCO is CV-driven, this one is bench-driven).
//
// Output: 12-bit DAC value, 2048 = 0 V, 192 LSB/V (see documentation/README.md).
// 0 dBFS = 1920 LSB = 10 V peak = DAC full scale.
//
// The phase step is computed for 48 kHz (this firmware's audio rate).

// generator modes
#define GEN_SILENCE  0
#define GEN_SINE     1
#define GEN_SQUARE   2
#define GEN_SAW      3
#define GEN_TRIANGLE 4
#define GEN_DC       5   // fixed offset (V <mV> command)

class vco_gen {
    public:
        uint8_t  mode   = GEN_SILENCE ;
        uint16_t ampLSB = 0 ;         // amplitude in LSB, 0..1920 (tone modes)
        int32_t  dcLSB  = 0 ;         // offset in LSB (DC mode, signed)

        void setFreqHz(uint32_t hz) ; // recompute the phase step (clamped 1..24000 Hz)
        uint16_t gen(void) ;          // next sample, 12-bit (2048 = 0V)

    private:
        uint32_t phase = 0 ;          // Q16, period = 2^32
        uint32_t step  = 0 ;          // phase step per sample
        static int16_t sine16(uint32_t phaseQ16) ;
} ;
#endif
