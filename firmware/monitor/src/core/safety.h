// Safety logic: stationary timer with grace period and break, off-route, overdue check, fall alert.
// Pure logic with no hardware: time is passed in, so it can be unit tested on a PC.
// Call tick() once per second.
#pragma once
#include <stdint.h>
#include "config.h"
#include "alerts.h"
#include "trips.h"

namespace mon {

enum class State : uint8_t { IDLE, MOVING, STATIONARY, BREAK, OVERDUE };

inline const char *stateName(State s)
{
    switch (s) {
    case State::IDLE: return "IDLE";
    case State::MOVING: return "MONITORING";
    case State::STATIONARY: return "STATIONARY";
    case State::BREAK: return "BREAK";
    case State::OVERDUE: return "OVERDUE";
    }
    return "?";
}

struct SafetyIn {
    bool moving = false;          // IMU activity or GPS speed
    bool gps_valid = false;
    double lat = 0, lon = 0;
    float dist_to_route_m = -1;   // < 0: no route or no fix
    float along_m = 0;            // progress along the route
    bool fall_confirmed = false;
};

class Safety {
public:
    Safety(const Config *cfg, AlertManager *alerts) : cfg_(cfg), al_(alerts) {}

    // ---- commands from the page ----
    void startTrip(uint32_t now, uint8_t mode, uint32_t estimate_s, float route_len_m, float route_gain_m)
    {
        trip_ = true;
        mode_ = mode;
        tripStart_ = lastTick_ = now;
        active_ = 0;
        estimate_ = estimate_s;
        routeLen_ = route_len_m;
        routeGain_ = route_gain_m;
        maxAlong_ = 0;
        lastMove_ = now;
        prompt_ = onBreak_ = overdue_ = out_ = offAlerted_ = false;
        limit_ = estimate_s ? (uint32_t)(estimate_s * cfg_->overdue_factor) + cfg_->overdue_margin_s : 0;
    }

    // Ends the trip. Returns true (and fills out) if it was a completed route worth storing in the history.
    bool stopTrip(Trip &out)
    {
        bool store = trip_ && estimate_ > 0 && routeLen_ > 0 && maxAlong_ >= 0.8f * routeLen_;
        if (store) {
            out.mode = mode_;
            out.dist_m = routeLen_;
            out.gain_m = routeGain_;
            out.dur_s = active_;
        }
        trip_ = prompt_ = onBreak_ = overdue_ = false;
        refreshState();
        return store;
    }

    bool startBreak(uint32_t now, uint32_t minutes)
    {
        if (!trip_) return false;
        uint32_t secs = minutes * 60;
        if (secs > cfg_->break_max_s) secs = cfg_->break_max_s;
        if (secs == 0) return false;
        onBreak_ = true;
        breakEnd_ = now + secs;
        prompt_ = false;
        refreshState();
        return true;
    }

    void endBreak(uint32_t now)
    {
        if (!onBreak_) return;
        onBreak_ = false;
        lastMove_ = now;   // the stationary timer starts again after the break
        refreshState();
    }

    void overdueAnswer(uint32_t now, bool ok, bool has_pos, double lat, double lon)
    {
        if (!overdue_) return;
        overdue_ = false;
        if (ok) {
            limit_ = active_ + (uint32_t)(0.2f * estimate_) + cfg_->overdue_margin_s;
        } else {
            al_->push(A_OVERDUE, now, has_pos, lat, lon, cfg_->alert_cooldown_s);
            limit_ = active_ + 1800;
        }
        refreshState();
    }

