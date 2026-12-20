
#include "module_phaser.h"
#include "res/colors.h"

/*  Phaser - 8 first-order all-pass stages in series, swept by an internal
    triangle LFO. Pure fixed point (no soft-float, no int64, no division)
    in the spirit of the Delay module.

    I/O mapping (see case modePhaser in main.cpp):
      in0   = IN 0 (anRaw[0])    : input signal
      rate  = "Rate" pot (anAvg[2]) : sweep speed 0 Hz .. ~4 Hz
      depth = "Dpth" pot (anAvg[4]) : sweep width
      mix   = "Mix " pot (anAvg[3]) : dry/wet
      in1   = IN 1 (anRaw[1])    : extra depth (0 V = none, +5 V = full)

    NUMERICS:
      - all-pass stage (Q12 coefficient A, 0..4095 = 0..~1.0):
            y = (A*(x - y[n-1]) + 4096*x[n-1]) >> 12
        pole at z = -A/4096, |pole| < 1 -> always stable.
      - 8 stages sharing the same coefficient; the summed dry+wet creates
        the moving notch (classic phaser). A in 0.125..0.875 keeps the pole
        <= 0.875 so transients decay in a few samples.
      - the sweep is a triangle from a Q16 phase (step from the Rate pot);
        it modulates A around PHASER_BASE by +/- (depth * PHASER_SWEEP_MAX).
        depth 0 -> A constant -> static notch (bypass with Mix = 0).
      - working centered on 0 (int32) so the DC offset never accumulates.
      - the mix is a TRUE phaser sum: out = dry + Mix*wet (NOT a convex
        blend, which cannot cancel the dry -> no notch, the "effect not
        perceptible" heard at the bench). Clamped at the chain ceiling
        1088..3008 (+-5 V), the same as every other module.
*/

#define PHASER_STAGES    8
#define PHASER_BASE     2048   // Q12 = 0.5  -> mid-band notch
#define PHASER_SWEEP_MAX 1536  // Q12 = 0.375 -> A in 0.125..0.875

uint16_t module_phaser::process(uint16_t in0, uint16_t rate, uint16_t depth, uint16_t mix, uint16_t in1)
{
    // ---- internal sweep LFO (triangle 0..4095) ----
    uint32_t stepQ16 = ((uint32_t)rate * 6) >> 12;   // 0..6 -> 0..~4 Hz
    ph += stepQ16;
    uint16_t p = ph >> 16;
    uint16_t tri12 = (p < 32768) ? (p >> 3) : ((65535 - p) >> 3);

    // ---- depth: pot + IN 1 CV (added, clamped 0..4095) ----
    // Same floating-jack treatment as the Delay / Chorus: an unconnected
    // IN 1 picks up mains hum + drift, so the CV is dead-zoned (below
    // ~0.33 V = inaudible depth) and tracked by a fractional one-pole
    // (alpha = 1/4096, tau ~92 ms): -29 dB at 50 Hz, still follows a
    // clean modulation CV.
    int32_t cvT = (int32_t)in1 - 2048;
    if (cvT > -64 && cvT < 64) cvT = 0;
    acc += cvT - cvSm;
    if (acc >= 4096)       { cvSm += acc >> 12 ; acc &= 4095 ; }
    else if (acc <= -4096) { cvSm += acc >> 12 ; acc &= 4095 ; }
    int32_t d = (int32_t)depth + cvSm;
    if (d < 0)    d = 0;
    if (d > 4095) d = 4095;

    // ---- swept all-pass coefficient A (Q12) ----
    int32_t sweep = ((int32_t)d * PHASER_SWEEP_MAX) >> 12;                    // 0..1536
    int32_t A = PHASER_BASE + ((((int32_t)tri12 - 2048) * sweep) >> 11);      // BASE +/- sweep
    if (A < 0)    A = 0;
    if (A > 4095) A = 4095;

    // ---- 8 all-pass stages (centered int32, DC = 0) ----
    int32_t sig = (int32_t)in0 - 2048;
    int32_t dry = sig;
    for (int i = 0; i < PHASER_STAGES; i++)
    {
        int32_t xp = xp_[i];
        int32_t yp = yp_[i];
        int32_t yn = ((int32_t)A * (sig - yp) + 4096 * xp) >> 12;
        xp_[i] = sig;
        yp_[i] = yn;
        sig = yn;
    }

    // ---- phaser mix: dry + wet (NOT a convex blend) ----
    // A convex blend (1-m)*dry + m*wet can NEVER cancel the dry: at m = 100%
    // the output is the all-pass signal itself (|H| = 1 -> flat magnitude,
    // no notch at all) and even at m = 50% the "notch" is a single-bin zero
    // (inaudible). Measured: 0 dB of notch at full mix, -6 dB at 25/75 %.
    // The classic phaser SUMS dry + wet: where the swept all-passes are 180
    // deg out of phase the two cancel (the moving notch, -inf dB at 50/50)
    // and the level swings -6..+3.5 dB around unity as the notch passes -
    // the audible "sweep". The sum can reach +-2x the input, so it is
    // clamped at the chain ceiling (+-960 LSB = +-5 V, like every other
    // module): a full-scale input at 50/50 clips gently at the standard bus
    // level, a normal-level input never does.
    int32_t out = dry + ((int32_t)sig * (int32_t)mix >> 12) + 2048;
    if (out < 1088)    out = 1088;
    if (out > 3008)    out = 3008;
    return (uint16_t)out;
}
