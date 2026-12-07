extern "C"
{
#include "gd32vf103.h"
}
#include "encoder.h"

// Check rotation encoder for changes.
// Does not use gpio interrupts, designed to be called @ ~44Khz inside timer int.

char encoder::get()
{
    uint16_t portB = gpio_input_port_get(GPIOB) & 0x70; // PB4 select, PB5 & PB6 encoder data
    if (portB == 0x70)
    {
        if (ccCount > 0)
            ccCount--;
        if (cwCount > 0)
            cwCount--;
        if (ccCount == 0 && cwCount == 0)
        {
            encDir = 0;
        }
    }
    else if (cwCount < 32 && portB == 0x50)
        cwCount++;
    else if (ccCount < 32 && portB == 0x30)
        ccCount++;

    // test clockwise
    if (cwCount == 32 && encDir == 0)
    {
        encDir = 'W';
        return 'W';
    }

    // test counter clockwise
    else if (ccCount == 32 && encDir == 0)
    {
        encDir = 'C';
        return 'C';
    }

    // --- button: short press (released < 5 s) = 'S', long press (>= 5 s) = 'L'
    // PB4 is the switch (pull-up, low = pressed: idle 0x70, pressed 0x60);
    // PB5/PB6 are the quadrature. Testing PB4 alone is robust: a
    // quadrature-pin bounce during the hold would otherwise read as
    // "released" and abort the long-press early.
    bool btn = (portB & 0x10) == 0;
    if (btn)
    {
        if (!btnWasHeld)
        {
            btnWasHeld = true;
            btnHold    = 0;
            btnFired   = false;
            // same debounce jitter guard as before: hold the rotation counters
            // so a pin bounce during the press is not read as a turn
            ccCount = 32;
            encDir  = 'S';
        }
        if (!btnFired && btnHold < 0xFFFFFFFF)
            btnHold++;
        if (!btnFired && btnHold >= LONG_PRESS_SAMPLES)
        {
            btnFired = true;      // a short-press 'S' will NOT follow the release
            return 'L';
        }
    }
    else if (btnWasHeld)
    {
        btnWasHeld = false;
        if (!btnFired)
            return 'S';           // short press, released before 5 s
    }
    return 0;
}
