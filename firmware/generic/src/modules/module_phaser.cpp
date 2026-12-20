
#include "module_phaser.h"
#include "res/colors.h"

/*  Phaser - 4 second-order (biquad) all-pass stages in series, swept by an
    internal triangle LFO. Pure fixed point (no soft-float, no int64, no
    division) in the spirit of the Delay module.

    I/O mapping (see case modePhaser in main.cpp):
      in0   = IN 0 (anRaw[0])    : input signal
      rate  = "Rate" pot (anAvg[2]) : sweep speed 0 Hz .. ~4 Hz
      depth = "Dpth" pot (anAvg[4]) : sweep width
      mix   = "Mix " pot (anAvg[3]) : dry/wet
      in1   = IN 1 (anRaw[1])    : extra depth (0 V = none, +5 V = full)

    WHY BIQUEAD (v2, MT.1.4.3):
      The v1 design used 8 FIRST-ORDER all-pass stages. Their moving notches
      landed at 1.7..9.5 kHz (the highs, where a saw/synth has little energy),
      so the waveform barely moved and the effect was "almost imperceptible"
      at the bench. Worse, cascaded 1st-order stages accumulate phase to
      -160 deg * 8, producing SEVERAL notches whose deepest point jumps
      non-monotonically as the coefficient moves - a jumpy, unpredictable
      sweep. A 2nd-order (biquad) all-pass has a single, smooth notch per
      stage; cascading 4 of them gives the classic 4-notch phaser "whoosh"
      that sweeps the MID band (the ear-sensitive ~450 Hz .. ~5 kHz), where
      it is clearly audible and visible on the scope.

    NUMERICS:
      - biquad all-pass stage, poles at r*e^{+/-j theta} (r = 0.8 fixed,
        theta swept). Coefficients (Q12, x4096):
              CR2  = r^2          (constant  = 2621)
              C2RC = 2*r*cos(th)  (swept, 5587..6480, 256-entry table)
            y = (CR2*x[n] - C2RC*x[n-1] + 4096*x[n-2]
                 + C2RC*y[n-1] - CR2*y[n-2]) >> 12
          |H| = 1 exactly (the numerator is the palindrome of the
          denominator) -> always stable; pole radius 0.8 -> the transient
          decayed in ~5 samples.
      - the sweep is a triangle from a Q16 phase (step from the Rate pot);
        it moves theta between 0.15 and 0.55 rad (the notch band), the width
        scaled by the Depth pot. depth 0 -> theta constant -> static notch.
        The 256-entry table maps the sweep position (centered on 128) to
        C2RC = 2*r*cos(theta)*4096 for theta in 0.15..0.55 rad.
      - working centered on 0 (int32) so the DC offset never accumulates.
      - the mix is a TRUE phaser sum: out = dry + Mix*wet (NOT a convex
        blend, which cannot cancel the dry -> no notch). Clamped at the chain
        ceiling 1088..3008 (+-5 V), the same as every other module.
*/

#define PHASER_STAGES   8
#define PHASER_CR2      2621   // Q12 = r^2, r = 0.8 (fixed resonance)

