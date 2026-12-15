#ifndef __calpage_h
#define __calpage_h

#include <stdint.h>

// Per-card I/O compensation, written during fleet measurement - by the
// usbaudio test firmware (W command) or by the production firmware itself
// (Cal mode, "self cal" sub-modes: calpage::save).
//
// Page (7 words, 0x0801F800 - second-to-last 1 KB page, distinct from the
// pot config page at 0x0801FC00):
//   [0] magic "LEET"
//   [1] version (2 = gain Q14 signed, 16384 = 1.0)
//   [2] OUT0: offset(int16, LSB) | gain(int16, Q14)
//   [3] OUT1: offset | gain
//   [4] IN1:  offset | gain
//   [5] IN0:  offset | gain
//   [6] checksum (rotating sum of words 0..5, same scheme as config)
//
// Convention (set by the measurement tool): the measured signal is
//     raw ~= gain * true + offset
// so the stored correction is  offset_lsb = -offset,  gain_q14 = 1/gain,
// applied as  d = (d + offset_lsb) * gain_q14 / 16384.
//
// A card whose page is absent/corrupt (0xFF or magic mismatch) runs
// uncorrected (identity) - valid stays false.
#define CALPAGE_FLASH_ADDR  0x0801F800U
#define CALPAGE_MAGIC       0x4C454554U   // "LEET"
#define CALPAGE_VERSION     2U
// channel order, matching the page words [2..5]
#define CAL_OUT0 0
#define CAL_OUT1 1
#define CAL_IN1  2
#define CAL_IN0  3

class calpage {
    public:
        bool    valid = false ;        // true if a valid page was read
        int16_t off[4]  = {0, 0, 0, 0} ;          // LSB to add
        int16_t gain[4] = {16384, 16384, 16384, 16384} ;   // Q14, 16384 = 1.0

        // Read + validate the page (fast, safe at any time).
        void load(void) ;

        // Write the 7-word page (erase + program, same fmc sequence as the
        // pot config page - SLOW: the CPU stalls on flash fetches for the
        // page erase, call it with the audio faded). The caller fills
        // off[4]/gain[4] (channel order CAL_OUT0..CAL_IN0) and the valid
        // flag is refreshed by a read-back after the write.
        void save(void) ;

        // Apply the correction of channel idx to a 12-bit sample
        // (0..4095, 2048 = 0 V) and clamp the result.
        inline uint16_t applyIn(uint16_t d, uint8_t idx) const {
            int32_t v = (((int32_t)d + (int32_t)off[idx]) * (int32_t)gain[idx]) >> 14 ;
            if (v < 0)    v = 0 ;
            if (v > 4095) v = 4095 ;
            return (uint16_t)v ;
        }

    private:
        static uint32_t sum(uint32_t a, uint32_t b, uint32_t c,
                            uint32_t d, uint32_t e, uint32_t f) ;
} ;
#endif
