#include "module_delay.h"
extern "C"
{
#include "gd32vf103.h"
}

/*  potentiometer and I/O mapping
    sample = CV input (anRaw[0], 2048 = 0V)
    mix    = "Mix " pot  (anAvg[3], CW = more echo)
    length = "Leng" pot  (anAvg[4], CW = longer delay)
    cv     = CV input 1 (anRaw[1], 2048 = 0V) : modulates the delay time
             (0 V = pot value, +5 V = +~23 ms, -5 V = -~23 ms)

    Fixed-point feedback delay line (v3):
      - 4096-sample circular buffer, centered on 2048, full 12-bit headroom.
      - The Length pot sets the delay time (~10 ms .. ~92 ms).
      - A first-order lowpass in the feedback loop darkens each echo.
      - The DRY signal is always at unity (out = x + wet*echo): turning the
        Mix pot adds echoes WITHOUT attenuating the input. (v1 used a convex
        dry/wet mix where the dry collapsed to 14.5 % at full Mix; v2 kept
        the dry at unity but normalized the wet with (1-fb), which made the
        discrete echo fade out as the Mix grew - "delay not visible" - while
        a feedback loop is inherently a comb filter: its level varies with
        the delay time by design, like a 303.)
      - Feedback fb = min(Mix, 0.854) stays below 1: the tail always decays
        (no self-oscillation).
      - Wet = min(Mix, 0.5): capped at half. The OUTPUT is clamped at the
        chain ceiling +-960 LSB (see the clamp below): dry at unity + the
        echo on top clips at the standard bus level instead of running to
        the DAC rails (+-10.7 V) and overdriving the next module (the old
        behavior, "saturation + crackle at full mix").
      - No int64, no division: fb*echo and wet*echo are bounded by
        3500*2048 each.
*/

#define DELAY_LP_COEF   400    // per-echo lowpass: lpCoef/4096 = (1-alpha), -3dB ~ 630 Hz
                               // (was 1600 / ~3.6 kHz: the echoes kept their highs
                               //  -> bright ringing comb = "metallic". Darkened to
                               //  ~1.2 kHz (700) at MT.1.4.3 - "much better but still
                               //  a bit metallic" - then to this tape-like ~630 Hz so
                               //  the tail's highs are really gone.)
#define DELAY_FB_CAP    3500   // max feedback = 0.854 (< 1 -> always decays)
#define DELAY_WET_CAP   2048   // max wet = 0.5 (keeps +-5 V input overflow-free)
#define DELAY_MIN_SAMP  450    // shortest delay  ~10 ms
#define DELAY_MAX_SAMP  4095   // longest delay   ~92 ms