// 256-entry table: C2RC = 2*r*cos(theta)*4096 for theta in 0.15..0.55 rad
// (r = 0.8). Index 0 = theta 0.15 (notch ~450 Hz), 128 = theta ~0.35 (notch
// ~1.3 kHz), 255 = theta 0.55 (notch ~4.8 kHz). Generated from
// int(round(1.6*cos(0.15 + 0.40*i/255)*4096)); do not hand-edit the values.
static const int16_t phaserC2rc[256] = {
  6480,6478,6477,6475,6474,6472,6471,6469,
  6467,6466,6464,6462,6460,6459,6457,6455,
  6453,6452,6450,6448,6446,6444,6442,6440,
  6439,6437,6435,6433,6431,6429,6427,6425,
  6423,6421,6419,6417,6414,6412,6410,6408,
  6406,6404,6401,6399,6397,6395,6393,6390,
  6388,6386,6383,6381,6379,6376,6374,6372,
  6369,6367,6364,6362,6359,6357,6354,6352,
  6349,6347,6344,6342,6339,6336,6334,6331,
  6328,6326,6323,6320,6318,6315,6312,6309,
  6306,6304,6301,6298,6295,6292,6289,6287,
  6284,6281,6278,6275,6272,6269,6266,6263,
  6260,6257,6254,6251,6247,6244,6241,6238,
  6235,6232,6229,6225,6222,6219,6216,6212,
  6209,6206,6202,6199,6196,6192,6189,6186,
  6182,6179,6175,6172,6169,6165,6162,6158,
  6155,6151,6147,6144,6140,6137,6133,6129,
  6126,6122,6118,6115,6111,6107,6104,6100,
  6096,6092,6088,6085,6081,6077,6073,6069,
  6065,6061,6058,6054,6050,6046,6042,6038,
  6034,6030,6026,6022,6018,6014,6009,6005,
  6001,5997,5993,5989,5985,5980,5976,5972,
  5968,5963,5959,5955,5951,5946,5942,5938,
  5933,5929,5924,5920,5916,5911,5907,5902,
  5898,5893,5889,5884,5880,5875,5871,5866,
  5861,5857,5852,5848,5843,5838,5834,5829,
  5824,5820,5815,5810,5805,5800,5796,5791,
  5786,5781,5776,5772,5767,5762,5757,5752,
  5747,5742,5737,5732,5727,5722,5717,5712,
  5707,5702,5697,5692,5687,5682,5676,5671,
  5666,5661,5656,5651,5645,5640,5635,5630,
  5624,5619,5614,5608,5603,5598,5592,5587
};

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

    // ---- sweep position -> table index (centered on 128) ----
    // (tri12-2048) in -2048..2047 (signed LFO), d in 0..4095 (depth).
    // off = (tri12-2048)*d >> 16 in -128..127 at full depth, so the sweep
    // width scales with the Depth pot (depth 0 -> off 0 -> static notch).
    int32_t off = (((int32_t)tri12 - 2048) * d) >> 16;
    int32_t idx = 128 + off;
    if (idx < 0)    idx = 0;
    if (idx > 255)  idx = 255;
    int32_t C2RC = phaserC2rc[idx];

    // ---- 4 biquad all-pass stages (centered int32, DC = 0) ----
    int32_t sig = (int32_t)in0 - 2048;
    int32_t dry = sig;
    for (int i = 0; i < PHASER_STAGES; i++)
    {
        int32_t xp1 = xp1_[i];
        int32_t xp2 = xp2_[i];
        int32_t yp1 = yp1_[i];
        int32_t yp2 = yp2_[i];
        int32_t yn = (PHASER_CR2 * sig - C2RC * xp1 + 4096 * xp2
                      + C2RC * yp1 - PHASER_CR2 * yp2) >> 12;
        xp2_[i] = xp1;  xp1_[i] = sig;
        yp2_[i] = yp1;  yp1_[i] = yn;
        sig = yn;
    }

    // ---- phaser mix: dry + wet (NOT a convex blend) ----
    // A convex blend (1-m)*dry + m*wet can NEVER cancel the dry: at m = 100%
    // the output is the all-pass signal itself (|H| = 1 -> flat magnitude,
    // no notch at all). The classic phaser SUMS dry + wet: where the swept
    // all-passes are 180 deg out of phase the two cancel (the moving notch)
    // and the level swings around unity as the notch passes - the audible
    // "sweep". The sum can reach +-2x the input, so it is clamped at the
    // chain ceiling (+-960 LSB = +-5 V, like every other module).
    int32_t out = dry + ((int32_t)sig * (int32_t)mix >> 12) + 2048;
    if (out < 1088)    out = 1088;
    if (out > 3008)    out = 3008;
    return (uint16_t)out;
}
