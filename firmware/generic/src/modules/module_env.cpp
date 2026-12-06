
#include "module_env.h"
#include <stdio.h>
#include "drivers/display.h"
#include "res/colors.h"

// Generate envelope (ADSR / Attack Decay Sustain Release) waveform.
// All transitions are linear, but could be exponential by altering functions below.
// Operates between 0V to +5V (2048 - 3008)
// Sustain level is fixed to 50% (2.5V or 2528) since there are only three potentiometers avaliable

uint16_t module_env::int_adsr(uint16_t gate, uint16_t pot_a, uint16_t pot_d, uint16_t pot_r, uint8_t noSustain)
{
    uint16_t out = 2048; // out level (2048 = 0V)

    if (gate > 2528 && gateCount < 8)
        gateCount++;

    if (gateCount == 8 && oldGate == 0) // confirmed rising edge (new envelope)
    {
        adsrMode = 1;
        tCount = 0;
        oldGate = 1;
        xorGate ^= 1;
    }

    if (gate < 2528 && gateCount > -8)
        gateCount--;

    if (gateCount == -8 && oldGate == 1) // confirmed falling edge
        oldGate = 0;

    tCount++;

    if (adsrMode == 1) // Attack
    {
        if (tCount < pot_a)
            out = tCount * 960 / pot_a + 2048;
        else
        {
            adsrMode = 2;
            tCount = 0;
        }
    }
    if (adsrMode == 2) // Decay
    {
        if (tCount < pot_d)
            out = 3008 - tCount * 480 / pot_d; // 3008 - 480 = 2528 => 50% sustain level (2.5V)
        else
        {
            adsrMode = 3;
            tCount = 0;
            if (noSustain == 1)
                adsrMode = 4; // skip sustain (for percussion)
        }
    }
    if (adsrMode == 3) // Sustain
    {
        if (gateCount > 4 && oldGate == 1)
            out = 2528; // 50% sustain level (2.5V)
        else
        {
            adsrMode = 4;
            tCount = 0;
        }
    }
    if (adsrMode == 4) // Release
    {
        if (tCount < pot_r)
            out = 2528 - tCount * 480 / pot_r;
        else
        {
            adsrMode = 0;
            tCount = 0;
            out = 2048; // 0V
        }
    }
    return (out);
}

void module_env::reset()
{
    // Zero the cached geometry so the next draw() does a clean full redraw
    // (the "erase previous envelope" step then draws nothing visible).
    a = d = s = r = 0;
    xOffset = 1;
    sh = 0;
    needRedraw = 1;
}

