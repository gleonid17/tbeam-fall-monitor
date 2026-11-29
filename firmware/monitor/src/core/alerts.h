// Alert queue with a cooldown per alert type. The phone (Tasker in the demo) fetches alerts
// from /alert; each alert has an ID so the phone never sends the same one twice.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace mon {

enum AlertType : uint8_t { A_FALL = 0, A_OFFROUTE, A_STATIONARY, A_OVERDUE, A_OVERDUE_PROMPT, A_TEST, A_COUNT };

inline const char *alertName(AlertType t)
{
    switch (t) {
    case A_FALL: return "FALL";
    case A_OFFROUTE: return "OFFROUTE";
    case A_STATIONARY: return "STATIONARY";
    case A_OVERDUE: return "OVERDUE";
    case A_OVERDUE_PROMPT: return "OVERDUE_PROMPT";
    case A_TEST: return "TEST";
    default: return "?";
    }
}

struct Alert {
    uint32_t id = 0;
    AlertType type = A_FALL;
    bool has_pos = false;
    double lat = 0, lon = 0;
    uint32_t t_s = 0;
    bool sent = false;
};

class AlertManager {
public:
    static const int CAP = 16;

    // Returns the new alert's ID, or 0 if it was suppressed by the cooldown.
    uint32_t push(AlertType type, uint32_t now_s, bool has_pos, double lat, double lon, uint32_t cooldown_s)
    {
        if (type != A_OVERDUE_PROMPT && lastValid_[type] && now_s - last_[type] < cooldown_s) return 0;
        last_[type] = now_s;
        lastValid_[type] = true;
        if (n_ == CAP) {   // drop the oldest
            for (int i = 1; i < CAP; i++) q_[i - 1] = q_[i];
            n_--;
        }
        Alert &a = q_[n_++];
        a.id = nextId_++;
        a.type = type;
        a.has_pos = has_pos;
        a.lat = lat;
        a.lon = lon;
        a.t_s = now_s;
        a.sent = false;
        return a.id;
    }

    // Oldest alert not yet handed to the phone; marks it as sent.
    bool popUnsent(Alert &out)
    {
        for (int i = 0; i < n_; i++) {
            if (!q_[i].sent) {
                q_[i].sent = true;
                out = q_[i];
                return true;
            }
        }
        return false;
    }

    bool hasUnsent() const
    {
        for (int i = 0; i < n_; i++) if (!q_[i].sent) return true;
        return false;
    }

    int count() const { return n_; }
    const Alert &at(int i) const { return q_[i]; }
    bool latest(Alert &out) const { if (!n_) return false; out = q_[n_ - 1]; return true; }
    uint32_t lastAlertTime() const { return n_ ? q_[n_ - 1].t_s : 0; }

    // Text shown with the alarm sound on the phone.
    static void text(const Alert &a, char *buf, size_t n)
    {
        const char *what = "ALERT";
        switch (a.type) {
        case A_FALL: what = "FALL DETECTED"; break;
        case A_OFFROUTE: what = "OFF ROUTE"; break;
        case A_STATIONARY: what = "NOT MOVING, no break started"; break;
        case A_OVERDUE: what = "OVERDUE, no answer or help needed"; break;
        case A_OVERDUE_PROMPT: what = "OVERDUE CHECK"; break;
        case A_TEST: what = "TEST ALARM"; break;
        default: break;
        }
        if (a.has_pos)
            snprintf(buf, n, "%s at %.5f,%.5f https://maps.google.com/?q=%.5f,%.5f", what, a.lat, a.lon, a.lat, a.lon);
        else
            snprintf(buf, n, "%s (no GPS fix)", what);
    }

private:
    Alert q_[CAP];
    int n_ = 0;
    uint32_t nextId_ = 1;
    uint32_t last_[A_COUNT] = {0};
    bool lastValid_[A_COUNT] = {false};
};

}  // namespace mon
