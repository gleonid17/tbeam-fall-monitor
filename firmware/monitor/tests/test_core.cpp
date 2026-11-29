// Unit tests for the hardware-free core. Build and run with tests/run_tests.sh
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <vector>
#include "../src/core/config.h"
#include "../src/core/alerts.h"
#include "../src/core/route.h"
#include "../src/core/trips.h"
#include "../src/core/classifier.h"
#include "../src/core/fall_detector.h"
#include "../src/core/safety.h"

using namespace mon;
static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// ---------- synthetic IMU windows ----------
static uint32_t rng = 12345;
static float noise(float amp) { rng = rng * 1664525u + 1013904223u; return amp * ((float)((rng >> 8) & 0xFFFF) / 32768.0f - 1.0f); }
static const float ACC_S = 16.0f / 32768.0f, GYR_S = 1024.0f / 32768.0f;
struct Win { int16_t a[fallfeat::WIN][3]; int16_t g[fallfeat::WIN][3]; };
static int16_t qa(float g) { return (int16_t)lroundf(g / ACC_S); }
static int16_t qg(float d) { return (int16_t)lroundf(d / GYR_S); }
static void setS(Win &w, int i, float ax, float ay, float az, float gx, float gy, float gz)
{
    w.a[i][0] = qa(ax); w.a[i][1] = qa(ay); w.a[i][2] = qa(az);
    w.g[i][0] = qg(gx); w.g[i][1] = qg(gy); w.g[i][2] = qg(gz);
}
// before: gravity direction before, after: gravity direction after, peak: impact in g at sample 150
static Win makeEvent(const float before[3], const float after[3], float peak, bool freefall)
{
    Win w;
    for (int i = 0; i < fallfeat::WIN; i++) {
        if (i < 150) setS(w, i, before[0] + noise(0.02f), before[1] + noise(0.02f), before[2] + noise(0.02f), noise(2), noise(2), noise(2));
        else if (i < 165) {
            float s = freefall ? 0.2f : 1.0f;
            setS(w, i, before[0] * s, before[1] * s, before[2] * s, 250 + noise(30), 100 + noise(30), noise(30));
        } else if (i == 165) setS(w, i, 0.7f * peak, 0.7f * peak, 0.1f * peak, 200, 80, 20);
        else if (i < 175) setS(w, i, after[0] * (1 + 0.5f * (175 - i) / 10.0f) + noise(0.3f), after[1] + noise(0.3f), after[2] + noise(0.3f), 60 + noise(10), noise(10), noise(10));
        else setS(w, i, after[0] + noise(0.01f), after[1] + noise(0.01f), after[2] + noise(0.01f), noise(1), noise(1), noise(1));
    }
    return w;
}
static Win makeWalk()
{
    Win w;
    for (int i = 0; i < fallfeat::WIN; i++) {
        float ph = 2.0f * 3.14159f * 2.0f * (float)i / 100.0f;
        setS(w, i, noise(0.05f), 1.0f + 0.35f * sinf(ph) + noise(0.05f), 0.15f * sinf(ph / 2) + noise(0.05f), 40 * sinf(ph) + noise(5), noise(5), 30 * cosf(ph) + noise(5));
    }
    return w;
}
static Win makeBike()
{
    Win w;
    for (int i = 0; i < fallfeat::WIN; i++) {
        float bump = (i % 97 == 0) ? 2.5f : 0.0f;
        setS(w, i, 0.2f + noise(0.3f), 0.95f + bump + noise(0.4f), 0.1f + noise(0.3f), noise(40), noise(40), noise(60));
    }
    return w;
}
static float prob(const Win &w)
{
    float f[fallfeat::NFEAT];
    fallfeat::compute(w.a, w.g, ACC_S, GYR_S, f);
    return classify(f);
}

