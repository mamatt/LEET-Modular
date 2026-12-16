#include "module_cal.h"
#include <stdio.h>
#include <string.h>
#include "drivers/display.h"
#include "res/colors.h"
#include "module_vco.h"

extern module_vco vco ;   // test tones (triangle / square / sine / ad2phase)

// ---------------------------------------------------------------------------
// Pot calibration
// ---------------------------------------------------------------------------

int module_cal::potRescale(uint8_t idx, int v)
{
    int32_t span = (int32_t)potCal.max[idx] - (int32_t)potCal.min[idx] ;
    if (span < 128)                 // uncalibrated or degenerate => identity
        return v ;
    if (v < potCal.min[idx]) v = potCal.min[idx] ;
    if (v > potCal.max[idx]) v = potCal.max[idx] ;
    return (int)(((int32_t)(v - potCal.min[idx]) * 4095) / span) ;
}

void module_cal::potCalButton(uint8_t idx, uint16_t raw)
{
    if (idx > 2) return ;
    switch (potCal.state[idx]) {
      case 0:                       // pot at its LOW detent
        potCal.min[idx] = raw ;
        potCal.state[idx] = 1 ;
        break ;
      case 1:                       // pot at its HIGH detent
        if (raw > potCal.min[idx] + 128) {   // reject a degenerate capture
          potCal.max[idx] = raw ;
          potCal.state[idx] = 2 ;
        } else {                    // back to identity, restart the sequence
          potCal.min[idx] = 0 ;
          potCal.max[idx] = 4095 ;
          potCal.state[idx] = 0 ;
        }
        break ;
      case 2:                       // done: restart
        potCal.state[idx] = 0 ;
        break ;
    }
}

void module_cal::drawCal(display &Display, uint8_t idx, uint16_t raw)
{
    if (idx > 2) return ;
    static const uint16_t pc[3] = {potUpperRightColor, potLowerRightColor,
                                   potLowerLeftColor} ;
    static const char *nm[3] = {"UR", "LR", "LL"} ;
    const uint16_t col = pc[idx] ;
    const uint16_t track = RGBToWord(0x40, 0x40, 0x40) ;

    // take over the whole scope area (erased first: the scope is not drawn
    // in the pot cal sub-modes, but a previous trace may be on the screen)
    Display.fillRectangle(0, 80, 240, 100, blackColor) ;
    Display.drawRectangle(0, 86, 239, 79, whiteColor) ;

    char s[40] ;

    // line 1: pot + state
    switch (potCal.state[idx]) {
      case 0:  sprintf(s, "%s - set min", nm[idx]) ; break ;
      case 1:  sprintf(s, "%s - set max", nm[idx]) ; break ;
      default: sprintf(s, "%s - OK", nm[idx]) ; break ;
    }
    Display.putStr(s, 4, 90, col, blackColor) ;

    // line 2: current raw value and the rescaled value it produces
    sprintf(s, "raw %4d  out %4d", raw, (int)potRescale(idx, raw)) ;
    Display.putStr(s, 4, 104, whiteColor, blackColor) ;

    // range bar (0..4095 -> x 10..230)
    {
      const uint16_t bx = 10, bw = 220, by = 118, bh = 8 ;
      Display.fillRectangle(bx, by, bw, bh, track) ;
      if (potCal.state[idx] == 2) {           // calibrated range
        uint16_t x0 = bx + (uint32_t)potCal.min[idx] * bw / 4095 ;
        uint16_t x1 = bx + (uint32_t)potCal.max[idx] * bw / 4095 ;
        if (x1 > x0) Display.fillRectangle(x0, by, x1 - x0, bh, col) ;
      } else if (potCal.state[idx] == 1) {    // min captured, waiting for max
        uint16_t x0 = bx + (uint32_t)potCal.min[idx] * bw / 4095 ;
        Display.fillRectangle(x0, by, 2, bh, col) ;
      }
      uint16_t xm = bx + (uint32_t)raw * bw / 4095 ; // current position
      Display.fillRectangle(xm, by - 2, 2, bh + 4, whiteColor) ;
    }

    // line 3: captured min / max
    sprintf(s, "min %4d  max %4d", potCal.min[idx], potCal.max[idx]) ;
    Display.putStr(s, 4, 134, whiteColor, blackColor) ;

    // line 4: what to do next
    switch (potCal.state[idx]) {
      case 0:  Display.putStr("push at low detent", 4, 150, col, blackColor) ; break ;
      case 1:  Display.putStr("push at high detent", 4, 150, col, blackColor) ; break ;
      default: Display.putStr("push to restart", 4, 150, col, blackColor) ; break ;
    }
}

