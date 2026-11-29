// C++ twin of fall_features.py. Header only, float math, no heap.
// Input: one chronological window of raw int16 samples (WIN x 3 accel, WIN x 3 gyro) and the
// two scale factors stored in the logger file header (acc g/LSB, gyro dps/LSB).
// Output: NFEAT scaled features, ready to copy into the model's input tensor.
#pragma once
#include <math.h>
#include <stdint.h>

namespace fallfeat {

constexpr int FS = 100;
constexpr int WIN = 400;
constexpr int POST = 100;
constexpr int HEAD = 100;
constexpr float FREEFALL_G = 0.6f;
constexpr int NFEAT = 13;

// keep equal to SCALES in fall_features.py
constexpr float SCALES[NFEAT] = {8.0f, 2.0f, 2.0f, 2.0f, 500.0f, 4.0f, 1000.0f, 300.0f, 1.0f, 300.0f, 90.0f, 180.0f, 180.0f};

static inline float rad2deg(float r) { return r * (180.0f / 3.14159265358979f); }

static inline float angleDeg(const float *u, const float *v)
{
    float cx = u[1] * v[2] - u[2] * v[1];
    float cy = u[2] * v[0] - u[0] * v[2];
    float cz = u[0] * v[1] - u[1] * v[0];
    float cross = sqrtf(cx * cx + cy * cy + cz * cz);
    float dot = u[0] * v[0] + u[1] * v[1] + u[2] * v[2];
    return rad2deg(atan2f(cross, dot));
}

// a_raw / g_raw: arrays of WIN rows, each {x, y, z}
static inline void compute(const int16_t a_raw[][3], const int16_t g_raw[][3], float acc_s, float gyr_s, float out[NFEAT])
{
    static float amag[WIN];
    static float gmag[WIN];
    float m0[3] = {0, 0, 0}, m1[3] = {0, 0, 0};

    for (int i = 0; i < WIN; i++) {
        float ax = (float)a_raw[i][0] * acc_s, ay = (float)a_raw[i][1] * acc_s, az = (float)a_raw[i][2] * acc_s;
        float gx = (float)g_raw[i][0] * gyr_s, gy = (float)g_raw[i][1] * gyr_s, gz = (float)g_raw[i][2] * gyr_s;
        amag[i] = sqrtf(ax * ax + ay * ay + az * az);
        gmag[i] = sqrtf(gx * gx + gy * gy + gz * gz);
        if (i < HEAD) { m0[0] += ax; m0[1] += ay; m0[2] += az; }
        if (i >= WIN - POST) { m1[0] += ax; m1[1] += ay; m1[2] += az; }
    }
    for (int k = 0; k < 3; k++) { m0[k] /= (float)HEAD; m1[k] /= (float)POST; }

    float amax = amag[0], amin = amag[0], asum = 0, gmax = gmag[0], gsum = 0, jerk = 0;
    int ff = 0;
    for (int i = 0; i < WIN; i++) {
        float v = amag[i];
        if (v > amax) amax = v;
        if (v < amin) amin = v;
        asum += v;
        if (gmag[i] > gmax) gmax = gmag[i];
        gsum += gmag[i];
        if (v < FREEFALL_G) ff++;
        if (i > 0) {
            float d = fabsf(v - amag[i - 1]);
            if (d > jerk) jerk = d;
        }
    }
    float amean = asum / (float)WIN;
    float var = 0;
    for (int i = 0; i < WIN; i++) { float d = amag[i] - amean; var += d * d; }
    float astd = sqrtf(var / (float)WIN);

    float pmean = 0, pgsum = 0;
    for (int i = WIN - POST; i < WIN; i++) { pmean += amag[i]; pgsum += gmag[i]; }
    pmean /= (float)POST;
    float pvar = 0;
    for (int i = WIN - POST; i < WIN; i++) { float d = amag[i] - pmean; pvar += d * d; }
    float post_std = sqrtf(pvar / (float)POST);

    float f[NFEAT];
    f[0] = amax;
    f[1] = amin;
    f[2] = amean;
    f[3] = astd;
    f[4] = (float)ff * (1000.0f / (float)FS);
    f[5] = jerk;
    f[6] = gmax;
    f[7] = gsum / (float)WIN;
    f[8] = post_std;
    f[9] = pgsum / (float)POST;
    f[10] = rad2deg(atan2f(-m1[0], sqrtf(m1[1] * m1[1] + m1[2] * m1[2])));
    f[11] = rad2deg(atan2f(m1[1], m1[2]));
    f[12] = angleDeg(m0, m1);
    for (int k = 0; k < NFEAT; k++) out[k] = f[k] / SCALES[k];
}

}  // namespace fallfeat
