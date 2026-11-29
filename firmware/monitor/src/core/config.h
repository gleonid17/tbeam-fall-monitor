// Tunable settings. Every [TEST] value from the spec lives here. All can be changed at run time
// from the phone with  /config?still=20&grace=10&...  (see main.cpp), which lets you shorten
// the timers for a demo.
#pragma once
#include <stdint.h>

namespace mon {

struct Config {
    uint32_t still_after_s = 120;     // N: not moving this long -> stationary prompt
    uint32_t grace_s = 30;            // G: time to start a break before the stationary alert
    uint32_t break_max_s = 1800;      // longest allowed break
    uint32_t fall_still_s = 5;        // stillness required after a fall-like window
    uint32_t offroute_s = 30;         // M: seconds outside the corridor before the alert
    uint32_t overdue_answer_s = 300;  // 5-minute answer window
    uint32_t alert_cooldown_s = 60;   // same alert type is not repeated within this time
    uint32_t min_trips = 3;           // trips needed before the duration estimate is fitted
    float corridor_m = 40.0f;         // allowed distance from the route line
    float overdue_factor = 1.2f;      // overdue when active time > estimate * factor + margin
    uint32_t overdue_margin_s = 600;
    float prob_threshold = 0.6f;      // classifier threshold: 0.6, chosen by cross-validation (spec D34)
    uint32_t fall_countdown_s = 30;   // after a confirmed fall: time for the user to cancel (BOOT) before the alert is sent
    float fall_move_mps = 1.0f;       // GPS speed that counts as 'still moving' during the countdown
    uint32_t fall_move_s = 5;         // seconds of sustained movement on the route that drop the fall flag
    bool ap_always_on = true;         // demo: Wi-Fi stays on so the phone can poll /alert.
                                      // false = field rules (spec 5.6): off while moving
};

}  // namespace mon