void module_env::draw(display &disp, uint16_t gate, uint16_t pot_a, uint16_t pot_d, uint16_t pot_r, uint8_t noSustain)
{

    uint16_t yOffset = 160;
    uint16_t height = 64;
    uint8_t radius = 4;
    uint8_t scale = 5; // scale for potentiometer value to pixels division = 2^scale

    // Trig indicator (3V3 trig level). Kept clear of the frame (top line y=86):
    // y 88..97 stays inside, the A peak (top of the curve, y >= 96 at x <= 194)
    // never reaches this x range, so no overlap.
    if (gate > 2682)
    {
        if (xorGate == 0)
            disp.fillRectangle(220, 88, 10, 10, RGBToWord(0xff, 0xff, 0x00));
        else
            disp.fillRectangle(220, 88, 10, 10, RGBToWord(0x00, 0xff, 0x00));
    }

    // Redraw when a pot moved, or when forced (needRedraw, set by reset() right
    // after entering the mode / a screen clear). Without the force flag the
    // envelope would stay blank until the user touched a pot.
    if (needRedraw || pot_a >> scale != a || pot_d >> scale != d || pot_r >> scale != r)
    {
        needRedraw = 0;

        // Delete previous envelope (lines + circles), using the cached
        // geometry exactly as it was drawn (already centered / scaled).
        {
            uint16_t h = (uint16_t)sh;
            disp.drawLine(xOffset, yOffset, xOffset + a, yOffset - height, blackColor); // A
            disp.fillCircle(xOffset + a, yOffset - height, radius, blackColor);
            disp.drawLine(xOffset + a, yOffset - height, xOffset + a + d, yOffset - h, blackColor); // D
            disp.fillCircle(xOffset + a + d, yOffset - h, radius, blackColor);
            disp.drawLine(xOffset + a + d, yOffset - h, xOffset + a + d + s, yOffset - h, blackColor); // S
            disp.drawLine(xOffset + a + d + s, yOffset - h, xOffset + a + d + s + r, yOffset, blackColor); // R
            disp.fillCircle(xOffset + a + d + s + r, yOffset, radius, blackColor);
        }

        a = pot_a >> scale;
        d = pot_d >> scale;
        if (noSustain == 1)
            s = 0;
        else
            s = height >> 1;
        r = pot_r >> scale;

        // The envelope is centered when it fits in the 234 px available width
        // (x 1..235: clear of the frame lines at x 0 / 239 AND of the
        // radius-4 endpoint circles, which drawCircle() skips entirely if
        // they cross the screen edge); otherwise it is uniformly scaled down
        // (width and sustain height) so it always stays inside the frame
        // instead of being cut off.
        sh = height >> 1;
        uint32_t tot = (uint32_t)a + d + s + r;
        if (tot <= 234) {
            xOffset = (int16_t)(1 + (234 - tot) / 2);
        } else {
            xOffset = 1;
            a = (uint16_t)((uint32_t)a * 234 / tot);
            d = (uint16_t)((uint32_t)d * 234 / tot);
            s = (uint16_t)((uint32_t)s * 234 / tot);
            if (1u + a + d + s + r > 235)
                r = (uint16_t)(234 - a - d - s);
            sh = (uint8_t)((uint32_t)sh * 234 / tot);
        }

        uint16_t h = (uint16_t)sh;

        // draw new envelope
        disp.drawLine(xOffset, yOffset, xOffset + a, yOffset - height, aColor); // A
        disp.drawLine(xOffset + a, yOffset - height, xOffset + a + d, yOffset - h, dColor); // D
        disp.drawLine(xOffset + a + d, yOffset - h, xOffset + a + d + s, yOffset - h, sColor); // S
        disp.drawLine(xOffset + a + d + s, yOffset - h, xOffset + a + d + s + r, yOffset, rColor); // R

        disp.fillCircle(xOffset + a, yOffset - height, radius - 1, blackColor);
        disp.fillCircle(xOffset + a + d + s + r, yOffset, radius - 1, blackColor);
        {
            disp.fillCircle(xOffset + a + d, yOffset - h, radius - 1, blackColor);
            disp.drawCircle(xOffset + a + d, yOffset - h, radius, dColor);
        }
        {
            disp.drawCircle(xOffset + a, yOffset - height, radius, aColor);
            disp.drawCircle(xOffset + a + d + s + r, yOffset, radius, rColor);
        }

        // show pot values
        /* char str[11];
        sprintf(str, "A: %d", pot_a);
        disp.fillRectangle(130, 160, 70, 16, blackColor);
        disp.putStr(str, 130 - 9, 160, aColor, blackColor);
        sprintf(str, "D: %d", pot_d);
        disp.fillRectangle(130, 180, 70, 16, blackColor);
        disp.putStr(str, 130 - 9, 180, dColor, blackColor);
        sprintf(str, "S: 50%%");
        disp.fillRectangle(130, 200, 70, 16, blackColor);
        disp.putStr(str, 130 - 9, 200, sColor, blackColor);
        sprintf(str, "R: %d", pot_r);
        disp.fillRectangle(130, 220, 70, 16, blackColor);
        disp.putStr(str, 130 - 9, 220, rColor, blackColor); */
    }

    if (gate < 2682) // 3V3 trig level
        disp.fillRectangle(220, 88, 10, 10, blackColor);
}
