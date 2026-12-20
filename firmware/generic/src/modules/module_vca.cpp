#include "module_vca.h"

// VCA: sample * smoothed(CV control x Gain pot)
//
// sample : audio input (raw, 2048 = 0V)
// env    : CV control (2048 = 0V .. 3008 = +5V), 0..1x attenuator
// envAmp : "Gain" pot (0..4095), global level 0..100%
// sens   : "Sens" pot (0..4095, 2048 = center), the CV TRIGGER THRESHOLD:
//          the point below which the VCA is fully closed. Center = nominal
//          (0 V = closed, +5 V = full). Above center the threshold moves up
//          - it kills the residual CV that makes the VCA leak at 0 V of CV;
//          below center the VCA starts opening earlier (negative CV offset).
//          Range: +/-255 LSB (~+/-1.3 V).
//
//          The threshold is a SOFT KNEE, not a hard one: the CV is floored
//          at 0 below T, then a linear ramp over W LSB rejoins the nominal
//          curve at K = T + W. A hard threshold would cut the last T LSB of
//          the release (the quiet tail) and shave the full gain at +5 V;
//          the knee keeps both - the tail only tapers gently just above the
//          threshold, and +5 V still reaches the full gain.
//
// Anti-click: the gain is a one-pole smoothed value (tau = 256 samples ~ 5.8ms
// @ 44.4kHz), so abrupt CV steps / gate edges become short ramps instead of
// hard gain jumps.
// Anti-distortion: the gain is kept in Q14 (14 fractional bits) with rounding,
// and a +-1 LSB uniform dither is added before the final 12-bit quantization,
// which decorrelates the multiplication truncation (harmonic distortion on
// quiet passages).

int16_t module_vca::process(uint16_t sample, int env, int envAmp, int sens)
{
    // --- CV control (0..+5V => 0..960), Sens threshold with soft knee ---
    const int W = 240 ;                    // knee width (LSB, ~1.25 V)
    int cv0 = env - 2048 ;                 // raw CV (a leak adds its residual here)
    int T   = (sens - 2048) >> 3 ;         // threshold: +/-255 LSB (~+/-1.3 V)
    int cv ;
    if (cv0 <= T)            cv = 0 ;      // below the threshold: fully closed
    else if (cv0 >= T + W)   cv = cv0 ;    // above the knee: nominal curve
    else                     cv = (cv0 - T) * (T + W) / W ;  // knee ramp 0..K
    if (cv > 960) cv = 960 ;               // +5V max => 0..1x (attenuator)

    // --- target gain: CV x Gain pot (0..4095) ---
    int pot = envAmp >> 2 ;                  // 0..1023 (Q10)
    int32_t target = ((int32_t)cv * pot) >> 6 ;   // 0..~15345 (Q14, max ~0.94x)

    // --- one-pole smoothing, tau = 256 samples ~ 5.8ms @ 44.4kHz ---
    // the +/-1 bias guarantees convergence (no stall when |target-gain| < 256)
    int32_t d = target - gainQ14 ;
    gainQ14 += (d >> 8) + (d > 0) - (d < 0) ;
    if (gainQ14 < 0)       gainQ14 = 0 ;
    if (gainQ14 > 16384)   gainQ14 = 16384 ;

    // --- dither: +-1 LSB uniform (in Q14) to decorrelate the quantization ---
    // Gated off below a ~2.4 % gain floor: dither is there to decorrelate the
    // PRODUCT, but when the gain is tiny the dither (a constant +-1 LSB of
    // OUT, ~5 mV peak) is the signal - a noise floor that grows with the Gain
    // pot on quiet passages. Below the floor the (now very low) quantization
    // truncation rounds back instead, which only adds faint harmonics of the
    // signal itself (inaudible in a 5 V chain), and the floor is exactly
    // 1/32 of the full gain - the product's LSB is then worth <= 1/32 of an
    // output LSB, so no visible stepping.
    int32_t dith = 0 ;
    if (gainQ14 >= 512) {
        rng ^= rng << 13 ; rng ^= rng >> 17 ; rng ^= rng << 5 ;   // xorshift32
        dith = (rng & 32767) - 16384 ;
    }

    // --- multiply (Q14) + round (+8192), clamp to 12 bits ---
    int32_t out = 2048 + (((int32_t)(sample - 2048) * gainQ14 + 8192 + dith) >> 14) ;

    if (out < 0)    out = 0 ;
    if (out > 4095) out = 4095 ;
    return (int16_t)out ;
}
