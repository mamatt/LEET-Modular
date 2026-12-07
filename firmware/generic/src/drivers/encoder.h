#ifndef __encoder_h
#define __encoder_h
extern "C"
{
#include <gd32vf103.h>
}

// Long-press threshold: get() runs once per audio sample (44.4 kHz).
#define LONG_PRESS_SAMPLES (5u * 44400u)   // 5 s
// The hold progress bar stays hidden for the first second of the hold so a
// quick menu click (short press) never shows it; it then fills over the
// remaining 4 s and reaches 100% exactly when the long press fires.
#define HOLD_BAR_DELAY_SAMPLES (1u * 44400u)   // 1 s

class encoder
{
public:
    encoder(){};
    // Returns one event per call (44.4 kHz):
    //   'W' = clockwise step, 'C' = counter-clockwise step,
    //   'S' = button short press (reported on RELEASE, < 5 s),
    //   'L' = button long press (reported once, at >= 5 s held),
    //   0   = nothing.
    char get();

    // True while the switch is physically held (for UI feedback).
    bool held() const { return btnWasHeld ; }

    // Long-press progress, 0..100 (for the hold progress bar). Hidden for the
    // first HOLD_BAR_DELAY_SAMPLES so a quick menu click never shows it; then
    // fills over the remaining hold and hits 100 exactly when it fires.
    uint8_t holdPct() const {
        if (btnHold <= HOLD_BAR_DELAY_SAMPLES) return 0 ;
        uint32_t span = LONG_PRESS_SAMPLES - HOLD_BAR_DELAY_SAMPLES ;
        uint32_t t    = btnHold - HOLD_BAR_DELAY_SAMPLES ;
        if (t >= span) return 100 ;
        return (uint8_t)((t * 100u) / span) ;
    }

private:
    char encDir;     // encoder direction
    uint8_t cwCount; // clockwise encoder count
    uint8_t ccCount; // counter clockwise encoder count
    uint32_t btnHold = 0 ;  // samples the button has been held (44.4 kHz clock)
    bool   btnFired = false ; // long-press already reported this hold
    bool   btnWasHeld = false ;
};
#endif
