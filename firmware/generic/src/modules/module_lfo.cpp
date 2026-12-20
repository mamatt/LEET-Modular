
#include "module_lfo.h"
#include "module_vco.h"
#include "res/colors.h"
#include "drivers/display.h"

extern module_vco vco;   // for getPhase() (note CV -> log LUT step)

/*  LFO - 10 sub-modes, integer core (no soft-float in the audio path).

    I/O mapping (see main.cpp, case modeLFO):
      note   = IN 0 (anAvg[0])        : rate CV, 1 V/oct
      in1    = IN 1 (anRaw[1], raw)   : role depends on the sub-mode
      level  = "Levl" pot (anAvg[3])  : output level 0..100 %
      octave = "Octv" pot (anAvg[4])  : +0..8 octaves of rate
      fine   = "Rate" pot (anAvg[2])  : rate fine tune (with deadzone)

    Per sub-mode, IN 1 does:
      sine/square/saw/triangle : FM of the rate, +-100 % (0 V = no FM)
      square duty              : duty cycle 0..100 %
      tri morph                : shape, reverse saw -> triangle -> saw
      3x unison                : detune width of the 3-sine unison
      sync                     : reset - rising edge (crossing 0 V) -> phase 0
      clock                    : (unused; the Levl pot = pulse width)
      random                   : slew of the sample & hold

    NUMERICS:
      - the rate comes from the VCO note LUT (vco.getPhase, a Q16 step read)
        divided by 128 (>> 7), accumulated in a uint32 Q16 phase that wraps
        at 2^32 = one period. No float anywhere.
        Range: 0 V ~ 0.2 Hz .. ~50 Hz at +8 oct pot .. ~260 Hz max.
      - waveforms are derived from the 16-bit phase: sine via the shared
        256-entry Q15 table (sintab.inc) + 8-bit interpolation, saw /
        triangle / square via shifts, morph via integer blends.
        No division anywhere.
      - all outputs are bounded to 1088..3008 (+-4.7 V) by construction:
        every waveform is centered on 2048 with amplitude <= 960, scaled
        by the Levl pot (0..4095).
*/

// 256-entry sine (Q15) - shared with the VCF
static const int16_t lfoSinTab[256] = {
#include "sintab.inc"
};

// Q15 sine from a Q16 phase (table + 8-bit linear interpolation)
int16_t module_lfo::sine16(uint32_t phaseQ16)
{
    uint16_t p = phaseQ16 >> 16;
    uint16_t idx  = p >> 8;
    uint16_t frac = p & 0xFF;
    int32_t a = lfoSinTab[idx];
    int32_t b = lfoSinTab[(idx + 1) & 0xFF];
    return (int16_t)(a + (((b - a) * (int32_t)frac) >> 8));
}

