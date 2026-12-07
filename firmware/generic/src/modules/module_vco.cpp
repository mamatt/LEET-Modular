
#include "module_vco.h"
#include "res/colors.h"
#include "res/images.h"
#include "drivers/display.h"
#include <stdio.h>

extern "C" {
    #include "gd32vf103.h"
    extern const uint32_t freq[2113];
}

/*  VCO - 12 sub-modes, 4 shapes x {am, fm} + shape-specific (pw / morph / 3x).

    I/O mapping (see main.cpp, case modeVCO):
      note   = IN 0 (anAvg[0])        : CV note, 1 V/oct
      in1    = IN 1 (anRaw[1], raw)   : modulation CV, role depends on sub-mode
      level  = "Levl" pot (anAvg[3])  : depth of the IN 1 modulation
      octave = "Octv" pot (anAvg[4])  : +0..8 octaves
      fine   = "Note" pot (anAvg[2])  : fine tune, +-1 octave (with deadzone)

    Per sub-mode, IN 1 does:
      sine/square/saw/triangle : AM, 0..100 % (-5 V = 0, 0 V = half, +5 V = max)
      *_fm                     : FM, +-100 % of the frequency, 0 V = no FM
      square pw                : duty cycle 0..100 %
      tri morph                : shape, reverse saw (0 %) -> triangle (50 %) -> saw (100 %)
      *_3x                     : detune width of the 3-oscillator unison

    NUMERICS (fixed-point rewrite, no float in the audio path):
      - phase accumulators are Q16, one period = 2^32 (65536 units x 65536).
        The freq[2113] LUT gives the Q16 phase step for CV -3 V .. +8 V
        (regenerated WITHOUT the old factor 2 that made the VCO sound one
        octave above the LUT's note; 0 V = ~65 Hz).
      - sine uses the 256-entry Q15 table shared with the LFO (sintab.inc)
        with 8-bit linear interpolation, replacing the float A&S polynomial.
      - the float phase accumulator is gone: it ran on soft-float (no FPU)
        and its non-uniform rounding added per-sample phase jitter, heard as
        a broadband hiss inside the VCF passband. Integer accumulation is
        exact, so the output is now bit-clean for a given CV.
      - all outputs are bounded to 1088..3008 (+-4.7 V) by construction:
        AM is a convex combo, FM only scales the step, the 3x stacks average
        three equal-weighted oscillators (the old triangle3x weighted the
        center osc 2x, bug fixed).
      - getPhase clamps its sum to 0..65535 before the LUT: extreme low CV
        used to wrap through uint16_t and land on the HIGH frequency clamp.

    The sine/square/triangle/fold primitives are also used by the LFO and
    Calibration modes, so they stay public with their pre-rework signatures.
*/

// 256-entry sine (Q15) - shared with the LFO
static const int16_t vcoSinTab[256] = {
#include "sintab.inc"
};

// Q15 sine from a Q16 phase (table + 8-bit linear interpolation)
static int16_t sine16(uint32_t phaseQ16)
{
    uint16_t p = phaseQ16 >> 16;
    uint16_t idx  = p >> 8;
    uint16_t frac = p & 0xFF;
    int32_t a = vcoSinTab[idx];
    int32_t b = vcoSinTab[(idx + 1) & 0xFF];
    return (int16_t)(a + (((b - a) * (int32_t)frac) >> 8));
}

// ================= single oscillators =======================================

// sine - Q15 table, 1088..3008
uint16_t module_vco::sine(uint32_t step)
{
    phase += step;
    if ((phase >> 16) > 32768u && (oldPhase >> 16) < 32768u)
        phaseTrig = 1;
    else
        phaseTrig = 0;
    oldPhase = phase;
    return (uint16_t)(2048 + (((int32_t)sine16(phase) * 960) >> 15));
}