static void test_classifier()
{
    const float stand[3] = {0, 1, 0}, lying[3] = {1.0f, 0.05f, 0.1f}, sitting[3] = {0.5f, 0.87f, 0.0f};
    CHECK(prob(makeEvent(stand, lying, 6.0f, true)) >= 0.5f);     // fall
    CHECK(prob(makeEvent(stand, lying, 4.0f, false)) >= 0.5f);    // softer fall, no free fall
    CHECK(prob(makeEvent(stand, sitting, 3.2f, false)) < 0.5f);   // drop into a chair: orientation barely changes
    CHECK(prob(makeWalk()) < 0.5f);
    CHECK(prob(makeBike()) < 0.5f);
}

static void test_fall_detector()
{
    FallDetector d;
    // fall: one positive window, then still: confirmed on the 5th still second
    bool got = false; int at = -1;
    float p[] = {0.1f, 0.9f, 0.9f, 0.9f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f};
    for (int i = 0; i < 10; i++) { if (d.update(p[i], true, 0.5f, 5)) { got = true; at = i; } }
    CHECK(got);
    CHECK(at >= 5 && at <= 7);
    // got up straight away: cancelled, no alert
    FallDetector e; bool any = false;
    any |= e.update(0.9f, true, 0.5f, 5);
    any |= e.update(0.1f, false, 0.5f, 5);
    any |= e.update(0.1f, false, 0.5f, 5);
    for (int i = 0; i < 10; i++) any |= e.update(0.1f, true, 0.5f, 5);
    CHECK(!any);
    // never positive: nothing
    FallDetector f; bool any2 = false;
    for (int i = 0; i < 30; i++) any2 |= f.update(0.1f, true, 0.5f, 5);
    CHECK(!any2);
}

static void test_alerts()
{
    AlertManager m;
    CHECK(m.push(A_FALL, 100, true, 35.0, 33.0, 60) == 1);
    CHECK(m.push(A_FALL, 130, true, 35.0, 33.0, 60) == 0);        // cooldown
    CHECK(m.push(A_OFFROUTE, 131, false, 0, 0, 60) == 2);          // other type is independent
    CHECK(m.push(A_FALL, 170, true, 35.0, 33.0, 60) == 3);         // cooldown over
    Alert a;
    CHECK(m.popUnsent(a) && a.id == 1 && a.type == A_FALL);
    CHECK(m.popUnsent(a) && a.id == 2);
    CHECK(m.popUnsent(a) && a.id == 3);
    CHECK(!m.popUnsent(a));                                        // nothing is sent twice
    char buf[160];
    Alert b; b.type = A_FALL; b.has_pos = true; b.lat = 35.1234; b.lon = 33.4321;
    AlertManager::text(b, buf, sizeof buf);
    CHECK(strstr(buf, "FALL DETECTED") && strstr(buf, "35.12340,33.43210"));
    for (int i = 0; i < 40; i++) m.push(A_OVERDUE_PROMPT, 500 + i, false, 0, 0, 0);   // overflow keeps working
    CHECK(m.count() == AlertManager::CAP);
}

static Config fast()
{
    Config c;
    c.still_after_s = 10; c.grace_s = 5; c.break_max_s = 60; c.offroute_s = 6; c.overdue_answer_s = 8;
    c.alert_cooldown_s = 20; c.corridor_m = 40; c.ap_always_on = false;
    return c;
}