// ---------------------------------------------------------------------------
// Audio path (one sub-mode per test)
// ---------------------------------------------------------------------------

void module_cal::process(uint8_t sub, uint16_t in0, uint16_t in1,
                         uint16_t potUR, uint16_t potLR, uint16_t potLL,
                         uint16_t rawPot)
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

      case mode_pot_cal_UR:             // DAC silent, scope: ch0 = raw, ch1 = rescaled
      case mode_pot_cal_LR:
      case mode_pot_cal_LL:
        out0 = out1 = 2048 ;
        s0 = rawPot ;
        s1 = (uint16_t)potRescale(sub - mode_pot_cal_UR, rawPot) ;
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
// Cal screen refresh (shared by drawRms / drawSelfCal): rows are rewritten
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

void module_cal::drawRms(display &Display, uint8_t compValid)
{
    // Comp A/B: "on" = input compensation ON (normal), "off" = compensation
    // OFF (raw ADC, bench parity). Backlight and screen traffic identical in
    // both phases. Screen = 240 px = 26 chars of 9 px: every line <= 26 chars.
    char s[40] ;
    scRow(Display, 0, compValid ? "IN rms comp on/off comp:OK"
                                : "IN rms comp on/off comp:n", calColor) ;

    // 192 LSB = 1 V -> mV (1 decimal) = lsb * 10000 / 192
    // IN1 block in green, IN0 in white, one blank line between.
    uint32_t r1  = isqrt32((uint32_t)rmsVar[1])  * 10000 / 192 ;
    uint32_t r1o = isqrt32((uint32_t)rmsVar2[1]) * 10000 / 192 ;
    sprintf(s, "IN1 on %4u.%u off %4u.%u",
            (unsigned)(r1 / 10), (unsigned)(r1 % 10),
            (unsigned)(r1o / 10), (unsigned)(r1o % 10)) ;
    scRow(Display, 1, s, in1Color) ;

    int32_t d1  = (int32_t)dcLsb[1]  * 10000 / 192 ;
    int32_t d1o = (int32_t)dcLsb2[1] * 10000 / 192 ;
    char sa = (d1 < 0) ? '-' : '+' ;   if (d1 < 0) d1 = -d1 ;
    char sb = (d1o < 0) ? '-' : '+' ;  if (d1o < 0) d1o = -d1o ;
    sprintf(s, "DC  %c%4u.%u %c%4u.%u",
            sa, (unsigned)(d1 / 10), (unsigned)(d1 % 10),
            sb, (unsigned)(d1o / 10), (unsigned)(d1o % 10)) ;
    scRow(Display, 2, s, in1Color) ;

    scRow(Display, 3, "", in1Color) ;   // y144 left blank

    uint32_t r0  = isqrt32((uint32_t)rmsVar[0])  * 10000 / 192 ;
    uint32_t r0o = isqrt32((uint32_t)rmsVar2[0]) * 10000 / 192 ;
    sprintf(s, "IN0 on %4u.%u off %4u.%u",
            (unsigned)(r0 / 10), (unsigned)(r0 % 10),
            (unsigned)(r0o / 10), (unsigned)(r0o % 10)) ;
    scRow(Display, 4, s, whiteColor) ;
}

// ---------------------------------------------------------------------------
// Self cal (per-card I/O comp page)
// ---------------------------------------------------------------------------

// Encoder push: "page written" -> back to "captured"; on the OUT1 sub-mode
// with every step captured -> request the flash save (returns 1, the main
// loop does it); anywhere else -> restart the window of this sub-mode.
uint8_t module_cal::selfCalButton(uint8_t idx)
{
    if (scStep == 2) {                    // page written: just clear the state
      scStep = 1 ;
      return 0 ;
    }
    if (in1Ok && out0Ok && out1Ok && idx == 2) {
      scStep = 2 ;                        // armed: the main loop writes the page
      return 1 ;
    }
    scN = 0 ; scQ = 0 ; scW[0] = scW[1] = 0 ;
    scWin = 0 ; scRetry = 0 ; scStep = 0 ;
    return 0 ;
}

