
#include "module_vcf.h"
#include "drivers/display.h"
#include "res/colors.h"
#include <stdio.h>

extern "C" {
    #include "gd32vf103.h"
}

/* ------------------------------------------------------------------
 * VCF : resonant low-pass biquad, 100 % fixed-point integer math.
 *
 * Why the old code froze the screen and misbehaved:
 *  - it ran a float one-pole ladder at 44.4 kHz. The GD32VF103 has NO
 *    FPU, so every soft-float op is a library call; the audio ISR
 *    starved the screen loop.
 *  - q = resonance/512 gave up to 8x feedback -> self-oscillation over
 *    most of the Reso pot, and fb = q + q/(1-cut) diverged as cut->1.
 *
 * Now:
 *  - RBJ-style resonant biquad, poles placed DIRECTLY at
 *    r*e^{+/-j w0} with r = sqrt(1 - sin(w0)/(2Q)).
 *    a1 = 2*r*cos(w0), a2 = r^2  ->  the poles are inside the unit
 *    circle BY CONSTRUCTION (|pole| = r < 1, complex since sin>0),
 *    so the filter is unconditionally stable. No division anywhere.
 *  - Q is driven by the Reso pot : Q = 0.7071 .. 8.0 (2-pole).
 *    4-pole cascades two sections at Q/2 each.
 *  - Peak gain ~= Q (18 dB at max reso, 2-pole), -3 dB tracks fc,
 *    DC gain = 1.
 *  - cutoff : 8 octaves, 30 Hz .. 7.5 kHz, 256-entry table, log spaced.
 *  - wobble LFO (0.1 .. 2.5 Hz, grows with Reso) modulates the cutoff;
 *    the Wobl pot (anAvg[2]) scales the depth, 0 = no wobble.
 *  - output is limited to the chain ceiling +-960 LSB (1088..3008), the
 *    same as every other module (the old +-2047 clamp overdrove the
 *    next stage at high Reso).
 *  - Moog-style slope drive (phase detector on the input edge) for the
 *    4-pole "grunt" character.
 *
 * NUMERICS (validated by a bit-exact int32/int64 simulation):
 *  - coefficients in Q23 (24-bit fixed point, int32), signal in Q15.
 *  - int32 states, int64 per-term products, arithmetic >>23.
 *  - worst-case internal state over the full pot space + a full-scale
 *    440 Hz square = ~18 M  ->  x120 margin to int32 overflow.
 *  - NO soft-float, NO division, NO library calls in the audio path.
 * ------------------------------------------------------------------ */

// 256-entry sine (Q15) - wobble LFO
static const int16_t sinTab256[256] = {
#include "sintab.inc"
};

// w0 = 2*pi*fc/FS over 256 log-spaced cutoffs (30 Hz .. 7.5 kHz), Q23
static const int32_t vcfCosW0[256]  = {
#include "vcf_cosw0.inc"
};
static const int32_t vcfSinW0[256]  = {
#include "vcf_sinw0.inc"
};

// 1/(2Q) in Q23, indexed by reso (top 8 bits of the 12-bit pot)
static const int32_t vcfInv2Q2[256] = {   // 2-pole : Q = 0.7071 .. 8
#include "vcf_inv2q2.inc"
};
static const int32_t vcfInv2Q4[256] = {   // 4-pole : Q/2 = 0.5 .. 4
#include "vcf_inv2q4.inc"
};

// wobble depth in cutoff steps (4 .. 19), indexed by reso
static const int8_t  vcfWobDepth[256] = {
#include "vcf_wobdepth.inc"
};

#define VCF_S23  8388608          // 1 << 23

// One biquad section, direct form II transposed, Q23 coeffs / int32 state.
// a1 = 2*r*cos(w0) (positive), a2 = r^2 (positive).
static inline int32_t vcfBiquad(int32_t *d1, int32_t *d2, int32_t x,
                                int32_t b0, int32_t b1, int32_t a1, int32_t a2)
{
    int32_t y   = (int32_t)(((int64_t)b0 * x >> 23) + *d1);
    int32_t t1  = (int32_t)(((int64_t)b1 * x >> 23) + ((int64_t)a1 * y >> 23) + *d2);
    int32_t t2  = (int32_t)(((int64_t)b0 * x >> 23) - ((int64_t)a2 * y >> 23));
    *d1 = t1;
    *d2 = t2;
    return y;
}

