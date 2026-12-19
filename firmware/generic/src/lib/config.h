#ifndef __config_h
#define __config_h

#include <stdint.h>

// Non-volatile config storage: the last 512-byte page of the 128KB flash.
// Survives full power cycles (rack power off) - unlike the backup RAM.
//
// Layout v3 (4 words, current):
//   [magic][mainMode<<8|subMode][version][checksum]
// v1 (4 words) and v2 (7 words, + pot calibration, removed in MT.1.4.0) are
// rejected by the version check - the card boots in the default mode and the
// user re-saves with the encoder long press. The page has 128 words.
#define CFG_FLASH_ADDR  0x0801FC00U   // last 1KB page (flash: 0x08000000..0x08020000, page size 0x400)
#define CFG_MAGIC       0x4C454554U   // "LEET"
#define CFG_VERSION     3U            // bump to invalidate configs from older firmware

class config {
    public:
        bool    valid = false ;      // true if a valid config was read
        uint8_t mainMode = 0xFF ;
        uint8_t subMode  = 0xFF ;

        // Read + validate the config page (fast, safe at any time).
        // On success fills mainMode/subMode.
        void load(void) ;

        // Erase + program the config page. SLOW: the CPU stalls on flash
        // fetches for the whole page erase (tens of ms) - the audio must be
        // faded out before calling this, and it must only be called from the
        // main loop (never from the audio ISR).
        void save(uint8_t mainMode, uint8_t subMode) ;

    private:
        static uint32_t sum(uint32_t a, uint32_t b, uint32_t c, uint32_t d) ;
} ;
#endif