static void test_stationary()
{
    // no break: prompt at 10 s, alert at 15 s
    { Config c = fast(); AlertManager al; Safety s(&c, &al);
      s.startTrip(0, MODE_HIKE, 0, 0, 0);
      SafetyIn in; in.moving = false;
      State st9 = State::IDLE, st10 = State::IDLE;
      for (uint32_t t = 1; t <= 14; t++) { s.tick(t, in); if (t == 9) st9 = s.state(); if (t == 10) st10 = s.state(); }
      CHECK(st9 == State::MOVING && st10 == State::STATIONARY);
      CHECK(al.count() == 0);
      CHECK(s.graceLeft(14) == 1);
      s.tick(15, in);
      Alert a; CHECK(al.popUnsent(a) && a.type == A_STATIONARY);
      CHECK(s.state() == State::MOVING);   // restarts the stillness timer
    }
    // break started during the grace period: no alert, and the timer waits for the break
    { Config c = fast(); AlertManager al; Safety s(&c, &al);
      s.startTrip(0, MODE_HIKE, 0, 0, 0);
      SafetyIn in;
      for (uint32_t t = 1; t <= 12; t++) s.tick(t, in);
      CHECK(s.state() == State::STATIONARY);
      CHECK(s.startBreak(12, 1));                      // 1 minute
      for (uint32_t t = 13; t <= 60; t++) s.tick(t, in);
      CHECK(al.count() == 0 && s.state() == State::BREAK);
      CHECK(s.breakLeft(60) == 12);
      for (uint32_t t = 61; t <= 72; t++) s.tick(t, in);   // break over at 72
      CHECK(s.state() == State::MOVING && al.count() == 0);
      for (uint32_t t = 73; t <= 90; t++) s.tick(t, in);   // timer restarted at break end: prompt at 82, alert at 87
      Alert a; CHECK(al.popUnsent(a) && a.type == A_STATIONARY);
    }
    // break longer than the maximum is cut
    { Config c = fast(); AlertManager al; Safety s(&c, &al);
      s.startTrip(0, MODE_HIKE, 0, 0, 0);
      s.startBreak(0, 30);
      CHECK(s.breakLeft(0) == 60);
    }
    // moving cancels the prompt
    { Config c = fast(); AlertManager al; Safety s(&c, &al);
      s.startTrip(0, MODE_HIKE, 0, 0, 0);
      SafetyIn in;
      for (uint32_t t = 1; t <= 12; t++) s.tick(t, in);
      CHECK(s.state() == State::STATIONARY);
      in.moving = true; s.tick(13, in);
      CHECK(s.state() == State::MOVING);
      in.moving = false;
      for (uint32_t t = 14; t <= 20; t++) s.tick(t, in);
      CHECK(al.count() == 0);
    }
    // no trip: nothing but fall alerts
    { Config c = fast(); AlertManager al; Safety s(&c, &al);
      SafetyIn in; for (uint32_t t = 1; t <= 100; t++) s.tick(t, in);
      CHECK(al.count() == 0 && s.state() == State::IDLE);
      in.fall_confirmed = true; s.tick(101, in);
      Alert a; CHECK(al.popUnsent(a) && a.type == A_FALL);
    }
}

static void test_offroute()
{
    Config c = fast(); c.still_after_s = 10000; AlertManager al; Safety s(&c, &al);
    s.startTrip(0, MODE_HIKE, 0, 0, 0);
    SafetyIn in; in.moving = true; in.gps_valid = true; in.lat = 35; in.lon = 33;
    in.dist_to_route_m = 10;
    for (uint32_t t = 1; t <= 5; t++) s.tick(t, in);
    in.dist_to_route_m = 80;                         // outside the 40 m corridor
    for (uint32_t t = 6; t <= 11; t++) s.tick(t, in);
    CHECK(al.count() == 0);                          // 6 s needed, only 5 so far
    s.tick(12, in);
    Alert a; CHECK(al.popUnsent(a) && a.type == A_OFFROUTE && a.has_pos);
    in.dist_to_route_m = 35;                         // inside the corridor but not inside the hysteresis band
    s.tick(13, in); CHECK(s.offRoute());
    in.dist_to_route_m = 20; s.tick(14, in); CHECK(!s.offRoute());
    // a short excursion (3 s) does not alert
    AlertManager al2; Safety s2(&c, &al2); s2.startTrip(0, MODE_HIKE, 0, 0, 0);
    in.dist_to_route_m = 80; for (uint32_t t = 1; t <= 3; t++) s2.tick(t, in);
    in.dist_to_route_m = 10; for (uint32_t t = 4; t <= 20; t++) s2.tick(t, in);
    CHECK(al2.count() == 0);
}

