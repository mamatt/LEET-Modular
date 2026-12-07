#ifndef __config_h
#define __config_h

#include <stdint.h>

// Non-volatile config storage: the last 512-byte page of the 128KB flash.
// Survives full power cycles (rack power off) - unlike the backup RAM.
//
// Layout v2 (7 words, current):
//   [magic][mainMode<<8|subMode][version][potMin0|potMin1][potMin2|potMax0]
//   [potMax1|potMax2][checksum]
// The pot calibration (module_cal::potCal, 6 x uint16 = 3 words) is packed
// two uint16 per word. v1 (4 words, no potcal) is rejected by the version
// check. The page has 128 words, plenty left.
#define CFG_FLASH_ADDR  0x0801FC00U   // last 1KB page (flash: 0x08000000..0x08020000, page size 0x400)
#define CFG_MAGIC       0x4C454554U   // "LEET"
#define CFG_VERSION     2U            // bump to invalidate configs from older firmware

class config {
    public:
        bool    valid = false ;      // true if a valid config was read
        uint8_t mainMode = 0xFF ;
        uint8_t subMode  = 0xFF ;
        uint16_t potMin[3] = {0, 0, 0} ;        // identity default
        uint16_t potMax[3] = {4095, 4095, 4095} ;

        // Read + validate the config page (fast, safe at any time).
        // On success fills mainMode/subMode and potMin/potMax (identity 0/4095
        // when the page is absent or predates the potcal words).
        void load(void) ;

        // Erase + program the config page. SLOW: the CPU stalls on flash
        // fetches for the whole page erase (tens of ms) - the audio must be
        // faded out before calling this, and it must only be called from the
        // main loop (never from the audio ISR).
        void save(uint8_t mainMode, uint8_t subMode,
                  const uint16_t potMin[3], const uint16_t potMax[3]) ;

    private:
        static uint32_t sum(uint32_t a, uint32_t b, uint32_t c,
                            uint32_t d, uint32_t e, uint32_t f) ;
} ;
#endif