uint16_t module_delay::delay(uint16_t sample, uint16_t mix, uint16_t length, uint16_t cv)
{
    // CV 1 modulates the delay time: 0 V -> pot value,
    // +5 V -> +~23 ms, -5 V -> -~23 ms (clamped to +-1023).
    // An unconnected IN 1 jack floats and picks up mains hum + slow drift;
    // at +-23 ms / +-5 V that would wobble the delay time by +-15 ms
    // (audible 50 Hz warble of the echo), so the CV is dead-zoned (below
    // ~0.33 V = +-1.5 ms of time) and tracked by a fractional one-pole
    // (alpha = 1/4096, tau ~92 ms): -29 dB at 50 Hz, and it still follows
    // a clean LFO / modulator on the time (up to ~10 Hz).
    int32_t cvT = (int32_t)cv - 2048 ;
    if (cvT >  1023) cvT =  1023 ;
    if (cvT < -1023) cvT = -1023 ;
    if (cvT > -64 && cvT < 64) cvT = 0 ;
    acc += cvT - cvSm ;
    if (acc >= 4096)       { cvSm += acc >> 12 ; acc &= 4095 ; }
    else if (acc <= -4096) { cvSm += acc >> 12 ; acc &= 4095 ; }

    // Length pot + CV offset -> Q12 position. The Leng pot sits on LL
    // (anAvg[4]); after the per-channel ADC inversions all three pots share
    // the same software direction (clockwise = increasing), so the raw value
    // is used directly: clockwise = LONGER. (The old (4095-length) "flip"
    // was left over from when Leng sat on an inverted channel: on LL it
    // double-inverted the pot - "at minimum the length is maximum" at the
    // bench. Removed at MT.1.4.5.)
    // Clamped in SIGNED arithmetic (v1 added cvSm as uint32, so a negative CV
    // wrapped to a huge value and the delay snapped to maximum).
    // The sum is one-pole smoothed (tau = 64 samples ~1.4 ms): the Leng
    // pot (anAvg) steps 1 LSB a few times per second (block-average
    // quantization); unsmoothed that steps the read head 1 sample and
    // buzzes the echo at the step rate - most audible with a strong
    // time LFO.
    int32_t lpt = (int32_t)length + cvSm ;
    if (lpt < 0)    lpt = 0 ;
    if (lpt > 4095) lpt = 4095 ;
    int32_t dlt = lpt - lpSm ;
    lpSm += (dlt >> 6) + (dlt > 0) - (dlt < 0) ;
    int32_t lp = lpSm ;

    uint32_t delayTime = DELAY_MIN_SAMP + (((uint32_t)lp * (DELAY_MAX_SAMP - DELAY_MIN_SAMP)) >> 12) ;

    // Read the delayed sample (delayTime behind the write head), centered signed.
    uint32_t readPos = (anPos + 4096 - delayTime) & 4095 ;
    int32_t  oldc    = (int32_t)anHistory[readPos] - 2048 ;

    // First-order lowpass on the echo path (darkens the tail).
    lpState += ((oldc - lpState) * DELAY_LP_COEF) >> 12 ;
    int32_t  oldF    = lpState ;
    if (oldF >  2048) oldF =  2048 ;
    if (oldF < -2048) oldF = -2048 ;

    int32_t w = (int32_t)sample - 2048 ;

    // Feedback gain (capped below 1 so the tail always decays).
    int32_t fb = mix ;
    if (fb > DELAY_FB_CAP) fb = DELAY_FB_CAP ;

    // Line write: x + fb*echo (classic feedback delay). The stored level
    // builds up in the loop and saturates at +-2047 at high Mix with hot
    // inputs - that IS the 303/606 sound (musical squash), and with normal
    // +-5 V levels the line stays below the clip until Mix ~75 %.
    int32_t wline = w + (fb * oldF >> 12) ;
    if (wline >  2047) wline =  2047 ;
    if (wline < -2047) wline = -2047 ;

    // Wet = min(Mix, 0.5): the echo never outweighs half the headroom, so a
    // +-5 V input can never overflow the output; hotter inputs at high Mix
    // hit the safety clip below (gentle, at the board's +-10 V limit).
    int32_t wet = mix ;
    if (wet > DELAY_WET_CAP) wet = DELAY_WET_CAP ;

    // out = x + wet*echo (DRY ALWAYS AT UNITY).
    //
    // CLAMP AT THE CHAIN CEILING (+-960 LSB = +-5 V, 1088..3008), like every
    // other module. The old +-2048 clamp ran to the DAC rails (+-10.7 V):
    // dry at unity + the echo on top pushed the output to +-6.4 V at full Mix
    // (measured), 2.7x the chain ceiling - the next module's input stage
    // (designed +-5 V, and the VCA is an attenuator, gain <= 1) then
    // overdrove and crushed: the "saturation + crackle at full mix" heard at
    // the bench. With the ceiling clamp the tail clips at the standard bus
    // level instead of overdriving the chain (Mix 0 stays bit-identical: a
    // +-5 V input already spans the whole ceiling).
    int32_t o = w + (wet * oldF >> 12) ;
    if (o >  960) o =  960 ;
    if (o < -960) o = -960 ;

    anHistory[anPos] = (uint16_t)(wline + 2048) ;
    anPos            = (anPos + 1) & 4095 ;
    return (uint16_t)(o + 2048) ;
}