static void test_overdue()
{
    Config c = fast(); c.still_after_s = 100000; c.overdue_factor = 1.0f; c.overdue_margin_s = 0;
    SafetyIn in; in.moving = true;
    // no answer: prompt, then alert after the answer window
    { AlertManager al; Safety s(&c, &al); s.startTrip(0, MODE_BIKE, 100, 1000, 50);
      for (uint32_t t = 1; t <= 100; t++) s.tick(t, in);
      CHECK(al.count() == 0);
      s.tick(101, in);
      CHECK(s.state() == State::OVERDUE);
      Alert a; CHECK(al.popUnsent(a) && a.type == A_OVERDUE_PROMPT);
      for (uint32_t t = 102; t <= 108; t++) s.tick(t, in);
      CHECK(al.count() == 1 && s.state() == State::OVERDUE);
      s.tick(109, in);
      CHECK(al.popUnsent(a) && a.type == A_OVERDUE);
      CHECK(s.state() == State::MOVING);
    }
    // "I'm OK": check resets, later limit is further out
    { AlertManager al; Safety s(&c, &al); s.startTrip(0, MODE_BIKE, 100, 1000, 50);
      for (uint32_t t = 1; t <= 101; t++) s.tick(t, in);
      s.overdueAnswer(101, true, false, 0, 0);
      CHECK(s.state() != State::OVERDUE);
      for (uint32_t t = 102; t <= 118; t++) s.tick(t, in);
      CHECK(s.state() == State::MOVING);                     // limit moved to 101 + 20 s
      for (uint32_t t = 119; t <= 125; t++) s.tick(t, in);
      CHECK(s.state() == State::OVERDUE);
    }
    // "Need help": alert immediately
    { AlertManager al; Safety s(&c, &al); s.startTrip(0, MODE_BIKE, 100, 1000, 50);
      for (uint32_t t = 1; t <= 101; t++) s.tick(t, in);
      Alert a; al.popUnsent(a);
      s.overdueAnswer(102, false, true, 35, 33);
      CHECK(al.popUnsent(a) && a.type == A_OVERDUE);
    }
    // breaks do not count as elapsed time
    { AlertManager al; Safety s(&c, &al); s.startTrip(0, MODE_BIKE, 100, 1000, 50);
      for (uint32_t t = 1; t <= 50; t++) s.tick(t, in);
      s.startBreak(50, 1);
      for (uint32_t t = 51; t <= 110; t++) s.tick(t, in);   // break to 110
      CHECK(s.activeElapsed() == 50);
      for (uint32_t t = 111; t <= 150; t++) s.tick(t, in);
      CHECK(s.state() == State::MOVING);
    }
}

static void test_trip_store_and_ap()
{
    Config c = fast(); c.still_after_s = 100000;
    AlertManager al; Safety s(&c, &al);
    s.startTrip(0, MODE_HIKE, 600, 1000, 40);
    SafetyIn in; in.moving = true; in.gps_valid = true; in.dist_to_route_m = 5; in.along_m = 300;
    for (uint32_t t = 1; t <= 10; t++) s.tick(t, in);
    Trip tr; CHECK(!s.stopTrip(tr));                 // only 30% of the route: not stored
    s.startTrip(20, MODE_HIKE, 600, 1000, 40);
    in.along_m = 950;
    for (uint32_t t = 21; t <= 40; t++) s.tick(t, in);
    CHECK(s.stopTrip(tr) && tr.dist_m == 1000 && tr.dur_s == 20 && tr.mode == MODE_HIKE);
    // access point policy
    Config f = fast(); AlertManager a2; Safety s2(&f, &a2);
    CHECK(s2.apWanted(0));                           // idle: on
    s2.startTrip(0, MODE_HIKE, 0, 0, 0);
    SafetyIn mv; mv.moving = true;
    for (uint32_t t = 1; t <= 5; t++) s2.tick(t, mv);
    CHECK(!s2.apWanted(5));                          // moving: off
    mv.fall_confirmed = true; s2.tick(6, mv);
    CHECK(s2.apWanted(6));                           // unsent alert: on so the phone can fetch it
    Alert x; a2.popUnsent(x);
    CHECK(s2.apWanted(7));                           // still on for 2 minutes after the alert
    CHECK(!s2.apWanted(200));
    Config d; AlertManager a3; Safety s3(&d, &a3);
    CHECK(s3.apWanted(0));                           // demo default: always on
}

