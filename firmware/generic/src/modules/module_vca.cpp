#include "module_vca.h"

// VCA: sample * smoothed(CV control x Gain pot)
//
// sample : audio input (raw, 2048 = 0V)
// env    : CV control (2048 = 0V .. 3008 = +5V), 0..1x attenuator
// envAmp : "Gain" pot (0..4095), global level 0..100%
// sens   : "Sens" pot (0..4095, 2048 = center), the CV TRIGGER OFFSET:
//          the point from which the VCA opens its zero. Center = nominal
//          (0 V = closed, +5 V = full). Above center the VCA starts
//          opening later (compensates a residual positive CV - the VCA
//          leak at 0 V of CV); below center it starts earlier (compensates
//          a negative CV offset). Range: +/-255 LSB (~+/-1.3 V).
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
    // --- CV control (0..+5V => 0..960), minus the Sens trigger offset ---
    int cv = env - 2048 ;
    cv -= (sens - 2048) >> 3 ;             // Sens pot: +/-255 LSB (~+/-1.3 V)
    if (cv < 0)   cv = 0 ;
    if (cv > 960) cv = 960 ;                 // +5V max => 0..1x (attenuator)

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
    rng ^= rng << 13 ; rng ^= rng >> 17 ; rng ^= rng << 5 ;   // xorshift32
    int32_t dith = (rng & 32767) - 16384 ;

    // --- multiply (Q14) + round (+8192), clamp to 12 bits ---
    int32_t out = 2048 + (((int32_t)(sample - 2048) * gainQ14 + 8192 + dith) >> 14) ;

    if (out < 0)    out = 0 ;
    if (out > 4095) out = 4095 ;
    return (int16_t)out ;
}
