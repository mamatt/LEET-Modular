#include "module_cal.h"
#include <stdio.h>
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

void module_cal::drawStatus(display &Display, uint8_t idx, uint16_t raw)
{
    if (idx > 2) return ;
    static const uint16_t pc[3] = {potUpperRightColor, potLowerRightColor,
                                   potLowerLeftColor} ;
    char s[40] ;
    // kept short (<= ~20 chars) so it never reaches the pot value at x>=194
    switch (potCal.state[idx]) {
      case 0:
        sprintf(s, "raw:%4d  LOW + push", raw) ;
        break ;
      case 1:
        sprintf(s, "raw:%4d  HIGH + push", raw) ;
        break ;
      default:
        sprintf(s, "min:%4d  max:%4d  OK",
                potCal.min[idx], potCal.max[idx]) ;
        break ;
    }
    // band between the scope frame (ends y=165) and the pot line (y=180)
    Display.fillRectangle(0, 166, 240, 14, blackColor) ;
    Display.putStr(s, 0, 166, pc[idx], blackColor) ;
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
        vco.phaseC = 450 ;
        out0 = out1 = (uint16_t)vco.triangle(vco.phaseC, potLR << 4) ;
        s0 = in0 * 2 - 2048 ; s1 = out0 * 2 - 2048 ; trig = vco.phaseTrig ;
        break ;

      case mode_in2_to_out1:            // connect OUT 0 -> IN 1 and match the triangles
        vco.phaseC = 450 ;
        out0 = out1 = (uint16_t)vco.triangle(vco.phaseC, potLR << 4) ;
        s0 = in1 * 2 - 2048 ; s1 = out0 * 2 - 2048 ; trig = vco.phaseTrig ;
        break ;

      case mode_pass_thru:              // DAC = ADC, measure noise and crosstalk
        out0 = in0 ; out1 = in1 ;
        s0 = in0 * 2 - 2048 ; s1 = in1 * 2 - 2048 ;
        break ;

      case mode_square_A4:              // reference tone, measure frequency accuracy
        vco.phaseC = 650 ;              // 440 Hz (A4): 440 * 65536 / 44400 = 649.5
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
    }
}