static std::vector<uint8_t> readFile(const char *p)
{
    std::vector<uint8_t> v;
    FILE *f = fopen(p, "rb");
    if (!f) return v;
    uint8_t b[4096]; size_t n;
    while ((n = fread(b, 1, sizeof b, f)) > 0) v.insert(v.end(), b, b + n);
    fclose(f);
    return v;
}

static void test_route(const char *path)
{
    std::vector<uint8_t> d = readFile(path);
    CHECK(!d.empty());
    Route r;
    CHECK(r.load(d.data(), d.size()));
    CHECK(r.id == 7 && strcmp(r.name, "Test route") == 0);
    // north-going line, 35.000 -> 35.009 at lon 33.000: about 1000.8 m; elevation 0 -> 50 m
    CHECK(fabsf(r.total_m - 1000.8f) < 10.0f);
    CHECK(fabsf(r.gain_m - 50.0f) < 10.0f);
    float dist, along; int seg;
    // 30 m east of the middle of the line
    int32_t lat = 35004500, lon = 33000000 + (int32_t)(30.0f / (0.111195f * cosf(35.0045f * 0.017453293f)));
    CHECK(r.nearest(lat, lon, dist, along, seg));
    CHECK(fabsf(dist - 30.0f) < 3.0f);
    CHECK(fabsf(along - 500.0f) < 15.0f);
    // 200 m beyond the end: nearest is the end point
    CHECK(r.nearest(35009000 + 1800, 33000000, dist, along, seg));
    CHECK(fabsf(dist - 200.0f) < 5.0f && fabsf(along - r.total_m) < 5.0f);
    // damaged file is refused
    std::vector<uint8_t> bad = d; bad[bad.size() - 3] ^= 0x55;
    Route r2; CHECK(!r2.load(bad.data(), bad.size()));
    std::vector<uint8_t> cut(d.begin(), d.begin() + 30);
    CHECK(!r2.load(cut.data(), cut.size()));
}

static void test_trips()
{
    std::vector<Trip> none;
    uint32_t p = estimateDuration(MODE_HIKE, 5000, 300, none, 3);
    CHECK(p == (uint32_t)(5 * 12 * 60 + 3 * 10 * 60));        // 90 min by rule of thumb
    // trips following dur_min = 10 * km + 8 * gain100
    std::vector<Trip> h;
    float ds[] = {3000, 6000, 4000, 8000}, gs[] = {100, 400, 50, 200};
    for (int i = 0; i < 4; i++) { Trip t; t.mode = MODE_HIKE; t.dist_m = ds[i]; t.gain_m = gs[i]; t.dur_s = (uint32_t)((10 * ds[i] / 1000 + 8 * gs[i] / 100) * 60); h.push_back(t); }
    uint32_t e = estimateDuration(MODE_HIKE, 5000, 250, h, 3);
    CHECK(abs((int)e - (int)((10 * 5 + 8 * 2.5) * 60)) < 30);
    CHECK(estimateDuration(MODE_BIKE, 5000, 250, h, 3) == (uint32_t)priorSeconds(MODE_BIKE, 5000, 250));  // no bike trips yet
}

int main(int argc, char **argv)
{
    test_classifier();
    test_fall_detector();
    test_alerts();
    test_stationary();
    test_offroute();
    test_overdue();
    test_trip_store_and_ap();
    test_trips();
    if (argc > 1) test_route(argv[1]);
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