// square - pw (16 bit) controls pulse width / duty cycle, 1088/3008
uint16_t module_vco::square(uint32_t step, uint16_t pw)
{
    phase += step;
    if ((phase >> 16) > 32768u && (oldPhase >> 16) < 32768u)
        phaseTrig = 1;
    else
        phaseTrig = 0;
    oldPhase = phase;
    if ((phase >> 16) > (uint32_t)pw)
        return (1088); // -4.7V
    else
        return (3008); // +4.7V
}

// saw<->triangle morph - shape (16 bit): 0 = reverse saw, 32768 = triangle, 65535 = saw
uint16_t module_vco::triangle(uint32_t step, uint16_t shape)
{
    phase += step;
    if ((phase >> 16) > 32768u && (oldPhase >> 16) < 32768u)
        phaseTrig = 1;
    else
        phaseTrig = 0;
    oldPhase = phase;
    return morphRamp(phase, shape);
}

// ================= 3-oscillator unison stacks ===============================

// 3 squares: center, -dist, +dist, equal weights, +-320 around 2048
uint16_t module_vco::square3x(uint32_t step, uint16_t dist)
{
    uint32_t d = (uint32_t)dist * 65536u;
    phase2 += step;
    if ((phase2 >> 16) > 32768u && (oldPhase >> 16) < 32768u) phaseTrig = 1;
    else phaseTrig = 0;
    oldPhase = phase2;

    phase1 += (uint32_t)((int32_t)step - (int32_t)d);   // detune > step: runs in reverse
    phase3 += step + d;

    int16_t s1 = ((phase1 >> 16) > 32768u) ? -320 : 320;
    int16_t s2 = ((phase2 >> 16) > 32768u) ? -320 : 320;
    int16_t s3 = ((phase3 >> 16) > 32768u) ? -320 : 320;
    return (uint16_t)(2048 + s1 + s2 + s3);
}

// 3 morph ramps (saw or triangle), equal weights
uint16_t module_vco::stack3x(uint32_t step, uint16_t dist, uint16_t shape)
{
    uint32_t d = (uint32_t)dist * 65536u;
    phase2 += step;
    if ((phase2 >> 16) > 32768u && (oldPhase >> 16) < 32768u) phaseTrig = 1;
    else phaseTrig = 0;
    oldPhase = phase2;

    phase1 += (uint32_t)((int32_t)step - (int32_t)d);   // detune > step: runs in reverse
    phase3 += step + d;

    // morphRamp only (not triangle(), which would advance the main `phase`)
    uint32_t sum = (uint32_t)morphRamp(phase1, shape)
                 + (uint32_t)morphRamp(phase2, shape)
                 + (uint32_t)morphRamp(phase3, shape);
    return (uint16_t)(sum / 3);   // 1087..3007
}

// ================= morphology ramp ==========================================

// ramp value for a Q16 phase:
// shape 0 = reverse saw (falling), 32768 = triangle, 65535 = saw (rising)
uint16_t module_vco::morphRamp(uint32_t ph, uint16_t shape)
{
    uint16_t p = (uint16_t)(ph >> 16);   // 0..65535
    if (shape == 0 || (uint32_t)p < (65535u - (uint32_t)shape))
        return (uint16_t)(3007 - (((uint32_t)p * 1920u) / (65535u - (uint32_t)shape)));
    else
        return (uint16_t)(3007 - (((uint32_t)(65535u - p) * 1920u) / (uint32_t)shape));
}

// ================= note CV -> phase step ====================================

// deadzone on the fine pot (bottom ~12 %)
uint16_t module_vco::deadzone(uint16_t tmp) {
  if (tmp < 255)
    return (0);
  else
    return (tmp - 255);
};

// CV (1472 = -3 V .. 3584 = +8 V) -> Q16 phase step per sample
uint32_t module_vco::ad2phase(uint16_t in) {
  if (in < 1472)      // below -3V
    return (freq[0]);
  else if (in > 3584) // above +8V
    return (freq[2112]);
  else
    return (freq[in - 1472]);
}

