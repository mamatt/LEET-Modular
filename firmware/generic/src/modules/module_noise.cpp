
#include "module_noise.h"

/*  I/O mapping
    in0    = CV input 0 (anRaw[0], 2048 = 0V) : gates / amplitude-modulates
             the noise (0 V = -5 V silence ... +5 V = max)
    level  = "Levl" pot (anAvg[4], jaune LL) : noise level
    cvDark = CV input 1 (anRaw[1], 2048 = 0V) : darkens the noise with a
             one-pole lowpass (0 V = white, +5 V ~ 110 Hz)

    Fixed-point white noise:
      - 32-bit LFSR, 2-level output (2048 +- volume), full 12-bit headroom.
      - The amplitude is capped at 2047 so the output stays inside the DAC
        range: no flat-topped (clipped) noise.
      - The darkening lowpass is a single multiply+shift per sample, no
        division, no soft-float.
*/

// constructor
module_noise::module_noise(void) {
    this->Rnd = 4294967294;
    this->lpState = 2048;   // DC: no power-on transient
}

// simple pseudo random noise generator (2-level, +-volume around 0V)
uint16_t module_noise::prng(uint16_t volume) {
  LowBit = this->Rnd & 1;
  this->Rnd >>= 1;
  this->Rnd ^= LowBit ? 0x80000057ul : 0ul;
  if (LowBit)
    return (2048+volume); // 2048 = 0V
  else
    return (2048-volume);
}

// main sample processing
int16_t module_noise::process(uint16_t in0, uint16_t level, uint16_t cvDark)
{
  // IN 0 (raw) x Levl pot -> noise amplitude.
  // Capped at 2047 so 2048+volume never exceeds the DAC range (no clip).
  uint32_t vol = ((uint32_t)in0 * level) >> 13 ;
  if (vol > 2047) vol = 2047 ;

  int16_t out = (int16_t)prng((uint16_t)vol) ;

  // IN 1 darkens the noise: 0 V (or below) = white, +5 V ~ 110 Hz.
  // coef = 4096 - 2*t, clamped to 64 (alpha = coef/4096, -3dB ~ 110 Hz).
  uint32_t t = (cvDark > 2048) ? (uint32_t)cvDark - 2048u : 0u ;
  if (t > 2047) t = 2047 ;
  uint32_t coef = 4096 - t * 2 ;
  if (coef < 64) coef = 64 ;
  lpState += ((int32_t)out - lpState) * (int32_t)coef >> 12 ;

  return (int16_t)lpState ;
}
