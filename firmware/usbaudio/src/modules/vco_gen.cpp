#include "vco_gen.h"

// 256-entry Q15 sine quarter-period table (shared with the product VCO,
// see firmware/generic/src/modules/sintab.inc)
static const int16_t genSinTab[256] = {
#include "sintab.inc"
};

// Q15 sine from a Q16 phase (table + 8-bit linear interpolation)
int16_t vco_gen::sine16(uint32_t phaseQ16)
{
    uint16_t p = phaseQ16 >> 16;
    uint16_t idx  = p >> 8;
    uint16_t frac = p & 0xFF;
    int32_t a = genSinTab[idx];
    int32_t b = genSinTab[(idx + 1) & 0xFF];
    return (int16_t)(a + (((b - a) * (int32_t)frac) >> 8));
}

void vco_gen::setFreqHz(uint32_t hz)
{
    if (hz > 24000u) hz = 24000u;
    if (hz < 1u)     hz = 1u;
    // phase step = hz / 48000 * 2^32 (Q16 phase, period 2^32)
    step = (uint32_t)(((uint64_t)hz << 32) / 48000ULL);
}

uint16_t vco_gen::gen(void)
{
    switch (mode) {
    case GEN_SINE:
        phase += step;
        return (uint16_t)(2048 + (((int32_t)sine16(phase) * (int32_t)ampLSB) >> 15));

    case GEN_SQUARE:
        phase += step;
        // 50 % duty, Q15 +-32767
        return (uint16_t)(2048 + ((((phase >> 16) < 32768u) ? 32767 : -32767)
                                  * (int32_t)ampLSB >> 15));

    case GEN_SAW:
        phase += step;
        // p = 0..65535 over one period, rising ramp -32767..+32768
        return (uint16_t)(2048 + (((int32_t)(phase >> 16) - 32767)
                                  * (int32_t)ampLSB >> 15));

    case GEN_TRIANGLE:
        phase += step;
        // p = 0..65535 over one period, +-1 triangle (Q15)
        {
            uint16_t p = (uint16_t)(phase >> 16);
            int32_t v = (p < 32768u) ? (int32_t)p * 2 - 32767
                                     : 98304 - (int32_t)p * 2;
            return (uint16_t)(2048 + (v * (int32_t)ampLSB >> 15));
        }

    case GEN_DC:
        return (uint16_t)(2048 + dcLSB);

    case GEN_SILENCE:
    default:
        return 2048;
    }
}