uint32_t module_vco::getPhase(int cv, int octave, int note ) {
  uint8_t p_note = deadzone(note) >> 4;                           // one octave = 192 AD steps (1V)
  uint16_t p_octave = (octave >> 9) * 192;                        // 4096/512 => 8 octaves
  int sum = cv + p_octave - (192 << 1) + p_note;
  if (sum < 0) sum = 0;          // no uint16_t wrap: extreme low CV stays at min freq
  else if (sum > 65535) sum = 65535;
  phaseC = ad2phase((uint16_t)sum);                                // convert CV to log scale
  return (phaseC);
}

// fold - legacy, used by the LFO mode
int16_t module_vco::fold(int16_t tmp) {
  do
  {
    if (tmp < 1088)
      tmp = (1088 * 2 - tmp);
    if (tmp > 3008)
      tmp = (3008 * 2 - tmp);
  } while (tmp < 1088 || tmp > 3008);
  return (tmp);
};

// ================= main sample processing ===================================

int16_t module_vco::process(uint8_t sub, uint16_t note, uint16_t in1, uint16_t level, uint16_t octave, uint16_t fine)
{
    uint32_t step = getPhase(note, octave, fine);

    switch (sub)
    {
      // ---- AM : IN 1 = level 0..100 % (-5 V = 0, 0 V = half, +5 V = max) ----
      case mode_sine:
      case mode_square:
      case mode_saw:
      case mode_triangle:
      {
        uint32_t g = ((uint32_t)in1 * level) >> 12;                // Q12, 0..4095
        int32_t w;
        switch (sub)
        {
          case mode_sine:   w = (int32_t)sine(step) - 2048; break;
          case mode_square: w = (int32_t)square(step, 32768) - 2048; break;
          case mode_saw:    w = (int32_t)triangle(step, 65535) - 2048; break;
          default:          w = (int32_t)triangle(step, 32768) - 2048; break;
        }
        return (int16_t)(2048 + ((w * (int32_t)g) >> 12));         // bounded 1088..3008
      }

      // ---- FM : IN 1 = +-100 % of the frequency, 0 V = no FM ----
      case mode_sine_fm:
      case mode_square_fm:
      case mode_saw_fm:
      {
        int32_t m = ((int32_t)in1 - 2048) * (int32_t)level >> 11;  // Q12, -4096..+4095
        uint32_t s = (uint32_t)(((uint64_t)step * ((uint32_t)(4096 + m))) >> 12);  // 0 = stopped osc
        int32_t w;
        switch (sub)
        {
          case mode_sine_fm:   w = (int32_t)sine(s) - 2048; break;
          case mode_square_fm: w = (int32_t)square(s, 32768) - 2048; break;
          default:             w = (int32_t)triangle(s, 65535) - 2048; break;
        }
        return (int16_t)(2048 + w);
      }

      // ---- square pw : IN 1 = duty cycle 0..100 % ----
      case mode_square_pw:
        return (int16_t)square(step, (uint16_t)(((uint32_t)in1 * level) >> 8));

      // ---- tri morph : IN 1 = shape, reverse saw (0 %) -> triangle (50 %) -> saw (100 %) ----
      case mode_tri_morph:
        return (int16_t)triangle(step, (uint16_t)(((uint32_t)in1 * level) >> 8));

      // ---- 3x unison : IN 1 = detune width ----
      case mode_square_3x:
        return (int16_t)square3x(step, (uint16_t)(((uint32_t)in1 * level) >> 17));
      case mode_saw_3x:
        return (int16_t)stack3x(step, (uint16_t)(((uint32_t)in1 * level) >> 17), 65535);
      case mode_tri_3x:
        return (int16_t)stack3x(step, (uint16_t)(((uint32_t)in1 * level) >> 17), 32768);

      default:
        return (int16_t)sine(step);
    }
}
