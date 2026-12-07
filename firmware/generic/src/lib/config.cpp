#include "config.h"
extern "C"
{
    #include "gd32vf103.h"
}

// rotating sum over the 6 data words: order dependent, catches single-word
// corruption (a power loss mid-erase leaves the page all 0xFF -> magic mismatch)
uint32_t config::sum(uint32_t a, uint32_t b, uint32_t c,
                     uint32_t d, uint32_t e, uint32_t f) {
    uint32_t s = a ;
    s = (s << 3) + (s >> 29) + b ;
    s = (s << 3) + (s >> 29) + c ;
    s = (s << 3) + (s >> 29) + d ;
    s = (s << 3) + (s >> 29) + e ;
    s = (s << 3) + (s >> 29) + f ;
    return s ;
}

// potcal packing: two uint16 per word (idx 0 = rose UR, 1 = bleu LR, 2 = jaune LL)
static uint32_t pack16(uint16_t lo, uint16_t hi) {
    return (uint32_t)lo | ((uint32_t)hi << 16) ;
}

void config::load(void) {
    valid    = false ;
    mainMode = 0xFF ;
    subMode  = 0xFF ;
    potMin[0] = potMin[1] = potMin[2] = 0 ;
    potMax[0] = potMax[1] = potMax[2] = 4095 ;

    volatile uint32_t *p = (volatile uint32_t *)CFG_FLASH_ADDR ;
    uint32_t magic   = p[0] ;
    uint32_t mainSub = p[1] ;
    uint32_t ver     = p[2] ;
    uint32_t pm01    = p[3] ;   // potMin[0] | potMin[1]<<16
    uint32_t pm2x0   = p[4] ;   // potMin[2] | potMax[0]<<16
    uint32_t px12    = p[5] ;   // potMax[1] | potMax[2]<<16
    uint32_t csum    = p[6] ;

    if (magic == CFG_MAGIC && ver == CFG_VERSION &&
        csum == sum(magic, mainSub, ver, pm01, pm2x0, px12)) {
        mainMode = (mainSub >> 8) & 0xFF ;
        subMode  = mainSub & 0xFF ;
        potMin[0] = (uint16_t)(pm01        & 0xFFFF) ;
        potMin[1] = (uint16_t)(pm01 >> 16) ;
        potMin[2] = (uint16_t)(pm2x0       & 0xFFFF) ;
        potMax[0] = (uint16_t)(pm2x0 >> 16) ;
        potMax[1] = (uint16_t)(px12        & 0xFFFF) ;
        potMax[2] = (uint16_t)(px12 >> 16) ;
        valid = true ;
    }
}

void config::save(uint8_t mainMode, uint8_t subMode,
                  const uint16_t potMin[3], const uint16_t potMax[3]) {
    uint32_t mainSub = ((uint32_t)mainMode << 8) | subMode ;
    uint32_t pm01    = pack16(potMin[0], potMin[1]) ;
    uint32_t pm2x0   = pack16(potMin[2], potMax[0]) ;
    uint32_t px12    = pack16(potMax[1], potMax[2]) ;

    fmc_unlock() ;
    fmc_flag_clear(FMC_FLAG_END) ;
    fmc_flag_clear(FMC_FLAG_WPERR) ;
    fmc_flag_clear(FMC_FLAG_PGERR) ;

    fmc_page_erase(CFG_FLASH_ADDR) ;
    fmc_flag_clear(FMC_FLAG_END) ;
    fmc_flag_clear(FMC_FLAG_WPERR) ;
    fmc_flag_clear(FMC_FLAG_PGERR) ;

    fmc_word_program(CFG_FLASH_ADDR + 0,  CFG_MAGIC) ;
    fmc_flag_clear(FMC_FLAG_END) ;
    fmc_word_program(CFG_FLASH_ADDR + 4,  mainSub) ;
    fmc_flag_clear(FMC_FLAG_END) ;
    fmc_word_program(CFG_FLASH_ADDR + 8,  CFG_VERSION) ;
    fmc_flag_clear(FMC_FLAG_END) ;
    fmc_word_program(CFG_FLASH_ADDR + 12, pm01) ;
    fmc_flag_clear(FMC_FLAG_END) ;
    fmc_word_program(CFG_FLASH_ADDR + 16, pm2x0) ;
    fmc_flag_clear(FMC_FLAG_END) ;
    fmc_word_program(CFG_FLASH_ADDR + 20, px12) ;
    fmc_flag_clear(FMC_FLAG_END) ;
    fmc_word_program(CFG_FLASH_ADDR + 24, sum(CFG_MAGIC, mainSub, CFG_VERSION,
                                              pm01, pm2x0, px12)) ;
    fmc_flag_clear(FMC_FLAG_END) ;

    fmc_lock() ;
}
