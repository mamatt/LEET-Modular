#include "config.h"
extern "C"
{
    #include "gd32vf103.h"
}

// rotating sum over the 3 data words: order dependent, catches single-word
// corruption (a power loss mid-erase leaves the page all 0xFF -> magic mismatch)
uint32_t config::sum(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    uint32_t s = a ;
    s = (s << 3) + (s >> 29) + b ;
    s = (s << 3) + (s >> 29) + c ;
    s = (s << 3) + (s >> 29) + d ;
    return s ;
}

void config::load(void) {
    valid    = false ;
    mainMode = 0xFF ;
    subMode  = 0xFF ;

    volatile uint32_t *p = (volatile uint32_t *)CFG_FLASH_ADDR ;
    uint32_t magic   = p[0] ;
    uint32_t mainSub = p[1] ;
    uint32_t ver     = p[2] ;
    uint32_t csum    = p[3] ;

    if (magic == CFG_MAGIC && ver == CFG_VERSION &&
        csum == sum(magic, mainSub, ver, 0)) {
        mainMode = (mainSub >> 8) & 0xFF ;
        subMode  = mainSub & 0xFF ;
        valid = true ;
    }
}

void config::save(uint8_t mainMode, uint8_t subMode) {
    uint32_t mainSub = ((uint32_t)mainMode << 8) | subMode ;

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
    fmc_word_program(CFG_FLASH_ADDR + 12, sum(CFG_MAGIC, mainSub, CFG_VERSION,
                                               0)) ;
    fmc_flag_clear(FMC_FLAG_END) ;

    fmc_lock() ;
}