    // ---- once per second ----
    void tick(uint32_t now, const SafetyIn &in)
    {
        uint32_t dt = now > lastTick_ ? now - lastTick_ : 0;
        lastTick_ = now;

        if (in.fall_confirmed) al_->push(A_FALL, now, in.gps_valid, in.lat, in.lon, cfg_->alert_cooldown_s);

        if (!trip_) { state_ = State::IDLE; return; }

        if (onBreak_) {
            if (now >= breakEnd_) endBreak(now);
        } else {
            active_ += dt;   // elapsed time for the overdue check excludes breaks
        }
        if (in.moving) {
            lastMove_ = now;
            prompt_ = false;
        }
        if (in.dist_to_route_m >= 0 && in.along_m > maxAlong_) maxAlong_ = in.along_m;

        // stationary -> prompt -> grace period -> alert
        if (!onBreak_) {
            if (!prompt_ && now - lastMove_ >= cfg_->still_after_s) {
                prompt_ = true;
                promptStart_ = now;
            }
            if (prompt_ && now - promptStart_ >= cfg_->grace_s) {
                al_->push(A_STATIONARY, now, in.gps_valid, in.lat, in.lon, cfg_->alert_cooldown_s);
                prompt_ = false;
                lastMove_ = now;   // another full still_after_s of stillness before the next prompt
            }
        }

        // off route
        if (in.dist_to_route_m >= 0 && in.gps_valid) {
            if (in.dist_to_route_m > cfg_->corridor_m) {
                if (!out_) { out_ = true; outSince_ = now; }
                if (!offAlerted_ && now - outSince_ >= cfg_->offroute_s) {
                    al_->push(A_OFFROUTE, now, true, in.lat, in.lon, cfg_->alert_cooldown_s);
                    offAlerted_ = true;
                }
            } else if (in.dist_to_route_m <= cfg_->corridor_m * 0.8f) {
                out_ = false;
                offAlerted_ = false;
            }
        }

        // overdue
        if (estimate_ > 0 && !onBreak_) {
            if (!overdue_ && active_ > limit_) {
                overdue_ = true;
                overdueStart_ = now;
                al_->push(A_OVERDUE_PROMPT, now, in.gps_valid, in.lat, in.lon, 0);
            }
            if (overdue_ && now - overdueStart_ >= cfg_->overdue_answer_s) {
                al_->push(A_OVERDUE, now, in.gps_valid, in.lat, in.lon, cfg_->alert_cooldown_s);
                overdue_ = false;
                limit_ = active_ + 1800;
            }
        }

        refreshState();
    }

    // ---- state for the page and the display ----
    State state() const { return state_; }
    bool tripActive() const { return trip_; }
    uint32_t activeElapsed() const { return active_; }
    uint32_t estimate() const { return estimate_; }
    uint32_t limit() const { return limit_; }
    uint32_t graceLeft(uint32_t now) const { return prompt_ ? (cfg_->grace_s > now - promptStart_ ? cfg_->grace_s - (now - promptStart_) : 0) : 0; }
    uint32_t breakLeft(uint32_t now) const { return onBreak_ && breakEnd_ > now ? breakEnd_ - now : 0; }
    uint32_t overdueLeft(uint32_t now) const { return overdue_ ? (cfg_->overdue_answer_s > now - overdueStart_ ? cfg_->overdue_answer_s - (now - overdueStart_) : 0) : 0; }
    bool offRoute() const { return out_; }
    float progressM() const { return maxAlong_; }
    uint8_t mode() const { return mode_; }

    // Should the Wi-Fi be on? (spec 5.6; the demo keeps it on all the time)
    bool apWanted(uint32_t now) const
    {
        if (cfg_->ap_always_on) return true;
        if (!trip_ || prompt_ || onBreak_ || overdue_) return true;
        if (al_->hasUnsent()) return true;                       // the phone must be able to fetch the alert
        return al_->count() && now - al_->lastAlertTime() < 120;
    }

private:
    void refreshState()
    {
        if (!trip_) state_ = State::IDLE;
        else state_ = overdue_ ? State::OVERDUE : onBreak_ ? State::BREAK : prompt_ ? State::STATIONARY : State::MOVING;
    }

    const Config *cfg_;
    AlertManager *al_;
    bool trip_ = false, prompt_ = false, onBreak_ = false, overdue_ = false, out_ = false, offAlerted_ = false;
    uint8_t mode_ = 0;
    uint32_t tripStart_ = 0, lastTick_ = 0, active_ = 0, estimate_ = 0, limit_ = 0;
    uint32_t lastMove_ = 0, promptStart_ = 0, breakEnd_ = 0, outSince_ = 0, overdueStart_ = 0;
    float routeLen_ = 0, routeGain_ = 0, maxAlong_ = 0;
    State state_ = State::IDLE;
};

}  // namespace mon
