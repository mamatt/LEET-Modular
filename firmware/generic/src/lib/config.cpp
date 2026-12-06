#include "config.h"
extern "C"
{
    #include "gd32vf103.h"
}

// rotating sum: order dependent, catches single-word corruption
// (a power loss mid-erase leaves the page all 0xFF -> magic mismatch)
uint32_t config::sum(uint32_t magic, uint32_t mainSub, uint32_t ver) {
    uint32_t s = magic ;
    s = (s << 3) + (s >> 29) + mainSub ;
    s = (s << 3) + (s >> 29) + ver ;
    return s ;
}

void config::load(void) {
    // TODO (v2): validate the pot-cal words and fill module_cal::potCal
    // (identity 0/4095 when the page predates them), see the layout in config.h.
    valid    = false ;
    mainMode = 0xFF ;
    subMode  = 0xFF ;

    volatile uint32_t *p = (volatile uint32_t *)CFG_FLASH_ADDR ;
    uint32_t magic  = p[0] ;
    uint32_t mainSub = p[1] ;
    uint32_t ver    = p[2] ;
    uint32_t csum   = p[3] ;

    if (magic == CFG_MAGIC && ver == CFG_VERSION &&
        csum == sum(magic, mainSub, ver)) {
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
    fmc_word_program(CFG_FLASH_ADDR + 12, sum(CFG_MAGIC, mainSub, CFG_VERSION)) ;
    fmc_flag_clear(FMC_FLAG_END) ;

    fmc_lock() ;
}