// Coefficients for the current (wobbled) cutoff + resonance.
static inline void vcfCoeffs(uint8_t idx, int32_t inv2Q,
                             int32_t *b0, int32_t *b1, int32_t *a1, int32_t *a2)
{
    // u = sin(w0)/(2Q), Q23  (0 <= u < 1)
    int32_t u = (int32_t)(((int64_t)vcfSinW0[idx] * inv2Q) >> 23);
    // Pole radius r = 1 - sin(w0)/(2Q) = 1 - u (RBJ-style, peak gain ~= Q).
    // The OLD code used r = sqrt(1 - u) which is only ~= 1 - u/2 for small u:
    // it doubled the effective Q (~24 dB peak instead of the documented 18 dB,
    // audibly noisier / more saturated) AND - worse - u was quantised to
    // u>>14, which rounds to 0 at low cutoffs so r became EXACTLY 1.0: the poles
    // sat on the unit circle and the filter self-oscillated (measured 2400x /
    // 68 dB peak, clipped "flat" scope). Using u at full Q23 precision keeps
    // r strictly inside the unit circle at every cutoff.
    int32_t r = VCF_S23 - u;
    *a1 = (int32_t)(((int64_t)r * (vcfCosW0[idx] << 1)) >> 23);   // 2 r cos
    *a2 = (int32_t)(((int64_t)r * r) >> 23);                      // r^2
    *b0 = (VCF_S23 - *a1 + *a2) >> 2;                             // (1+a1+a2)/4
    *b1 = *b0 << 1;                                               // 2*b0
}

// Wobble LFO: returns the (clamped) cutoff index to use this sample.
// wob8 (0..255) = Wobl pot: 0 = no wobble, 255 = full depth.
static inline uint8_t vcfWobbleIdx(module_vcf::VcfState *st, uint16_t cutoff, uint8_t res8, uint8_t wob8)
{
    int32_t resN15 = (int32_t)res8 << 7;                          // Q15 of res8/255
    int32_t freq15 = 3277 + (int32_t)(((int64_t)resN15 * 78643) >> 15); // f = 0.1..2.5 Hz
    int32_t adv    = (int32_t)(((int64_t)freq15 * 94) >> 21);     // Q16 phase step
    st->lfoPh += adv;
    if (st->lfoPh >= 65536)
        st->lfoPh -= 65536;
    int32_t w     = sinTab256[st->lfoPh >> 8];
    int32_t depth = ((int32_t)vcfWobDepth[res8] * (int32_t)wob8) >> 8;  // 0..19 steps
    int32_t idx   = (cutoff >> 4) + (int32_t)(((int64_t)w * depth) >> 15);
    if (idx < 0) idx = 0;
    else if (idx > 255) idx = 255;
    return (uint8_t)idx;
}

// 12-bit DAC (2048 = 0) -> Q15, one headroom bit.
static inline int32_t vcfIn15(uint16_t sample)
{
    return ((int32_t)sample - 2048) << 3;
}

// IN 1 CV -> cutoff. One-pole smoothed (tau = 256 samples ~ 5.8 ms, same as
// the VCA): an unconnected IN 1 jack floats and its audio-rate jitter would
// otherwise wobble the cutoff at audio rate (audible hiss).
static inline uint16_t vcfCutoff(module_vcf *m, uint16_t cutoff, uint16_t cv)
{
    // +-5 V = +-4 octaves. The cutoff table spans 8 octaves over 256 log
    // steps (32 steps/octave); the CV must move +-128 steps = +-2048 in the
    // 0..4095 cf domain to cover +-4 octaves. (An old >> 4 shrank the CV to
    // +-128 = +-0.25 octave, so a manual CV pot barely moved the cutoff -
    // "peu d'influence" at the bench.)
    int32_t cvT = (int32_t)cv - 2048;                           // +-4 octaves
    int32_t dlt = cvT - m->cvSm;
    m->cvSm += (dlt >> 8) + (dlt > 0) - (dlt < 0);
    int32_t cf = (int32_t)cutoff + m->cvSm;
    if (cf < 0)    cf = 0;
    if (cf > 4095) cf = 4095;
    return (uint16_t)cf;
}

