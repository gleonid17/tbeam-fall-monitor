// Turns once-per-second classifier output into a confirmed fall (spec 6.1):
// a FALL window followed by stillness for fall_still_s seconds. If the person moves again
// first (got up straight away, or it was a bike lean or a dropped bag), the candidate is cancelled.
#pragma once
#include <stdint.h>

namespace mon {

class FallDetector {
public:
    // Call once per second. prob: classifier output for the latest window.
    // still: true when the last second showed (almost) no movement.
    // Returns true once, when a fall is confirmed.
    bool update(float prob, bool still, float threshold, uint32_t still_needed_s)
    {
        if (!cand_) {
            if (prob >= threshold) {
                cand_ = true;
                age_ = 0;
                still_ = 0;
                moving_ = 0;
            }
            return false;
        }
        age_++;
        if (still) { still_++; moving_ = 0; }
        else { moving_++; }
        if (still_ >= still_needed_s) {
            cand_ = false;
            return true;
        }
        if (moving_ >= 2 || age_ > still_needed_s + 10) cand_ = false;   // recovered, or timed out
        return false;
    }

    bool candidate() const { return cand_; }

private:
    bool cand_ = false;
    uint32_t age_ = 0, still_ = 0, moving_ = 0;
};

}  // namespace mon
