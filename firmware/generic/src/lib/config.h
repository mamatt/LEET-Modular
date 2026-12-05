#ifndef __config_h
#define __config_h

#include <stdint.h>

// Non-volatile config storage: the last 512-byte page of the 128KB flash.
// Survives full power cycles (rack power off) - unlike the backup RAM.
//
// Layout v1 (4 words, current): [magic][mainMode<<8|subMode][version][checksum]
//
// Layout v2 (RESERVED, not written yet): v1 + the pot calibration
// (module_cal::potCal, 6 x uint16 = 3 words):
//   [magic][mainMode<<8|subMode][version][potcal: minUR|LR|LL][potcal: maxUR|LR|LL][checksum]
// When implemented: bump CFG_VERSION to 2, extend sum() with the two potcal
// words, load() fills module_cal::potCal (identity 0/4095 when absent),
// save() takes the potcal as argument. The page has 128 words, plenty left.
#define CFG_FLASH_ADDR  0x0801FC00U   // last 512B page (flash: 0x08000000..0x08020000)
#define CFG_MAGIC       0x4C454554U   // "LEET"
#define CFG_VERSION     1U            // bump to invalidate configs from older firmware

class config {
    public:
        bool    valid = false ;      // true if a valid config was read
        uint8_t mainMode = 0xFF ;
        uint8_t subMode  = 0xFF ;

        // Read + validate the config page (fast, safe at any time).
        // TODO (v2): also load the pot calibration into module_cal::potCal.
        void load(void) ;

        // Erase + program the config page. SLOW: the CPU stalls on flash
        // fetches for the whole page erase (tens of ms) - the audio must be
        // faded out before calling this, and it must only be called from the
        // main loop (never from the audio ISR).
        // TODO (v2): also save the pot calibration (see layout above).
        void save(uint8_t mainMode, uint8_t subMode) ;

    private:
        static uint32_t sum(uint32_t magic, uint32_t mainSub, uint32_t ver) ;
} ;
#endif