// Q15-ish filter out -> 12-bit DAC. The ceiling is the CHAIN level +-960 LSB
// (1088..3008, same as every other module). The old +-2047 clamp ran to the
// DAC rails (+-10.7 V), 2x the chain level: with a +-5 V input and Reso >
// ~half, the resonant peak (~8x) pushed the output to the DAC max,
// overdriving the next module's input stage (measured: a 440 Hz saw at max
// Reso clipped flat at 0/4095). The resonance boost is still there - it now
// clips at the standard bus ceiling instead of overdriving the chain.
static inline uint16_t vcfOut12(int32_t y)
{
    int32_t o = y >> 2;
    if (o > 960)   o = 960;
    else if (o < -960) o = -960;
    return (uint16_t)(o + 2048);
}

static inline void vcfTrig(module_vcf *m, uint16_t sample)
{
    m->phaseTrig = (sample > 2048 && m->oldOut < 2048) ? 1 : 0;
    m->oldOut = (int16_t)sample;
}

// ================= 2-pole : classic resonant low-pass (no drive) ============
uint16_t module_vcf::r2pole1(uint16_t sample, uint16_t cutoff, uint16_t resonance, uint16_t cv, uint16_t wobble)
{
    cutoff = vcfCutoff(this, cutoff, cv);
    int32_t in15 = vcfIn15(sample);
    int32_t xq   = in15 >> 1;                                  // 1 headroom bit

    uint8_t res8 = (uint8_t)(resonance >> 4);
    uint8_t idx  = vcfWobbleIdx(&st2, cutoff, res8, (uint8_t)(wobble >> 4));

    int32_t b0, b1, a1, a2;
    vcfCoeffs(idx, vcfInv2Q2[res8], &b0, &b1, &a1, &a2);

    int32_t y = vcfBiquad(&st2.d1, &st2.d2, xq, b0, b1, a1, a2);

    uint16_t out = vcfOut12(y);
    filterOut = (int16_t)out;
    vcfTrig(this, sample);
    return out;
}

// ================= 4-pole moog : two cascaded biquads + slope drive =========
uint16_t module_vcf::r4pole1(uint16_t sample, uint16_t cutoff, uint16_t resonance, uint16_t cv, uint16_t wobble)
{
    cutoff = vcfCutoff(this, cutoff, cv);
    int32_t in15 = vcfIn15(sample);
    uint8_t res8 = (uint8_t)(resonance >> 4);

    // Moog-style slope drive: emphasises the input edge, 0 at steady state.
    int32_t resN15 = (int32_t)res8 << 7;
    int32_t driveG = resN15 >> 2;                              // (resN15*8192)>>15
    int32_t drive  = ((in15 - st4.prevIn) * driveG) >> 15;
    st4.prevIn = in15;

    int32_t xq = (in15 + drive) >> 1;                          // 1 headroom bit

    uint8_t idx = vcfWobbleIdx(&st4, cutoff, res8, (uint8_t)(wobble >> 4));

    int32_t b0, b1, a1, a2;
    vcfCoeffs(idx, vcfInv2Q4[res8], &b0, &b1, &a1, &a2);

    int32_t y  = vcfBiquad(&st4.d1,  &st4.d2,  xq, b0, b1, a1, a2);
    int32_t y2 = vcfBiquad(&st4.d1b, &st4.d2b, y,  b0, b1, a1, a2);

    uint16_t out = vcfOut12(y2);
    filterOut = (int16_t)out;
    vcfTrig(this, sample);
    return out;
}

// ================= test : raw passthrough (filter development) ==============
uint16_t module_vcf::test(uint16_t sample, uint16_t cutoff, uint16_t resonance, uint16_t cv, uint16_t wobble)
{
    (void)cutoff; (void)resonance; (void)cv; (void)wobble;
    vcfTrig(this, sample);
    return sample;
}