// 192 LSB = 1 V -> mV (1 decimal) = lsb * 10000 / 192
static void scFmtMv(int32_t lsb, char *o, const char *lbl)
{
    int32_t v = lsb * 10000 / 192 ;
    char c = (v < 0) ? '-' : '+' ;
    if (v < 0) v = -v ;
    sprintf(o, "%s %c%4d.%d mV", lbl, c, (int)(v / 10), (int)(v % 10)) ;
}

void module_cal::drawSelfCal(display &Display, uint8_t idx)
{
    char s[40] ;
    static const char *tt[3] = {"self cal IN1", "self cal OUT0", "self cal OUT1"} ;
    scRow(Display, 0, tt[idx], calColor) ;

    if (idx == 0) {                       // IN1 short: one 1 s window
      if (scStep == 0) {
        scRow(Display, 1, "unplug any cable", in1Color) ;
        scRow(Display, 2, "short IN1 (tip-ring)", in1Color) ;
        if (scN > 0) {
          scFmtMv((int32_t)(scQ / scN), s, "DC now") ;
          scRow(Display, 3, s, in1Color) ;
        } else {
          scRow(Display, 3, "", in1Color) ;
        }
        scRow(Display, 4, "measuring 1 s...", whiteColor) ;
      } else {
        scFmtMv(in1Off, s, "IN offset") ;
        scRow(Display, 1, s, in1Color) ;
        scRow(Display, 2, "", in1Color) ;
        scRow(Display, 3, "", in1Color) ;
        scRow(Display, 4, scStep == 2 ? "page written" : "captured - push to retry",
              calColor) ;
      }
      return ;
    }

    // OUT0 / OUT1: two 1 s windows (0 V offset, +1 V gain)
    const char *nm = (idx == 1) ? "OUT0" : "OUT1" ;
    const int16_t off  = (idx == 1) ? out0Off  : out1Off  ;
    const int16_t gain = (idx == 1) ? out0Gain : out1Gain ;
    if (scStep == 0) {
      sprintf(s, "cable %s -> IN1", nm) ;
      scRow(Display, 1, s, in1Color) ;
      if (scWin == 0) {
        scRow(Display, 2, "remove IN1 short first", in1Color) ;
        if (scN > 0) {
          scFmtMv((int32_t)(scQ / scN), s, "0V now") ;
          scRow(Display, 3, s, in1Color) ;
        } else {
          scRow(Display, 3, "", in1Color) ;
        }
        scRow(Display, 4, scRetry ? "no signal - check cable" : "0V window (push: retry)",
              (scRetry ? calColor : whiteColor)) ;
      } else {
        scFmtMv(scW[0], s, "0V") ;
        scRow(Display, 2, s, in1Color) ;
        if (scN > 0) {
          int32_t live = (int32_t)(scQ / scN) ;
          scFmtMv(live, s, "1V now") ;
          scRow(Display, 3, s, in1Color) ;
          // live guard: 0.5 s into the +1 V window the level must have moved
          // ~+1 V from the 0 V mean. If it has not, the cable is not on the
          // right jack - tell the user mid-window, not after the 2 s pair.
          int32_t dv = live - scW[0] ; if (dv < 0) dv = -dv ;
          const bool noStep = (scN > 22200u) && (dv < 64) ;
          scRow(Display, 4, (scRetry || noStep) ? "no +1V: check cable!"
                                                : "1V window (push: retry)",
                (scRetry || noStep) ? calColor : whiteColor) ;
        } else {
          scRow(Display, 4, "1V window (push: retry)", whiteColor) ;
        }
      }
    } else {
      // captured: recompute the two window means from the stored offset/gain
      // (scW is shared and holds the LAST sub-mode's windows)
      int32_t w0 = (int32_t)off + (int32_t)in1Off ;
      int32_t w1 = w0 + (3145728L / (gain ? gain : 16384)) ;
      scFmtMv(w0, s, "0V") ;
      scRow(Display, 1, s, in1Color) ;
      scFmtMv(w1, s, "1V") ;
      scRow(Display, 2, s, in1Color) ;
      int32_t gv = (int32_t)gain * 10000 / 16384 ;
      sprintf(s, "gain %d.%04d", (int)(gv / 10000), (int)(gv % 10000)) ;
      scRow(Display, 3, s, calColor) ;
      if (scStep == 2)
        scRow(Display, 4, "page written", calColor) ;
      else if (idx == 2)
        scRow(Display, 4, (in1Ok && out0Ok && out1Ok) ? "push: WRITE page"
                                                      : "need IN1 + OUT0 + OUT1",
              calColor) ;
      else
        scRow(Display, 4, "captured - push to retry", calColor) ;
    }
}
