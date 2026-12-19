
#include "module_chorus.h"
#include "res/colors.h"

/*  Chorus - 4 detuned voices from ONE shared delay line, swept by an
    internal sine LFO. Juno-style thickening, pure fixed point (no
    soft-float, no int64, no division).

    I/O mapping (see case modeChorus in main.cpp):
      in0   = IN 0 (anRaw[0])     : input signal
      rate  = "Rate" pot (anAvg[2]): LFO speed, 0 .. ~6 Hz
      time  = "Time" pot (anAvg[4]): base delay, ~5 .. ~30 ms
      mix   = "Mix " pot (anAvg[3]): dry/wet (0 = bypass)
      in1   = IN 1 (anRaw[1])     : width CV (0 V = none, +5 V = +-5 ms)
      OUT   = LEFT (return) / RIGHT (outR) : stereo chorus

    NUMERICS:
      - the 4 chorus voices are just 4 different read offsets into the
        SAME 2048-sample history of the input (a delay line fed by the
        input, read 4 times). One buffer = 4 Ko, not 4 x 4 Ko.
      - the sine LFO (Q16 phase, 256-entry Q15 table + interpolation,
        shared with the LFO module) modulates each read offset by
        +-width around the base delay. The voices are a quarter cycle
        apart in LFO phase -> they drift in and out of sync (the
        classic chorus shimmer).
      - STEREO: the LEFT chorus uses the LFO samples +s, the RIGHT uses
        -s (anti-phase LFO, classic Juno stereo chorus). The width then
        swells and collapses at the LFO rate, moving the image between
        the two speakers. width = 0 -> L = R = exact mono. No extra
        RAM: both sides read the same history buffer.
      - each wet sum is averaged (>> 2) so its amplitude never exceeds
        the dry, lowpassed (1st order, darkens the chorus), then mixed
        with the dry as a convex combination -> bounded 0..4095 by
        construction: no clip, no overflow.
      - the buffer is pre-filled with DC (2048) in the constructor so
        there is no power-on dip.
*/

#define CHORUS_BUF       2048
#define CHORUS_MASK      (CHORUS_BUF - 1)
#define CHORUS_MIN_SAMP  222    // shortest base delay ~5 ms
#define CHORUS_MAX_SAMP  1332   // longest base delay  ~30 ms
#define CHORUS_WIDTH_MAX 222    // max modulation +-5 ms
#define CHORUS_LP_COEF   1600   // wet lowpass: -3dB ~ 3.6 kHz

// 256-entry sine (Q15) - shared with the LFO
static const int16_t chSinTab[256] = {
#include "sintab.inc"
};

// Q15 sine from a Q16 phase (table + 8-bit linear interpolation)
static int16_t chSine16(uint32_t phaseQ16)
{
    uint16_t p = phaseQ16 >> 16;
    uint16_t idx  = p >> 8;
    uint16_t frac = p & 0xFF;
    int32_t a = chSinTab[idx];
    int32_t b = chSinTab[(idx + 1) & 0xFF];
    return (int16_t)(a + (((b - a) * (int32_t)frac) >> 8));
}

module_chorus::module_chorus()
{
    for (int i = 0; i < CHORUS_BUF; i++) buf[i] = 2048;   // DC: no power-on dip
}

uint16_t module_chorus::process(uint16_t in0, uint16_t rate, uint16_t time, uint16_t mix, uint16_t in1)
{
    // ---- internal sine LFO (Q16 phase, 0..~6 Hz) ----
    ph += (uint32_t)rate * 141;

    // ---- base delay from the Time pot: ~5..30 ms ----
    int32_t base = CHORUS_MIN_SAMP + (((int32_t)time * (CHORUS_MAX_SAMP - CHORUS_MIN_SAMP)) >> 12);

    // ---- width from the IN 1 CV: 0 V = 0, +5 V = +-5 ms ----
    // An unconnected IN 1 jack floats and picks up mains hum + slow drift;
    // at +-5 ms / +-5 V that would swing the read offsets and warble the
    // wet comb at 50 Hz (audible noise). So the CV is dead-zoned (below
    // ~0.33 V the width is inaudible anyway) and tracked by a fractional
    // one-pole (alpha = 1/4096, tau ~92 ms): -29 dB at 50 Hz, and it still
    // follows a clean modulation CV (a manual move settles in ~0.3 s).
    int32_t cvT = (int32_t)in1 - 2048;
    if (cvT < 64) cvT = 0;
    acc += cvT - cvSm;
    if (acc >= 4096)       { cvSm += acc >> 12 ; acc &= 4095 ; }
    else if (acc <= -4096) { cvSm += acc >> 12 ; acc &= 4095 ; }
    if (cvSm < 0)    cvSm = 0 ;
    if (cvSm > 2048) cvSm = 2048 ;
    int32_t width = ((int32_t)cvSm * CHORUS_WIDTH_MAX) >> 12;

    // ---- 4 LFO samples, a quarter cycle apart; L uses +s, R uses -s ----
    // (phase wraps at 2^32, so a quarter cycle = 2^30, NOT 2^14)
    int32_t sumL = 0, sumR = 0;
    for (int i = 0; i < 4; i++)
    {
        int32_t s   = chSine16(ph + ((uint32_t)i << 30));          // Q15 +-32768
        int32_t off = (width * s) >> 15;                           // +-width
        int32_t rOffL = base + off;                                // 0..~1554
        int32_t rOffR = base - off;                                // 0..~1554
        sumL += (int32_t)buf[(wr + CHORUS_BUF - rOffL) & CHORUS_MASK] - 2048;
        sumR += (int32_t)buf[(wr + CHORUS_BUF - rOffR) & CHORUS_MASK] - 2048;
    }

    // ---- wet L/R: average of the 4 voices, then lowpass ----
    int32_t wetL = sumL >> 2;
    int32_t wetR = sumR >> 2;
    lpL += ((wetL - lpL) * CHORUS_LP_COEF) >> 12;
    lpR += ((wetR - lpR) * CHORUS_LP_COEF) >> 12;

    // ---- write the new sample into the shared history ----
    buf[wr] = in0;
    wr = (wr + 1) & CHORUS_MASK;

    // ---- convex dry/wet mix per side (bounded 0..4095 by construction) ----
    int32_t dry = (int32_t)in0 - 2048;
    int32_t outL = ((dry * ((int32_t)4096 - mix) + lpL * (int32_t)mix) >> 12) + 2048;
    int32_t outR = ((dry * ((int32_t)4096 - mix) + lpR * (int32_t)mix) >> 12) + 2048;
    if (outL < 0)    outL = 0;
    if (outL > 4095) outL = 4095;
    if (outR < 0)    outR = 0;
    if (outR > 4095) outR = 4095;
    this->outR = (uint16_t)outR;
    return (uint16_t)outL;
}
