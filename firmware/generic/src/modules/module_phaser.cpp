
#include "module_phaser.h"
#include "res/colors.h"

/*  Phaser - 4 second-order (biquad) all-pass stages in series, swept by an
    internal triangle LFO. Pure fixed point (no soft-float, no int64, no
    division) in the spirit of the Delay module.

    I/O mapping (see case modePhaser in main.cpp):
      in0   = IN 0 (anRaw[0])    : input signal
      rate  = "Rate" pot (anAvg[2]) : sweep speed 0 Hz .. ~8 Hz
      depth = "Dpth" pot (anAvg[4]) : sweep width
      mix   = "Mix " pot (anAvg[3]) : dry/wet
      in1   = IN 1 (anRaw[1])    : extra depth (0 V = none, +5 V = full)

    WHY BIQUEAD + 4 STAGES (v3, MT.1.4.6):
      v1 used 8 FIRST-ORDER all-pass stages (notches at 1.7..9.5 kHz, the
      highs, barely audible). v2 (MT.1.4.3) moved to BIQUEAD all-pass
      (|H| = 1) sweeping the mids, but at pole radius r = 0.8 the moving
      notch only dug ~-6 dB and stayed high (3..4.6 kHz), so the whoosh was
      "barely there". v3 (this) fixes both levers:
        - pole radius r = 0.9 -> a sharper, DEEPER notch (~-15 dB),
        - theta swept 0.03..0.55 rad -> the notch TRAVELS the mid band
          (~380 Hz .. ~3.3 kHz) instead of sitting in the highs.
      4 stages (not 8): the bench preferred the WIDER notches of 4 stages;
      8 stages sharpen the comb so much that each null is a thin slice of
      spectrum and the overall level barely moves - less "whoosh".

    NUMERICS:
      - biquad all-pass stage, poles at r*e^{+/-j theta} (r = 0.9 fixed,
        theta swept). Coefficients (Q12, x4096):
              CR2  = r^2          (constant  = 3318)
              C2RC = 2*r*cos(th)  (swept, 6285..7369, 256-entry table)
            y = (CR2*x[n] - C2RC*x[n-1] + 4096*x[n-2]
                 + C2RC*y[n-1] - CR2*y[n-2]) >> 12
          |H| = 1 exactly (the numerator is the palindrome of the
          denominator) -> always stable; pole radius 0.9 -> the transient
          decayed in ~6 samples.
      - the sweep is a triangle from a 32-bit phase (p = ph>>16, one full
        triangle cycle = 2^32 steps of ph); step = rate*189 -> 0..~8 Hz.
        It moves theta between 0.03 and 0.55 rad (the notch band), the width
        scaled by the Depth pot. depth 0 -> theta constant -> static notch.
        The 256-entry table maps the sweep position (centered on 128) to
        C2RC = 2*r*cos(theta)*4096 for theta in 0.03..0.55 rad.
      - working centered on 0 (int32) so the DC offset never accumulates.
      - the mix is a TRUE phaser sum: out = dry + Mix*wet (NOT a convex
        blend, which cannot cancel the dry -> no notch). Clamped at the chain
        ceiling 1088..3008 (+-5 V), the same as every other module.
*/

#define PHASER_STAGES   4
#define PHASER_CR2      3318   // Q12 = r^2, r = 0.9 (fixed resonance)

// 256-entry table: C2RC = 2*r*cos(theta)*4096 for theta in 0.03..0.55 rad
// (r = 0.9). Index 0 = theta 0.03 (low notch ~380 Hz), 128 = theta ~0.29
// (~2.4 kHz), 255 = theta 0.55 (~3.3 kHz) - the notch travels the mids.
// Generated from int(round(1.8*cos(0.03 + 0.52*i/255)*4096)); do not
// hand-edit the values.
static const int16_t phaserC2rc[256] = {
  7369,7369,7369,7368,7367,7367,7366,7366,
  7365,7364,7363,7363,7362,7361,7360,7359,
  7358,7357,7356,7355,7354,7353,7352,7351,
  7350,7349,7347,7346,7345,7344,7342,7341,
  7339,7338,7336,7335,7333,7332,7330,7329,
  7327,7325,7324,7322,7320,7318,7316,7314,
  7313,7311,7309,7307,7305,7303,7301,7298,
  7296,7294,7292,7290,7287,7285,7283,7280,
  7278,7276,7273,7271,7268,7266,7263,7260,
  7258,7255,7252,7250,7247,7244,7241,7239,
  7236,7233,7230,7227,7224,7221,7218,7215,
  7212,7209,7205,7202,7199,7196,7192,7189,
  7186,7182,7179,7175,7172,7169,7165,7161,
  7158,7154,7151,7147,7143,7139,7136,7132,
  7128,7124,7120,7116,7112,7108,7104,7100,
  7096,7092,7088,7084,7080,7076,7071,7067,
  7063,7058,7054,7050,7045,7041,7036,7032,
  7027,7023,7018,7014,7009,7004,7000,6995,
  6990,6985,6980,6976,6971,6966,6961,6956,
  6951,6946,6941,6936,6931,6925,6920,6915,
  6910,6905,6899,6894,6889,6883,6878,6872,
  6867,6861,6856,6850,6845,6839,6834,6828,
  6822,6817,6811,6805,6799,6793,6788,6782,
  6776,6770,6764,6758,6752,6746,6740,6734,
  6727,6721,6715,6709,6703,6696,6690,6684,
  6677,6671,6665,6658,6652,6645,6639,6632,
  6625,6619,6612,6606,6599,6592,6585,6579,
  6572,6565,6558,6551,6544,6537,6530,6523,
  6516,6509,6502,6495,6488,6481,6474,6466,
  6459,6452,6445,6437,6430,6423,6415,6408,
  6400,6393,6385,6378,6370,6363,6355,6348,
  6340,6332,6324,6317,6309,6301,6293,6285
};

uint16_t module_phaser::process(uint16_t in0, uint16_t rate, uint16_t depth, uint16_t mix, uint16_t in1)
{
    // ---- internal sweep LFO (triangle 0..4095) ----
    // ph is a 32-bit phase (wraps at 2^32); p = ph>>16 is the 16-bit
    // triangle phase, so ONE full triangle cycle (up + down) = 2^32 steps
    // of ph. The step must therefore be ~2^32/44400 = 96734 per Hz, NOT a
    // small Q16 step (the old 'rate*6>>12' = 0..6 gave a sweep period of
    // HOURS - "le rate ne fait rien" at the bench: the notch was static and
    // only the Depth pot moved it). step = rate*189 -> 0..~8 Hz, CW = faster,
    // rate 0 = static notch.
    ph += (uint32_t)rate * 189;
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
