// Trip history and the duration estimate (spec 6.4):  duration = a * distance + b * elevation gain,
// fitted from past ended trips of the same mode once min_trips exist. Until then, standard rules of thumb.
#pragma once
#include <stdint.h>
#include <math.h>
#include <vector>

namespace mon {

enum Mode : uint8_t { MODE_HIKE = 0, MODE_BIKE = 1 };

struct Trip {
    uint8_t mode = 0;
    float dist_m = 0;
    float gain_m = 0;
    uint32_t dur_s = 0;   // active time, breaks excluded
};

// Rules of thumb used before enough trips exist (Naismith for walking; a slower climb for bikes)
inline float priorSeconds(uint8_t mode, float dist_m, float gain_m)
{
    if (mode == MODE_BIKE) return dist_m / 1000.0f * 4.5f * 60.0f + gain_m / 100.0f * 4.0f * 60.0f;
    return dist_m / 1000.0f * 12.0f * 60.0f + gain_m / 100.0f * 10.0f * 60.0f;
}

inline uint32_t estimateDuration(uint8_t mode, float dist_m, float gain_m, const std::vector<Trip> &trips, uint32_t min_trips)
{
    // normal equations for  dur_min = a * dist_km + b * gain_100m   (no intercept)
    double s11 = 0, s12 = 0, s22 = 0, t1 = 0, t2 = 0;
    uint32_t n = 0;
    for (const Trip &t : trips) {
        if (t.mode != mode) continue;
        double x1 = t.dist_m / 1000.0, x2 = t.gain_m / 100.0, y = t.dur_s / 60.0;
        s11 += x1 * x1; s12 += x1 * x2; s22 += x2 * x2; t1 += x1 * y; t2 += x2 * y;
        n++;
    }
    if (n >= min_trips) {
        double det = s11 * s22 - s12 * s12;
        if (fabs(det) > 1e-6) {
            double a = (t1 * s22 - t2 * s12) / det;
            double b = (s11 * t2 - s12 * t1) / det;
            if (a > 0 && b >= 0) {
                double mins = a * dist_m / 1000.0 + b * gain_m / 100.0;
                if (mins > 1) return (uint32_t)(mins * 60.0);
            }
        }
    }
    return (uint32_t)priorSeconds(mode, dist_m, gain_m);
}

}  // namespace mon
