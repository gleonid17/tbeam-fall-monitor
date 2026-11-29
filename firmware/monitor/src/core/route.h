// Route file (spec 5.2): header + points as int32 microdegrees lat/lon and int16 metres elevation.
// Built on the laptop by tools/make_route.py, uploaded from the phone page, checked with a CRC32.
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <vector>

namespace mon {

#pragma pack(push, 1)
struct RouteHeader {
    char magic[4];       // "RTE1"
    uint16_t id;
    uint16_t npts;
    int32_t minLat, minLon, maxLat, maxLon;
    char name[24];
    uint32_t crc;        // CRC32 (zlib) of the points block
};
struct RoutePoint {
    int32_t lat, lon;
    int16_t ele;
};
#pragma pack(pop)
static_assert(sizeof(RouteHeader) == 52, "RouteHeader must be 52 bytes");
static_assert(sizeof(RoutePoint) == 10, "RoutePoint must be 10 bytes");

inline uint32_t crc32(const uint8_t *d, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= d[i];
        for (int k = 0; k < 8; k++) c = (c & 1u) ? (c >> 1) ^ 0xEDB88320u : (c >> 1);
    }
    return ~c;
}

class Route {
public:
    uint16_t id = 0;
    char name[25] = {0};
    std::vector<RoutePoint> pts;
    std::vector<float> cum;   // distance from the start to each point, metres
    float total_m = 0;
    float gain_m = 0;

    bool loaded() const { return pts.size() >= 2; }

    bool load(const uint8_t *buf, size_t len)
    {
        if (len < sizeof(RouteHeader)) return false;
        RouteHeader h;
        memcpy(&h, buf, sizeof h);
        if (memcmp(h.magic, "RTE1", 4) != 0) return false;
        size_t body = (size_t)h.npts * sizeof(RoutePoint);
        if (h.npts < 2 || len < sizeof h + body) return false;
        if (crc32(buf + sizeof h, body) != h.crc) return false;
        id = h.id;
        memcpy(name, h.name, 24);
        name[24] = 0;
        pts.resize(h.npts);
        memcpy(pts.data(), buf + sizeof h, body);
        build();
        return true;
    }

    // Distance from a position to the route line, and how far along the route the nearest point is.
    bool nearest(int32_t lat, int32_t lon, float &dist_m, float &along_m, int &seg) const
    {
        if (!loaded()) return false;
        const float kLat = 0.111195f;                                   // metres per microdegree
        const float kLon = 0.111195f * cosf((float)lat * 1e-6f * 0.017453293f);
        float best = 1e30f, bestAlong = 0;
        int bestSeg = 0;
        for (size_t i = 0; i + 1 < pts.size(); i++) {
            float ax = (float)(pts[i].lon - lon) * kLon, ay = (float)(pts[i].lat - lat) * kLat;
            float bx = (float)(pts[i + 1].lon - lon) * kLon, by = (float)(pts[i + 1].lat - lat) * kLat;
            float dx = bx - ax, dy = by - ay;
            float l2 = dx * dx + dy * dy;
            float t = 0;
            if (l2 > 1e-6f) {
                t = -(ax * dx + ay * dy) / l2;
                if (t < 0) t = 0;
                if (t > 1) t = 1;
            }
            float px = ax + t * dx, py = ay + t * dy;
            float d2 = px * px + py * py;
            if (d2 < best) {
                best = d2;
                bestSeg = (int)i;
                bestAlong = cum[i] + t * (cum[i + 1] - cum[i]);
            }
        }
        dist_m = sqrtf(best);
        along_m = bestAlong;
        seg = bestSeg;
        return true;
    }

private:
    void build()
    {
        const size_t n = pts.size();
        cum.assign(n, 0.0f);
        for (size_t i = 1; i < n; i++) {
            float kLat = 0.111195f;
            float midLat = 0.5f * (float)(pts[i].lat + pts[i - 1].lat) * 1e-6f;
            float kLon = 0.111195f * cosf(midLat * 0.017453293f);
            float dy = (float)(pts[i].lat - pts[i - 1].lat) * kLat;
            float dx = (float)(pts[i].lon - pts[i - 1].lon) * kLon;
            cum[i] = cum[i - 1] + sqrtf(dx * dx + dy * dy);
        }
        total_m = cum[n - 1];
        // Elevation gain: smooth over 5 points, then count rises only after a 5 m change
        // (the elevation data is only about +-7 m accurate, so small wiggles are noise).
        std::vector<float> e(n);
        for (size_t i = 0; i < n; i++) {
            float s = 0;
            int c = 0;
            for (int k = -2; k <= 2; k++) {
                long j = (long)i + k;
                if (j >= 0 && j < (long)n) { s += pts[j].ele; c++; }
            }
            e[i] = s / (float)c;
        }
        gain_m = 0;
        float ref = e[0];
        for (size_t i = 1; i < n; i++) {
            float d = e[i] - ref;
            if (d >= 5.0f) { gain_m += d; ref = e[i]; }
            else if (d <= -5.0f) ref = e[i];
        }
    }
};

}  // namespace mon
