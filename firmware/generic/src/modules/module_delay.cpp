#include "module_delay.h"
extern "C"
{
#include "gd32vf103.h"
}

/*  potentiometer and I/O mapping
    sample = CV input (anRaw[0], 2048 = 0V)
    mix    = "Mix " pot  (anAvg[4], CW = more echo)
    length = "Leng" pot  (anAvg[3], CW = longer delay)
    cv     = CV input 1 (anRaw[1], 2048 = 0V) : modulates the delay time
             (0 V = pot value, +5 V = +~23 ms, -5 V = -~23 ms)

    Fixed-point feedback delay line:
      - 4096-sample circular buffer, centered on 2048, full 12-bit headroom.
      - The Length pot sets the delay time (~10 ms .. ~92 ms).
      - A first-order lowpass in the feedback loop darkens each echo, killing
        the harsh bright ring of the old version.
      - The feedback gain (= the wet mix) is capped below 1.0 so the echoes
        always decay. The old version drove the feedback to 1.0 at full Mix,
        which sustained a self-oscillation ("bruyant").
      - Every stage is a convex combination, so the output is bounded to
        0..4095 by construction: no clip, no overflow, no int64, no division,
        no soft-float.
*/

#define DELAY_LP_COEF   1600   // per-echo lowpass: lpCoef/4096 = (1-alpha), -3dB ~ 3.6 kHz
#define DELAY_MIX_CAP   3500   // max wet/feedback = 0.854 (< 1 -> always decays)
#define DELAY_MIN_SAMP  450    // shortest delay  ~10 ms
#define DELAY_MAX_SAMP  4095   // longest delay   ~92 ms

uint16_t module_delay::delay(uint16_t sample, uint16_t mix, uint16_t length, uint16_t cv)
{
    // Length pot -> delay time in samples.
    // Channel 3 is inverted in the ADC, so a higher knob position gives a LOWER
    // anAvg[3]; map (4095-length) so turning the knob clockwise lengthens the
    // delay, consistent with the Mix pot.
    uint32_t lp = 4095 - length ;

    // CV 1 modulates the delay time: 0 V -> pot value,
    // +5 V -> +~23 ms, -5 V -> -~23 ms (clamped so delayTime stays < 4096).
    int32_t cvOff = (int32_t)cv - 2048 ;
    if (cvOff >  1023) cvOff =  1023 ;
    if (cvOff < -1023) cvOff = -1023 ;
    lp += (uint32_t)cvOff ;
    if (lp > 4095) lp = 4095 ;

    uint32_t delayTime = DELAY_MIN_SAMP + ((lp * (DELAY_MAX_SAMP - DELAY_MIN_SAMP)) >> 12) ;

    // Read the delayed sample (delayTime behind the write head), centered signed.
    uint32_t readPos = (anPos + 4096 - delayTime) & 4095 ;
    int32_t  oldc    = (int32_t)anHistory[readPos] - 2048 ;

    // First-order lowpass on the echo path (darkens the tail).
    lpState += ((oldc - lpState) * DELAY_LP_COEF) >> 12 ;
    int32_t  oldF    = lpState + 2048 ;
    if (oldF < 0)    oldF = 0 ;
    if (oldF > 4095) oldF = 4095 ;

    // Capped wet/dry mix (convex combo -> bounded 0..4095, no clip).
    uint32_t wetG = mix ; if (wetG > DELAY_MIX_CAP) wetG = DELAY_MIX_CAP ;
    uint32_t dryG = 4095 - wetG ;
    uint32_t tmp  = (oldF * wetG + (uint32_t)sample * dryG) >> 12 ;

    anHistory[anPos] = (uint16_t)tmp ;
    anPos            = (anPos + 1) & 4095 ;
    return (uint16_t)tmp ;
}
