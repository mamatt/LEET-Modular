#include "calpage.h"
extern "C"
{
    #include "gd32vf103.h"
}

// rotating sum (same scheme as the pot config page, lib/config.cpp - it must
// match byte for byte, the usbaudio firmware writes the page with it)
uint32_t calpage::sum(uint32_t a, uint32_t b, uint32_t c,
                      uint32_t d, uint32_t e, uint32_t f) {
    uint32_t s = a ;
    s = (s << 3) + (s >> 29) + b ;
    s = (s << 3) + (s >> 29) + c ;
    s = (s << 3) + (s >> 29) + d ;
    s = (s << 3) + (s >> 29) + e ;
    s = (s << 3) + (s >> 29) + f ;
    return s ;
}

void calpage::load(void) {
    valid  = false ;
    off[0] = off[1] = off[2] = off[3] = 0 ;
    gain[0] = gain[1] = gain[2] = gain[3] = 16384 ;

    volatile uint32_t *p = (volatile uint32_t *)CALPAGE_FLASH_ADDR ;
    uint32_t magic = p[0] ;
    uint32_t ver   = p[1] ;
    uint32_t o23   = p[2] ;   // OUT0
    uint32_t o45   = p[3] ;   // OUT1
    uint32_t o67   = p[4] ;   // IN1
    uint32_t o89   = p[5] ;   // IN0
    uint32_t csum  = p[6] ;

    if (magic == CALPAGE_MAGIC && ver == CALPAGE_VERSION &&
        csum == sum(magic, ver, o23, o45, o67, o89)) {
        const uint32_t w[4] = {o23, o45, o67, o89} ;
        for (uint8_t i = 0; i < 4; i++) {
            off[i]  = (int16_t)(w[i] & 0xFFFF) ;
            gain[i] = (int16_t)(w[i] >> 16) ;
        }
        valid = true ;
    }
}
