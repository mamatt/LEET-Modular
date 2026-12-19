#ifndef __module_cal_h
#define __module_cal_h

#include "gd32vf103.h"

class display ;

// sub modes. The per-card software I/O compensation (pot cal + self cal) has
// been removed: the real calibration is the hardware trim pots (offset + gain
// per output, offset + attenuation per input), adjusted by hand with a meter -
// see documentation/modules/calibration.md. The sub-modes below drive known
// references / loopbacks to make that trim-pot adjustment easy to follow on
// the scope.
#define mode_out_minus10 0
#define mode_out_0V 1
#define mode_out_3V3 2
#define mode_out_10V 3
#define mode_in1_to_out1 4
#define mode_in2_to_out1 5
#define mode_pass_thru 6
#define mode_square_A4 7
#define mode_manual_sine 8
#define mode_manual_CV 9
// live IN level meter (RMS + DC of IN 0 / IN 1, 1 s window, no USB needed)
#define mode_rms 10

#define calColor main2Color
#define calSubMenuMax 11
const uint8_t calImage[480] = {255,255,255,255,255,255,255,24,13,161,5,3,0,49,2,13,3,25,13,21,11,80,2,4,0,2,0,47,2,20,2,21,0,125,2,6,0,2,0,47,0,26,1,18,0,35,0,88,0,12,0,46,1,97,0,75,0,9,0,48,1,49,0,15,0,118,0,2,0,44,0,32,0,138,1,16,0,44,0,51,0,36,0,81,0,14,0,47,0,51,0,49,0,67,1,14,0,2,0,4,0,37,0,17,4,148,0,3,0,14,0,43,0,14,3,4,2,8,0,15,0,117,0,16,0,62,0,11,1,62,0,88,0,5,0,2,0,43,0,12,1,14,1,20,0,20,0,28,0,131,0,12,0,18,0,18,0,134,1,2,0,56,0,20,0,1,0,147,2,3,0,43,0,35,1,14,0,10,1,102,0,13,1,64,0,80,0,73,0,4,0,16,0,43,0,11,0,39,0,10,0,40,0,60,0,1,0,30,0,86,0,10,0,114,1,10,0,124,0,87,0,8,1,11,0,44,0,11,0,38,0,10,0,29,0,77,0,2,0,167,0,83,0,97,0,10,0,186,0,37,0,117,0,3,0,15,0,109,0,5,0,23,0,77,0,114,0,10,0,43,0,62,0,0,0,16,0,46,0,165,0,4,0,31,0,82,0,10,0,19,0,83,0,21,0,96,0,115,0,1,0,131,9,22,0,93,0,96,0,57,0,255,41,0,2,0,18,0,62,0,21,1,8,0,119,0,35,0,33,0,33,0,9,0,46,0,92,0,64,0,17,1,48,0,20,0,59,0,102,1,11,0,117,0,29,1,57,1,11,1,134,0,26,0,1,0,42,0,14,2,4,3,7,0,5,0,11,15,19,0,11,20,76,0,54,4,17,0,11,0,68,0,37,0,75,0,51,0,137,0,86,0,120,0,22,0,5,2,4,0,38,0,31,0,16,0,29,0,102,0,53,0,35,0,30,0,17,0,31,0,36,0,37,0,41,0,28,0,3,0,11,0,108,0,25,1,7,1,43,1,24,1,16,0,138,7,47,1,19,2,5,0,209,2,13,2,8,12,21,11,5,32,127,13,255,255,255,255,255,29};

class module_cal
{
    public:
        const char *subMenuText[11] = {"out -10V", "out 0V", "out 3V3", "out 10V",
                                       "in1 to out1", "in2 to out1", "pass thru",
                                       "square 440Hz", "manual sine", "manual CV",
                                       "in rms"} ;
        const char *potsName[3] = {"    ","    ","    "} ;

        // --- IN level meter (mode_rms) ----------------------------------------
        // Accumulated per sample in the audio ISR over a 1 s window
        // (44400 @ 44.4 kHz): rmsS = sum of squares (uint64, max ~1.9e11),
        // rmsQ = sum (int64). At the window end the ISR latches the DC mean
        // (dcLsb) and the variance (rmsVar = E[x^2] - mean^2, clamped >= 0);
        // the square root (rms) is computed in drawRms (screen loop).
        uint32_t rmsN   = 0 ;
        uint64_t rmsS[2] = {0, 0} ;
        int64_t  rmsQ[2] = {0, 0} ;
        int32_t  dcLsb[2]  = {0, 0} ;     // latched window mean (read by main loop)
        int32_t  rmsVar[2] = {0, 0} ;     // latched variance (LSB^2)
        volatile uint8_t rmsDone = 0 ;    // 1 after the first full window
        // Dedicated screen (same area as the scope, y 80..179), drawn by the
        // main loop in the in rms sub-mode (the scope is NOT drawn there).
        // Shows the RMS and DC of IN 0 and IN 1 over a 1 s window.
        void drawRms(display &Display) ;

        // --- cal screen refresh (anti-flicker) --------------------------------
        // drawRms runs every main-loop iteration. The old scheme
        // (full 240x100 black clear + every line rewritten on each pass) made
        // the screen blink several times a second. Instead: the area is
        // cleared ONCE per (re)entry (scInvalidate, main loop), and each row is
        // rewritten only when its text or color changed. Rows are padded to a
        // fixed width so every rewrite covers the same band (putChar writes
        // the cell background too -> no ghost tail, no per-row clear).
        char     scRowCache[5][27] = {0} ;
        uint16_t scRowFg[5]  = {0} ;
        uint8_t  scScreenDirty = 1 ;   // 1 = full clear + cache reset on next row
        void scInvalidate(void) ;
        // r = 0..4 -> y = 90, 108, 126, 144, 162 (fixed band, x = 4)
        void scRow(display &D, uint8_t r, const char *s, uint16_t fg) ;

        // --- audio path -------------------------------------------------------
        // Results of the last process() call (read by the audio loop).
        uint16_t out0 = 2048, out1 = 2048 ;   // DAC0 / DAC1
        uint16_t s0 = 2048, s1 = 2048 ;       // scope ch0 / ch1
        uint8_t  trig = 1 ;

        // in0/in1 = anRaw[0]/anRaw[1], pots = anAvg[2]/[3]/[4].
        void process(uint8_t sub, uint16_t in0, uint16_t in1,
                     uint16_t potUR, uint16_t potLR, uint16_t potLL) ;
};
#endif