int16_t module_lfo::process(uint8_t sub, uint16_t note, uint16_t in1, uint16_t level, uint16_t octave, uint16_t fine)
{
    // rate: VCO note LUT / 128 (the LUT is now a Q16 step, so >> 7).
    // 0 V ~ 0.2 Hz (5 s/period), +8 oct pot ~ 50 Hz, max ~ 260 Hz (audio-rate FM territory)
    uint32_t stepQ16 = vco.getPhase(note, octave, fine) >> 7;

    // FM on the 4 base shapes: +-100 % of the rate, 0 V = no FM, depth x Levl
    if (sub <= mode_lfo_triangle)
    {
        int32_t m = ((int32_t)in1 - 2048) * (int32_t)level >> 11;   // -4096..+4095
        stepQ16 = (uint32_t)(((uint64_t)stepQ16 * (4096 + m)) >> 12);
    }

    uint32_t prevPh = ph;
    ph += stepQ16;
    uint8_t wrap = (ph < prevPh) ? 1 : 0;
    phaseTrig = wrap;
    uint16_t p = ph >> 16;                                          // 0..65535

    // level-scaled +-960 (used by the square-family modes)
    int32_t hi = 2048 + ((960 * (int32_t)level) >> 12);
    int32_t lo = 2048 - ((960 * (int32_t)level) >> 12);

    switch (sub)
    {
      case mode_lfo_sine:
      {
        int32_t t = (int32_t)sine16(ph) * (int32_t)level >> 15;     // +-4095
        return (int16_t)(2048 + ((t * 960) >> 12));                   // +-959
      }

      case mode_lfo_square:
        return (int16_t)((p < 32768) ? hi : lo);

      case mode_lfo_saw:
      {
        int32_t w = (1088 + (((int32_t)p * 1920) >> 16)) - 2048;    // +-960
        return (int16_t)(2048 + ((w * (int32_t)level) >> 12));
      }

      case mode_lfo_triangle:
      {
        int32_t raw = (p < 32768) ? (1088 + (((int32_t)p * 3840) >> 16))
                                  : (3008 - (((int32_t)(65535 - p) * 3840) >> 16));
        int32_t w = raw - 2048;                                     // +-960
        return (int16_t)(2048 + ((w * (int32_t)level) >> 12));
      }

      case mode_lfo_duty:
      {
        uint32_t d = ((uint32_t)in1 * (uint32_t)level) >> 8;        // 0..65535
        return (int16_t)((p < d) ? hi : lo);
      }

      case mode_lfo_morph:
      {
        // UNIPOLAR morph (like the VCO tri morph, MT.1.4.5): 0 V = triangle,
        // +5 V = saw. The old map (in1*level>>8, 0..65535 over -5..+5V) needed
        // negative voltage for the reverse-saw half - a 0..+5V CV only covered
        // triangle->saw, and `level` scaled the morph range (a moderate level
        // nearly killed the CV). The reverse saw is a phase-shifted saw, so
        // nothing is lost. `level` is now a pure output level.
        int32_t dv = (int32_t)in1 - 2048;
        if (dv < 0)    dv = 0;
        if (dv > 2047) dv = 2047;
        uint32_t sh = 32768 + ((uint32_t)dv << 4);   // 32768..65520 (triangle..saw)
        int32_t r  = 1088 + (((int32_t)p * 1920) >> 16);            // rising saw
        int32_t t  = (p < 32768) ? (1088 + (((int32_t)p * 3840) >> 16))
                                 : (3008 - (((int32_t)(65535 - p) * 3840) >> 16));
        int32_t raw = (t * (65535 - sh) + r * (sh - 32768)) >> 15;   // sh >= 32768
        int32_t w = raw - 2048;
        return (int16_t)(2048 + ((w * (int32_t)level) >> 12));
      }

      case mode_lfo_3x:
      {
        // UNIPOLAR detune (like the VCO 3x, MT.1.4.5): 0 V = unison (no
        // detune), +5 V = max width. The old map (in1*level>>14 over -5..+5V)
        // put "no detune" at -5V, so a 0..+5V CV started at half width and
        // could never reach the unison. Now 0 V = unison, +5 V = max.
        int32_t dv = (int32_t)in1 - 2048;
        if (dv < 0)    dv = 0;
        if (dv > 2047) dv = 2047;
        uint32_t off = (((uint32_t)dv * (uint32_t)level) >> 13) << 16;  // 0..~1023 units
        int32_t s = (int32_t)sine16(ph - off) + sine16(ph) + sine16(ph + off);
        int32_t t = (s / 3) * (int32_t)level >> 15;
        return (int16_t)(2048 + ((t * 960) >> 12));
      }

      case mode_lfo_sync:
      {
        if (in1 > 2048 && lastIn1 <= 2048) { ph = 0; p = 0; }       // rising edge
        lastIn1 = in1;
        int32_t raw = (p < 32768) ? (1088 + (((int32_t)p * 3840) >> 16))
                                  : (3008 - (((int32_t)(65535 - p) * 3840) >> 16));
        int32_t w = raw - 2048;
        return (int16_t)(2048 + ((w * (int32_t)level) >> 12));
      }

      case mode_lfo_clock:
      {
        uint32_t wdt = ((uint32_t)level * 65536) >> 12;            // pulse width 0..65535
        return (int16_t)((p < wdt) ? 3008 : 1088);
      }

      case mode_lfo_random:
      {
        if (wrap)
        {
          uint32_t lb = rnd & 1;
          rnd = (rnd >> 1) ^ (lb ? 0x80000057u : 0u);
          rndTarget = (((int32_t)(rnd & 0x3FFF) - 8192) << 2);     // Q15 +-32768
        }
        uint32_t t2 = (in1 > 2048) ? (uint32_t)(in1 - 2048) : 0;
        uint32_t alpha = 4096 - ((t2 * 4094) >> 12);              // 0 V = instant, +5 V = slowest
        rndHold += ((rndTarget - rndHold) * (int32_t)alpha) >> 12;
        int32_t t3 = rndHold * (int32_t)level >> 15;
        return (int16_t)(2048 + ((t3 * 960) >> 12));
      }

      default:
        return 2048;
    }
}
