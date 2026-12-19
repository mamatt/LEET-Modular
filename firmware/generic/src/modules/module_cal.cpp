#include "module_cal.h"
#include <stdio.h>
#include <string.h>
#include "drivers/display.h"
#include "res/colors.h"
#include "module_vco.h"

extern module_vco vco ;   // test tones (triangle / square / sine / ad2phase)

// ---------------------------------------------------------------------------
// Audio path (one sub-mode per test)
// ---------------------------------------------------------------------------

void module_cal::process(uint8_t sub, uint16_t in0, uint16_t in1,
                         uint16_t potUR, uint16_t potLR, uint16_t potLL)
{
    out0 = 2048 ; out1 = 2048 ; s0 = 2048 ; s1 = 2048 ; trig = 1 ;

    switch (sub) {
      case mode_out_minus10:            // reference -10 V
        out0 = out1 = 128 ;             // 3840*(-10+10)/20+128 = 128
        s0 = in1 ; s1 = out0 ;
        break ;

      case mode_out_0V:                 // reference 0 V
        out0 = out1 = 2048 ;            // 3840*(0+10)/20+128 = 2048
        s0 = in1 ; s1 = out0 ;
        break ;

      case mode_out_3V3:                // reference +3.3 V
        out0 = out1 = 2682 ;            // 3840*(3.3+10)/20+128 = 2682
        s0 = in1 ; s1 = out0 ;
        break ;

      case mode_out_10V:                // reference +10 V
        out0 = out1 = 3968 ;            // 3840*(10+10)/20+128 = 3968
        s0 = in1 ; s1 = out0 ;
        break ;

      case mode_in1_to_out1:            // connect OUT 0 -> IN 0 and match the triangles
        vco.phaseC = 450u * 65536u ;     // Q16 step (~306 Hz)
        out0 = out1 = (uint16_t)vco.triangle(vco.phaseC, potLR << 4) ;
        s0 = in0 * 2 - 2048 ; s1 = out0 * 2 - 2048 ; trig = vco.phaseTrig ;
        break ;

      case mode_in2_to_out1:            // connect OUT 0 -> IN 1 and match the triangles
        vco.phaseC = 450u * 65536u ;     // Q16 step (~306 Hz)
        out0 = out1 = (uint16_t)vco.triangle(vco.phaseC, potLR << 4) ;
        s0 = in1 * 2 - 2048 ; s1 = out0 * 2 - 2048 ; trig = vco.phaseTrig ;
        break ;

      case mode_pass_thru:              // DAC = ADC, measure noise and crosstalk
        out0 = in0 ; out1 = in1 ;
        s0 = in0 * 2 - 2048 ; s1 = in1 * 2 - 2048 ;
        break ;

      case mode_square_A4:              // reference tone, measure frequency accuracy
        vco.phaseC = 650u * 65536u ;    // 440 Hz (A4): 440 * 2^32 / 44400 = 649.5 * 65536
        out0 = out1 = (uint16_t)vco.square(vco.phaseC, 32768) ;
        s0 = in0 ; s1 = out0 ; trig = vco.phaseTrig ;
        break ;

      case mode_manual_sine:            // pot UR sweeps the frequency (log LUT)
        vco.phaseC = vco.ad2phase((potUR >> 1) + 1472) ;   // 1472->3520
        out0 = out1 = (uint16_t)vco.sine(vco.phaseC) ;
        s0 = potUR ; s1 = out0 ; trig = vco.phaseTrig ;
        break ;

      case mode_manual_CV:              // pot LL -> OUT 0, pot LR -> OUT 1
        out0 = potLL ; out1 = potLR ;
        s0 = out0 ; s1 = out1 ;
        break ;

      case mode_rms:                    // IN level meter: DAC silent, trace = inputs
        out0 = out1 = 2048 ;
        s0 = in0 * 2 - 2048 ; s1 = in1 * 2 - 2048 ;
        break ;
    }
}

// ---------------------------------------------------------------------------
// IN level meter (mode_rms)
// ---------------------------------------------------------------------------

// integer square root (Newton), x < 2^32 - the variance of +-2048 LSB is
// < 4.2e6, so the result fits easily
static uint32_t isqrt32(uint32_t x)
{
    if (x < 2) return x ;
    uint32_t g = (x >> 1) + 1 ;
    while (1) {
        uint32_t n = (g + x / g) >> 1 ;
        if (n >= g) return g ;
        g = n ;
    }
}

// ---------------------------------------------------------------------------
// Cal screen refresh (drawRms): rows are rewritten
// only when their text or color changed, so the screen no longer blinks.
// Every state must touch ALL five rows ("" = blank) so a row that stops being
// used is cleared instead of left as a ghost.
// ---------------------------------------------------------------------------
void module_cal::scInvalidate(void) { scScreenDirty = 1 ; }

static const uint8_t scRowY[5] = {90, 108, 126, 144, 162} ;
static const uint8_t scRowW[5] = {26, 24, 22, 18, 24} ;

void module_cal::scRow(display &D, uint8_t r, const char *s, uint16_t fg)
{
    if (scScreenDirty) {               // (re)entry: one full clear, then rows
      D.fillRectangle(0, 80, 240, 100, blackColor) ;  // are cached
      scScreenDirty = 0 ;
      memset(scRowCache, 0, sizeof scRowCache) ;
    }
    char buf[27] ;
    uint8_t n = (uint8_t)strlen(s) ;
    if (n > scRowW[r]) n = scRowW[r] ;
    memcpy(buf, s, n) ;
    while (n < scRowW[r]) buf[n++] = ' ' ;   // pad: same fixed band every time
    buf[scRowW[r]] = 0 ;
    if (scRowFg[r] != fg || strcmp(buf, scRowCache[r]) != 0) {
      D.putStr(buf, 4, scRowY[r], fg, blackColor) ;
      memcpy(scRowCache[r], buf, scRowW[r] + 1) ;
      scRowFg[r] = fg ;
    }
}

void module_cal::drawRms(display &Display)
{
    // 192 LSB = 1 V -> mV = lsb * 1000 / 192. IN1 in green, IN0 in white.
    char s[40] ;
    scRow(Display, 0, "IN rms (1 s window)", calColor) ;

    uint32_t r1 = isqrt32((uint32_t)rmsVar[1]) * 1000 / 192 ;
    sprintf(s, "IN1 rms %5u mV", (unsigned)r1) ;
    scRow(Display, 1, s, in1Color) ;

    int32_t d1 = (int32_t)dcLsb[1] * 1000 / 192 ;
    char c1 = (d1 < 0) ? '-' : '+' ;   if (d1 < 0) d1 = -d1 ;
    sprintf(s, "IN1 DC  %c%5u mV", c1, (unsigned)d1) ;
    scRow(Display, 2, s, in1Color) ;

    uint32_t r0 = isqrt32((uint32_t)rmsVar[0]) * 1000 / 192 ;
    sprintf(s, "IN0 rms %5u mV", (unsigned)r0) ;
    scRow(Display, 3, s, whiteColor) ;

    int32_t d0 = (int32_t)dcLsb[0] * 1000 / 192 ;
    char c0 = (d0 < 0) ? '-' : '+' ;   if (d0 < 0) d0 = -d0 ;
    sprintf(s, "IN0 DC  %c%5u mV", c0, (unsigned)d0) ;
    scRow(Display, 4, s, whiteColor) ;
}
