
#ifndef __module_lfo_h
#define __module_lfo_h

#include "gd32vf103.h"

// sub modes
#define mode_lfo_sine     0   // IN 1 = FM of the rate (+-100 %, 0 V = none)
#define mode_lfo_square   1   // IN 1 = FM
#define mode_lfo_saw      2   // IN 1 = FM
#define mode_lfo_triangle 3   // IN 1 = FM
#define mode_lfo_duty     4   // IN 1 = square duty 0..100 %
#define mode_lfo_morph    5   // IN 1 = shape, reverse saw -> triangle -> saw
#define mode_lfo_3x       6   // IN 1 = detune width of a 3-sine unison
#define mode_lfo_sync     7   // IN 1 = reset (rising edge -> phase 0), triangle out
#define mode_lfo_clock    8   // trigger pulse at the LFO rate, Levl = pulse width
#define mode_lfo_random   9   // sample & hold at the LFO rate, IN 1 = slew

#define lfoColor RGBToWord(0xF0, 0xE8, 0x02)  // Yellow
#define lfoSubMenuMax 10
const uint8_t lfoImage[326] = {255,255,255,255,255,255,255,255,78,13,74,15,41,11,27,32,16,2,13,2,70,0,15,0,112,0,13,2,19,1,126,0,38,0,44,1,24,0,137,0,71,0,27,0,207,1,29,0,71,6,126,0,32,0,69,0,50,0,38,0,31,0,7,0,34,0,132,0,67,0,15,4,15,0,199,0,13,2,4,1,186,20,5,0,13,0,9,0,13,0,117,0,38,0,51,1,11,0,143,0,38,0,25,0,11,0,14,0,208,0,42,0,207,0,16,0,206,0,11,0,147,0,38,0,123,10,75,0,38,0,23,0,11,0,84,0,114,18,92,0,163,0,73,0,73,0,38,0,35,0,87,0,84,0,153,4,138,0,99,0,155,0,33,0,113,0,38,0,163,0,45,0,98,0,92,5,98,0,4,0,133,0,78,18,52,0,225,0,87,0,10,0,25,0,38,0,160,0,8,0,38,0,38,0,70,0,77,8,138,0,205,0,11,0,17,0,11,0,114,0,38,0,210,0,38,0,56,0,11,0,208,0,14,0,209,0,12,0,12,0,12,0,115,0,11,20,5,0,54,0,9,1,12,0,58,0,89,0,17,0,28,0,13,2,3,2,13,0,60,6,149,3,15,0,201,0,34,0,203,0,32,0,119,0,31,0,5,0,44,0,30,0,58,0,15,0,95,0,33,0,27,1,60,15,132,0,24,1,212,1,20,1,125,32,6,11,38,2,13,3,221,13,255,255,255,230};

class module_lfo
{
    public:
        const char *subMenuText[10] = { "sine", "square", "saw", "triangle", "square duty", "tri morph", "3x unison", "sync", "clock", "random" } ;
        const char *potsName[3] = {"Rate","Octv","Levl"} ;

        uint8_t phaseTrig;

        // note = IN 0 (anAvg[0], rate CV 1 V/oct), in1 = IN 1 (anRaw[1], raw),
        // level = Levl pot (anAvg[3]), octave = Octv pot (anAvg[4]), fine = Rate pot (anAvg[2])
        int16_t process(uint8_t sub, uint16_t note, uint16_t in1, uint16_t level, uint16_t octave, uint16_t fine) ;

    private:
        uint32_t ph;        // Q16 phase (16.16), wraps at 2^32 = one period
        uint16_t lastIn1;   // sync edge detection
        uint32_t rnd;       // LFSR (random mode)
        int32_t rndTarget;  // Q15
        int32_t rndHold;    // Q15, slewed toward rndTarget

        // Q15 sine from a Q16 phase (256-entry table + 8-bit interpolation)
        int16_t sine16(uint32_t phaseQ16) ;
};
#endif
