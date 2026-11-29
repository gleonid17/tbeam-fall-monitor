// EPL428 outdoor safety monitor, LilyGO T-Beam S3 Supreme.
//
//  core 1 (loop):   reads the IMU at 100 Hz into a ring buffer, nothing else
//  core 0 (task):   once a second: window features -> classifier -> fall confirmation, GPS, route tracking,
//                   safety logic, display; in between: web server
//
// The decision logic is in src/core (tested on a PC, see tests/run_tests.sh). This file is the hardware glue.
#include <Arduino.h>
#include <stdarg.h>
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <TinyGPSPlus.h>
#include <vector>
#include "LoRaBoards.h"
#include "SensorQMI8658.hpp"
#include "core/config.h"
#include "core/alerts.h"
#include "core/route.h"
#include "core/trips.h"
#include "core/classifier.h"
#ifdef USE_TFLM
#include "nn.h"
#endif
#include "core/fall_detector.h"
#include "core/safety.h"
#include "web_page.h"

using namespace mon;

static const char *AP_SSID = "FallMonitor";
static const char *AP_PASS = "fall12345";      // WPA2, at least 8 characters

// ---------------- state ----------------
static SensorQMI8658 qmi;
static float accScale = 16.0f / 32768.0f, gyrScale = 1024.0f / 32768.0f;
static bool imuOk = false;

static const int RING = 512;                    // power of two, must be > fallfeat::WIN
static int16_t RA[RING][3], RG[RING][3];
static volatile uint32_t wr = 0;

static Config cfg;
static AlertManager alerts;
static Safety safety(&cfg, &alerts);
static Route route;
static std::vector<Trip> trips;
static FallDetector fallDet;
static TinyGPSPlus gps;
static WebServer server(80);
static Preferences prefs;

static bool apOn = false;
static uint32_t apTravelUntil = 0;       // travelling to the trailhead: Wi-Fi is kept off until this time (s since boot), or until BOOT is pressed
static bool firstConnection = false;     // flag stored in flash: has a phone ever connected?
static bool resetDone = false;
static float lastProb = 0;
static uint32_t fallShownUntil = 0;
// fall confirmation (spec 6.1, D38, D39): countdown after a confirmed fall, cancelled by BOOT or by moving on along the route
static bool fallCountdown = false;
static uint32_t fallCountStart = 0, fallMoveS = 0;
static volatile bool bootCancel = false;
static const char *fallLast = "none";   // what happened to the last fall flag, shown in /status
static int activeRouteId = 0;
static float lastDist = -1, lastAlong = 0;
static float lastHeading = -1;           // GPS course in degrees (0 = north), kept from the last time the user was moving; < 0 = unknown
static std::vector<uint8_t> upBuf;
static String upResult = "{\"ok\":false,\"err\":\"no file\"}";

static uint32_t nowS() { return millis() / 1000; }

// ---------------- logging to flash (and serial) ----------------
// /log.csv: one row per second (features, probability, timing, GPS). /events.csv: what happened and marks from the page.
// Both are downloaded from the page. Logging stops at LOG_MAX bytes so the route and trip files always have room.
static File logF, evF;
static size_t logBytes = 0;
static const size_t LOG_MAX = 3000000;
static volatile uint32_t lastSampleUs = 0;      // micros() when the newest IMU sample was stored
static uint32_t invokeUs = 0, ageUs = 0;        // classifier call time; newest sample -> probability ready

static void gpsClock(char *b, size_t n)
{
    if (gps.time.isValid()) snprintf(b, n, "%02d:%02d:%02d", gps.time.hour(), gps.time.minute(), gps.time.second());
    else snprintf(b, n, "--:--:--");
}

static void logOpen()
{
    logF = LittleFS.open("/log.csv", "a");
    if (logF) {
        logBytes = logF.size();
        if (logBytes == 0) {
            String h = "t_s,gps_utc,state,p,invoke_us,age_us";
            // the 13 network inputs in training order; every value is the raw feature divided by its fixed scale (ml/fall_features.py SCALES)
            static const char *const FN[fallfeat::NFEAT] = {"amag_max", "amag_min", "amag_mean", "amag_std", "freefall_ms", "jerk_max", "gmag_max",
                                                           "gmag_mean", "post_amag_std", "post_gmag_mean", "pitch_last", "roll_last", "tilt_change"};
            for (int i = 0; i < fallfeat::NFEAT; i++) { h += ","; h += FN[i]; h += "_scaled"; }
            h += ",fix,sats,lat,lon,speed_mps,dist_m,along_m,fall_countdown";
            logF.println(h);
            logBytes = logF.size();
        }
    }
    evF = LittleFS.open("/events.csv", "a");
    if (evF && evF.size() == 0) evF.println("t_s,gps_utc,event");
}

static void logEvent(const char *fmt, ...)
{
    char msg[120], clk[12];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    gpsClock(clk, sizeof clk);
    Serial.printf("event: %s\n", msg);
    if (evF) {
        evF.printf("%lu,%s,%s\n", (unsigned long)nowS(), clk, msg);
        evF.flush();
    }
}

// ---------------- persistence ----------------
static void loadTrips()
{
    trips.clear();
    File f = LittleFS.open("/trips.csv", "r");
    if (!f) return;
    while (f.available()) {
        String l = f.readStringUntil('\n');
        int a = l.indexOf(','), b = l.indexOf(',', a + 1), c = l.indexOf(',', b + 1);
        if (a < 0 || b < 0 || c < 0) continue;
        Trip t;
        t.mode = (uint8_t)l.substring(0, a).toInt();
        t.dist_m = l.substring(a + 1, b).toFloat();
        t.gain_m = l.substring(b + 1, c).toFloat();
        t.dur_s = (uint32_t)l.substring(c + 1).toInt();
        trips.push_back(t);
    }
    f.close();
}

static void appendTrip(const Trip &t)
{
    trips.push_back(t);
    File f = LittleFS.open("/trips.csv", "a");
    if (f) {
        f.printf("%u,%.1f,%.1f,%lu\n", t.mode, t.dist_m, t.gain_m, (unsigned long)t.dur_s);
        f.close();
    }
}

// A trip ends when the board is switched off. Checkpoints are saved every minute; the next boot closes an
// unfinished trip at its last checkpoint (spec 5.8).
static void saveCheckpoint()
{
    File f = LittleFS.open("/trip_active.txt", "w");
    if (!f) return;
    f.printf("%u,%.1f,%.1f,%lu,%.1f,%lu\n", safety.mode(), route.loaded() ? route.total_m : 0.0f, route.loaded() ? route.gain_m : 0.0f,
             (unsigned long)safety.activeElapsed(), safety.progressM(), (unsigned long)safety.estimate());
    f.close();
}

static void closeUnfinishedTrip()
{
    File f = LittleFS.open("/trip_active.txt", "r");
    if (!f) return;
    String l = f.readStringUntil('\n');
    f.close();
    LittleFS.remove("/trip_active.txt");
    float v[6];
    int p = 0;
    for (int i = 0; i < 6; i++) {
        int q = l.indexOf(',', p);
        String part = q < 0 ? l.substring(p) : l.substring(p, q);
        v[i] = part.toFloat();
        p = q + 1;
        if (q < 0 && i < 5) return;
    }
    // stored only if most of the route was covered
    if (v[5] > 0 && v[1] > 0 && v[4] >= 0.8f * v[1]) {
        Trip t;
        t.mode = (uint8_t)v[0];
        t.dist_m = v[1];
        t.gain_m = v[2];
        t.dur_s = (uint32_t)v[3];
        appendTrip(t);
    }
}

// ---------------- routes ----------------
static bool loadRouteFile(int id)
{
    char path[24];
    snprintf(path, sizeof path, "/r/%d.rte", id);
    File f = LittleFS.open(path, "r");
    if (!f) return false;
    std::vector<uint8_t> buf(f.size());
    f.read(buf.data(), buf.size());
    f.close();
    return route.load(buf.data(), buf.size());
}

static void startTrip(int id, uint8_t mode)
{
    uint32_t est = 0;
    route = Route();
    activeRouteId = 0;
    if (id > 0 && loadRouteFile(id)) {
        activeRouteId = id;
        est = estimateDuration(mode, route.total_m, route.gain_m, trips, cfg.min_trips);
    }
    safety.startTrip(nowS(), mode, est, route.loaded() ? route.total_m : 0, route.loaded() ? route.gain_m : 0);
    logEvent("trip start route %d mode %u estimate %lu s", activeRouteId, (unsigned)mode, (unsigned long)est);
    apTravelUntil = 0;
    saveCheckpoint();
}

static void stopTrip()
{
    Trip t;
    bool stored = safety.stopTrip(t);
    if (stored) appendTrip(t);
    logEvent("trip stop, stored as a completed trip: %s", stored ? "yes" : "no");
    LittleFS.remove("/trip_active.txt");
    activeRouteId = 0;
}

// ---------------- access point ----------------
static void startAP()
{
    if (apOn) return;
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASS, 1, 0, 4);
    delay(100);
    server.begin();
    apOn = true;
}

static void stopAP()
{
    if (!apOn) return;
    server.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    apOn = false;
}

// ---------------- web handlers ----------------
static void sendLogFile(const char *path, File &w)
{
    if (w) w.flush();
    File r = LittleFS.open(path, "r");
    if (!r) { server.send(404, "text/plain", "no log"); return; }
    server.sendHeader("Content-Disposition", String("attachment; filename=") + (path + 1));
    server.sendHeader("Cache-Control", "no-store");
    server.streamFile(r, "text/csv");
    r.close();
}

static void sendJson(const String &s)
{
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", s);
}

static String esc(const char *s)
{
    String o;
    for (; *s; s++) { if (*s == '"' || *s == '\\') o += '\\'; if ((uint8_t)*s >= 32) o += *s; }
    return o;
}

static String routesJson()
{
    String s = "[";
    File dir = LittleFS.open("/r");
    if (dir) {
        File f = dir.openNextFile();
        bool first = true;
        while (f) {
            RouteHeader h;
            if (f.size() >= sizeof h && f.read((uint8_t *)&h, sizeof h) == sizeof h && memcmp(h.magic, "RTE1", 4) == 0) {
                char nm[25];
                memcpy(nm, h.name, 24);
                nm[24] = 0;
                if (!first) s += ",";
                first = false;
                s += "{\"id\":" + String(h.id) + ",\"name\":\"" + esc(nm) + "\"}";
            }
            f = dir.openNextFile();
        }
    }
    return s + "]";
}

static void handleStatus()
{
    uint32_t now = nowS();
    bool fix = gps.location.isValid() && gps.location.age() < 3000;
    String s;
    s.reserve(900);
    s += "{\"state\":\""; s += stateName(safety.state()); s += "\"";
    s += ",\"trip\":"; s += safety.tripActive() ? "true" : "false";
    s += ",\"fix\":"; s += fix ? "true" : "false";
    s += ",\"lat\":" + String(fix ? gps.location.lat() : 0.0, 6) + ",\"lon\":" + String(fix ? gps.location.lng() : 0.0, 6);
    s += ",\"spd\":" + String(gps.speed.isValid() ? gps.speed.mps() : 0.0, 1);
    s += ",\"p\":" + String(lastProb, 2);
    s += ",\"fallcand\":"; s += fallDet.candidate() ? "true" : "false";
    s += ",\"fallcd\":" + String(fallCountdown ? (int)(cfg.fall_countdown_s - (now - fallCountStart)) : 0);
    s += ",\"falllast\":\""; s += fallLast; s += "\"";
    s += ",\"elapsed\":" + String(safety.activeElapsed()) + ",\"est\":" + String(safety.estimate());
    s += ",\"route\":\"" + esc(route.name) + "\",\"rid\":" + String(activeRouteId);
    s += ",\"total\":" + String(route.loaded() ? route.total_m : 0.0f, 0) + ",\"along\":" + String(lastAlong, 0) + ",\"dist\":" + String(lastDist, 0);
    s += ",\"off\":"; s += safety.offRoute() ? "true" : "false";
    s += ",\"grace\":" + String(safety.graceLeft(now)) + ",\"break\":" + String(safety.breakLeft(now)) + ",\"od\":" + String(safety.overdueLeft(now));
    s += ",\"ap\":\""; s += cfg.ap_always_on ? "always on" : "by rules"; s += "\"";
    s += ",\"travel\":" + String(apTravelUntil > now ? apTravelUntil - now : 0);
    s += ",\"hdg\":" + String(lastHeading, 0);
    s += ",\"build\":\"" __DATE__ " " __TIME__ "\"";
    s += ",\"inv\":" + String(invokeUs) + ",\"logkb\":" + String((unsigned long)(logBytes / 1024));
    s += ",\"cfg\":{\"still\":" + String(cfg.still_after_s) + ",\"grace\":" + String(cfg.grace_s) + ",\"corridor\":" + String(cfg.corridor_m, 0) + "}";
    Alert a;
    if (alerts.latest(a) && a.type != A_OVERDUE_PROMPT) {
        char t[160];
        AlertManager::text(a, t, sizeof t);
        s += ",\"alert\":{\"id\":" + String(a.id) + ",\"text\":\"" + esc(t) + "\"}";
    }
    s += ",\"routes\":" + routesJson() + "}";
    sendJson(s);
}

static void handleAlert()
{
    Alert a;
    bool got = alerts.popUnsent(a);
    char t[200];
    if (got) AlertManager::text(a, t, sizeof t);
    if (server.arg("fmt") == "txt") {
        // For Tasker: empty body = nothing to do; "ALARM|text" = play the alarm sound and show the text
        if (!got) server.send(200, "text/plain", "");
        else server.send(200, "text/plain", String("ALARM|") + t);
        return;
    }
    if (!got) { sendJson("{}"); return; }
    sendJson("{\"id\":" + String(a.id) + ",\"type\":\"" + alertName(a.type) + "\",\"lat\":" + String(a.lat, 6) + ",\"lon\":" + String(a.lon, 6) +
             ",\"text\":\"" + esc(t) + "\"}");
}

static void handleRoutePoints()
{
    int id = server.arg("id").toInt();
    Route r;
    const Route *rp = &route;
    if (!(route.loaded() && id == activeRouteId)) {
        char path[24];
        snprintf(path, sizeof path, "/r/%d.rte", id);
        File f = LittleFS.open(path, "r");
        if (!f) { sendJson("{\"p\":[]}"); return; }
        std::vector<uint8_t> b(f.size());
        f.read(b.data(), b.size());
        f.close();
        if (!r.load(b.data(), b.size())) { sendJson("{\"p\":[]}"); return; }
        rp = &r;
    }
    size_t n = rp->pts.size(), step = n > 200 ? n / 200 : 1;
    String s = "{\"p\":[";
    for (size_t i = 0; i < n; i += step) {
        if (i) s += ",";
        s += "[" + String(rp->pts[i].lat * 1e-6, 6) + "," + String(rp->pts[i].lon * 1e-6, 6) + "]";
    }
    sendJson(s + "]}");
}

static void handleUpload()
{
    HTTPUpload &u = server.upload();
    if (u.status == UPLOAD_FILE_START) {
        upBuf.clear();
        upResult = "{\"ok\":false,\"err\":\"incomplete\"}";
    } else if (u.status == UPLOAD_FILE_WRITE) {
        if (upBuf.size() + u.currentSize <= 120 * 1024) upBuf.insert(upBuf.end(), u.buf, u.buf + u.currentSize);
        else upResult = "{\"ok\":false,\"err\":\"file too large\"}";
    } else if (u.status == UPLOAD_FILE_END) {
        Route r;
        if (upBuf.size() > 120 * 1024) return;
        if (!r.load(upBuf.data(), upBuf.size())) {
            upResult = "{\"ok\":false,\"err\":\"not a valid route file (checksum)\"}";
        } else {
            char path[24];
            snprintf(path, sizeof path, "/r/%u.rte", (unsigned)r.id);
            File f = LittleFS.open(path, "w");
            if (f) {
                size_t w = f.write(upBuf.data(), upBuf.size());
                f.close();
                upResult = (w == upBuf.size()) ? "{\"ok\":true,\"name\":\"" + esc(r.name) + "\"}" : "{\"ok\":false,\"err\":\"write failed\"}";
            } else upResult = "{\"ok\":false,\"err\":\"cannot open file\"}";
        }
        upBuf.clear();
        upBuf.shrink_to_fit();
    }
}

static void setupServer()
{
    server.on("/", []() {
        if (!firstConnection) { firstConnection = true; prefs.putBool("conn", true); }
        server.sendHeader("Cache-Control", "no-store");   // always load the page that is on the board, never a cached older one
        server.send_P(200, "text/html", PAGE);
    });
    server.on("/status", handleStatus);
    server.on("/alert", handleAlert);
    server.on("/route/points", handleRoutePoints);
    server.on("/route/upload", HTTP_POST, []() { sendJson(upResult); }, handleUpload);
    server.on("/route/start", []() {
        startTrip(server.arg("id").toInt(), server.arg("mode") == "bike" ? MODE_BIKE : MODE_HIKE);
        sendJson("{\"ok\":true}");
    });
    server.on("/route/stop", []() { stopTrip(); sendJson("{\"ok\":true}"); });
    server.on("/break", []() {
        bool ok = safety.startBreak(nowS(), (uint32_t)server.arg("minutes").toInt());
        sendJson(String("{\"ok\":") + (ok ? "true" : "false") + "}");
    });
    server.on("/break/end", []() { safety.endBreak(nowS()); sendJson("{\"ok\":true}"); });
    server.on("/overdue/answer", []() {
        bool fix = gps.location.isValid();
        safety.overdueAnswer(nowS(), server.arg("ok") == "1", fix, gps.location.lat(), gps.location.lng());
        sendJson("{\"ok\":true}");
    });
    server.on("/fall/cancel", []() { bootCancel = true; sendJson("{\"ok\":true}"); });
    server.on("/ap/travel", []() {
        // Wi-Fi off while the user travels to the start of a route. It comes back after N minutes, when BOOT is
        // pressed, or at once if an alert or a fall countdown needs it.
        long mins = server.arg("min").toInt();
        if (mins < 5) mins = 5;
        if (mins > 180) mins = 180;
        apTravelUntil = nowS() + (uint32_t)mins * 60;
        bootCancel = false;
        sendJson("{\"ok\":true}");
    });
    server.on("/reset", []() {
        if (safety.tripActive()) { sendJson("{\"ok\":false,\"err\":\"trip active\"}"); return; }
        prefs.putBool("conn", false);
        firstConnection = false;
        resetDone = true;
        sendJson("{\"ok\":true}");
    });
    server.on("/log.csv", []() { sendLogFile("/log.csv", logF); });
    server.on("/events.csv", []() { sendLogFile("/events.csv", evF); });
    server.on("/log/clear", []() {
        if (logF) logF.close();
        if (evF) evF.close();
        LittleFS.remove("/log.csv");
        LittleFS.remove("/events.csv");
        logOpen();
        logEvent("logs cleared");
        sendJson("{\"ok\":true}");
    });
    server.on("/alarm/test", []() {
        // pushes a test alert so the phone alarm (Tasker) can be tried without a fall; no cooldown
        double la = 0, lo = 0; bool fix = gps.location.isValid();
        if (fix) { la = gps.location.lat(); lo = gps.location.lng(); }
        alerts.push(A_TEST, nowS(), fix, la, lo, 0);
        logEvent("test alarm triggered");
        sendJson("{\"ok\":true}");
    });
    server.on("/mark", []() {
        String n = server.arg("n");
        n.replace(",", " ");
        logEvent("MARK %s", n.substring(0, 40).c_str());
        sendJson("{\"ok\":true}");
    });
    server.onNotFound([]() { server.send(404, "text/plain", "not found"); });
}

// ---------------- display ----------------
static void drawMap(bool fix)
{
    if (!route.loaded() || !fix) return;
    int32_t lat0 = (int32_t)(gps.location.lat() * 1e6), lon0 = (int32_t)(gps.location.lng() * 1e6);
    const float kLat = 0.111195f, kLon = 0.111195f * cosf(lat0 * 1e-6f * 0.017453293f);
    const float mPerPx = 5.0f;   // spec 7.1 [TEST]
    auto X = [&](int32_t lon) { return 64 + (int)((lon - lon0) * kLon / mPerPx); };
    auto Y = [&](int32_t lat) { return 28 - (int)((lat - lat0) * kLat / mPerPx); };
    for (size_t i = 0; i + 1 < route.pts.size(); i++) {
        int x1 = X(route.pts[i].lon), y1 = Y(route.pts[i].lat), x2 = X(route.pts[i + 1].lon), y2 = Y(route.pts[i + 1].lat);
        if ((x1 < -10 && x2 < -10) || (x1 > 138 && x2 > 138) || (y1 < -10 && y2 < -10) || (y1 > 74 && y2 > 74)) continue;
        disp->drawLine(x1, y1, x2, y2);
    }
    if (lastHeading >= 0) {
        // triangle pointing the way the user is moving (spec 7.1); the map is north-up
        float h = lastHeading * 0.017453293f;
        int x0 = 64 + (int)lroundf(8 * sinf(h)), y0 = 28 - (int)lroundf(8 * cosf(h));
        int x1 = 64 + (int)lroundf(6 * sinf(h + 2.5f)), y1 = 28 - (int)lroundf(6 * cosf(h + 2.5f));
        int x2 = 64 + (int)lroundf(6 * sinf(h - 2.5f)), y2 = 28 - (int)lroundf(6 * cosf(h - 2.5f));
        disp->drawTriangle(x0, y0, x1, y1, x2, y2);
    } else {
        disp->drawDisc(64, 28, 3);
    }
}

static void drawDisplay()
{
    if (!disp) return;
    uint32_t now = nowS();
    char l[40];
    disp->clearBuffer();
    if (!imuOk) {
        disp->setFont(u8g2_font_8x13_tf);
        disp->drawStr(0, 20, "IMU NOT FOUND");
    } else if (resetDone) {
        disp->setFont(u8g2_font_7x13_tf);
        disp->drawStr(0, 24, "Reset done.");
        disp->drawStr(0, 40, "Switch device off.");
    } else if (fallCountdown) {
        disp->setFont(u8g2_font_8x13B_tf);
        disp->drawStr(0, 14, "FALL?");
        disp->setFont(u8g2_font_6x10_tf);
        disp->drawStr(0, 30, "PRESS BOOT TO CANCEL");
        snprintf(l, sizeof l, "alert in %lu s", (unsigned long)(cfg.fall_countdown_s - (now - fallCountStart)));
        disp->drawStr(0, 46, l);
    } else if (now < fallShownUntil) {
        disp->setFont(u8g2_font_logisoso16_tr);
        disp->drawStr(0, 28, "FALL");
        disp->drawStr(0, 52, "ALERT SENT");
    } else if (!firstConnection) {
        disp->setFont(u8g2_font_6x10_tf);
        disp->drawStr(0, 10, "First use: connect");
        snprintf(l, sizeof l, "Wi-Fi: %s", AP_SSID);
        disp->drawStr(0, 24, l);
        snprintf(l, sizeof l, "Pass:  %s", AP_PASS);
        disp->drawStr(0, 36, l);
        disp->drawStr(0, 50, "Turn on auto-connect,");
        disp->drawStr(0, 62, "open 192.168.4.1");
    } else {
        State st = safety.state();
        bool fix = gps.location.isValid() && gps.location.age() < 3000;
        disp->setFont(u8g2_font_6x10_tf);
        if (st == State::STATIONARY) {
            disp->setFont(u8g2_font_8x13B_tf);
            disp->drawStr(0, 14, "STATIONARY");
            disp->setFont(u8g2_font_6x10_tf);
            disp->drawStr(0, 30, "START BREAK?");
            snprintf(l, sizeof l, "%lu s left", (unsigned long)safety.graceLeft(now));
            disp->drawStr(0, 44, l);
        } else if (st == State::OVERDUE) {
            disp->setFont(u8g2_font_8x13B_tf);
            disp->drawStr(0, 14, "OVERDUE");
            disp->setFont(u8g2_font_6x10_tf);
            disp->drawStr(0, 30, "ARE YOU OK?");
            snprintf(l, sizeof l, "%lu s left", (unsigned long)safety.overdueLeft(now));
            disp->drawStr(0, 44, l);
        } else if (st == State::BREAK) {
            disp->setFont(u8g2_font_8x13B_tf);
            disp->drawStr(0, 14, "BREAK");
            disp->setFont(u8g2_font_6x10_tf);
            snprintf(l, sizeof l, "%lu s left", (unsigned long)safety.breakLeft(now));
            disp->drawStr(0, 30, l);
        } else if (st == State::MOVING && route.loaded() && fix) {
            drawMap(fix);
            snprintf(l, sizeof l, "%dm%s", (int)lastDist, safety.offRoute() ? " OFF ROUTE" : "");
            disp->drawStr(0, 8, l);
        } else if (st == State::MOVING && route.loaded()) {
            disp->setFont(u8g2_font_8x13B_tf);
            disp->drawStr(0, 14, "LOADING");
            disp->setFont(u8g2_font_6x10_tf);
            snprintf(l, sizeof l, "%.20s", route.name);
            disp->drawStr(0, 28, l);
            snprintf(l, sizeof l, "%.1f km", route.total_m / 1000.0f);
            disp->drawStr(0, 40, l);
            snprintf(l, sizeof l, "GPS: %d sats, waiting", gps.satellites.isValid() ? (int)gps.satellites.value() : 0);
            disp->drawStr(0, 54, l);
        } else if (st == State::MOVING) {
            disp->setFont(u8g2_font_8x13B_tf);
            disp->drawStr(0, 14, "MONITORING");
            disp->setFont(u8g2_font_6x10_tf);
            snprintf(l, sizeof l, "GPS: %s", fix ? "fix" : "no fix");
            disp->drawStr(0, 30, l);
        } else {
            disp->setFont(u8g2_font_8x13B_tf);
            disp->drawStr(0, 14, route.loaded() ? "READY" : "NO ROUTE");
            disp->setFont(u8g2_font_6x10_tf);
            snprintf(l, sizeof l, "Wi-Fi %s", apOn ? AP_SSID : "off");
            disp->drawStr(0, 30, l);
            disp->drawStr(0, 44, apTravelUntil ? "BOOT: Wi-Fi back on" : "Open 192.168.4.1");
        }
        // bottom line: last classifier probability and alert count
        snprintf(l, sizeof l, "p=%.2f alerts=%d%s", lastProb, alerts.count(), apOn ? "" : " wifi-off");
        disp->setFont(u8g2_font_5x7_tf);
        disp->drawStr(0, 63, l);
    }
    disp->sendBuffer();
}

// ---------------- once-a-second logic (core 0) ----------------
static int16_t WA[fallfeat::WIN][3], WG[fallfeat::WIN][3];

// one CSV row per second: also printed on the serial port, so a PC can capture it while the board is on USB
static void logRow(uint32_t now, const float *f, float p, bool fix)
{
    char clk[12], b[400];
    gpsClock(clk, sizeof clk);
    int n = snprintf(b, sizeof b, "%lu,%s,%s,%.4f,%lu,%lu", (unsigned long)now, clk, stateName(safety.state()), p,
                     (unsigned long)invokeUs, (unsigned long)ageUs);
    for (int i = 0; i < fallfeat::NFEAT; i++) n += snprintf(b + n, sizeof b - n, ",%.5f", f[i]);
    n += snprintf(b + n, sizeof b - n, ",%d,%d,%.6f,%.6f,%.1f,%.0f,%.0f,%d\n", fix ? 1 : 0,
                  gps.satellites.isValid() ? (int)gps.satellites.value() : 0, fix ? gps.location.lat() : 0.0, fix ? gps.location.lng() : 0.0,
                  gps.speed.isValid() ? gps.speed.mps() : 0.0, lastDist, lastAlong, fallCountdown ? 1 : 0);
    Serial.print(b);
    if (logF && logBytes < LOG_MAX && safety.tripActive()) {   // flash log only during a trip; serial always
        logF.print(b);
        logBytes += n;
        static uint32_t lastFlush = 0;
        if (now - lastFlush >= 2) { lastFlush = now; logF.flush(); }
    }
}

static void onSecond()
{
    uint32_t now = nowS();
    uint32_t w = wr;
    bool quiet = true, stillForFall = false;
    float p = 0;
    float f[fallfeat::NFEAT] = {0};

    if (imuOk && w >= (uint32_t)fallfeat::WIN) {
        for (int i = 0; i < fallfeat::WIN; i++) {
            uint32_t k = (w - fallfeat::WIN + i) & (RING - 1);
            memcpy(WA[i], RA[k], sizeof WA[i]);
            memcpy(WG[i], RG[k], sizeof WG[i]);
        }
        // activity over the last second
        float sum = 0, sum2 = 0, gsum = 0;
        for (int i = fallfeat::WIN - 100; i < fallfeat::WIN; i++) {
            float ax = WA[i][0] * accScale, ay = WA[i][1] * accScale, az = WA[i][2] * accScale;
            float m = sqrtf(ax * ax + ay * ay + az * az);
            sum += m; sum2 += m * m;
            float gx = WG[i][0] * gyrScale, gy = WG[i][1] * gyrScale, gz = WG[i][2] * gyrScale;
            gsum += sqrtf(gx * gx + gy * gy + gz * gz);
        }
        float mean = sum / 100.0f, var = sum2 / 100.0f - mean * mean;
        float sd = var > 0 ? sqrtf(var) : 0, gmean = gsum / 100.0f;
        quiet = sd < 0.04f && gmean < 8.0f;
        stillForFall = sd < 0.08f && gmean < 20.0f;

        fallfeat::compute(WA, WG, accScale, gyrScale, f);
        uint32_t t0 = micros();
        p = classify(f);
        invokeUs = micros() - t0;
        ageUs = micros() - lastSampleUs;
    }
    lastProb = p;
    bool fix = gps.location.isValid() && gps.location.age() < 3000;
    // GPS course is only meaningful while moving (about walking pace or faster); otherwise keep the last good one
    if (fix && gps.course.isValid() && gps.speed.isValid() && gps.speed.mps() >= 1.0f) lastHeading = (float)gps.course.deg();
    bool flag = fallDet.update(p, stillForFall, cfg.prob_threshold, cfg.fall_still_s);
    if (flag && !fallCountdown) {
        fallCountdown = true;
        fallCountStart = now;
        fallMoveS = 0;
        bootCancel = false;
        fallLast = "countdown";
        Serial.println("fall: flag confirmed, countdown started");
        logEvent("fall flag confirmed, countdown started, p=%.2f", p);
    }
    bool fall = false;   // true only when the countdown ends uncancelled: that is what sends the alert
    if (fallCountdown) {
        // moving on along the route (GPS speed, and near the route when one is loaded) drops the flag silently
        bool onRoute = !(safety.tripActive() && route.loaded()) || (lastDist >= 0 && lastDist <= cfg.corridor_m);
        if (fix && gps.speed.isValid() && gps.speed.mps() >= cfg.fall_move_mps && onRoute) fallMoveS++;
        else fallMoveS = 0;
        if (bootCancel) {
            fallCountdown = false; fallLast = "cancelled by user";
            Serial.println("fall: cancelled by user");
            logEvent("fall countdown cancelled by user");
        } else if (fallMoveS >= cfg.fall_move_s) {
            fallCountdown = false; fallLast = "dropped, moving on route";
            Serial.println("fall: dropped, user is moving along the route");
            logEvent("fall flag dropped, user moving along the route");
        } else if (now - fallCountStart >= cfg.fall_countdown_s) {
            fallCountdown = false; fall = true; fallLast = "alert sent";
            fallShownUntil = now + 15;
            Serial.println("fall: countdown ended, alert sent");
            logEvent("fall countdown ended, alert sent");
        }
        bootCancel = false;
    }
    SafetyIn in;
    in.gps_valid = fix;
    in.lat = fix ? gps.location.lat() : 0;
    in.lon = fix ? gps.location.lng() : 0;
    in.moving = !quiet || (fix && gps.speed.isValid() && gps.speed.mps() > 0.8);
    in.fall_confirmed = fall;
    lastDist = -1;
    if (safety.tripActive() && route.loaded() && fix) {
        float d, a;
        int seg;
        if (route.nearest((int32_t)(in.lat * 1e6), (int32_t)(in.lon * 1e6), d, a, seg)) {
            lastDist = d;
            lastAlong = a;
            in.dist_to_route_m = d;
            in.along_m = a;
        }
    }
    safety.tick(now, in);

    // events for the log: classifier candidates, state changes, off-route, alerts
    static bool prevCand = false, prevOff = false;
    static State prevSt = State::IDLE;
    static uint32_t prevAlertId = 0;
    if (fallDet.candidate() && !prevCand) logEvent("classifier above threshold, p=%.2f", p);
    prevCand = fallDet.candidate();
    if (safety.state() != prevSt) { logEvent("state %s -> %s", stateName(prevSt), stateName(safety.state())); prevSt = safety.state(); }
    if (safety.offRoute() != prevOff) { logEvent("%s", safety.offRoute() ? "off route" : "back on route"); prevOff = safety.offRoute(); }
    Alert la;
    if (alerts.latest(la) && la.id != prevAlertId) {
        prevAlertId = la.id;
        char at[160];
        AlertManager::text(la, at, sizeof at);
        logEvent("alert #%lu: %s", (unsigned long)la.id, at);
    }
    logRow(now, f, p, fix);

    static uint32_t lastCk = 0;
    if (safety.tripActive() && now - lastCk >= 60) { lastCk = now; saveCheckpoint(); }

    // access point
    bool want = safety.apWanted(now) || fallCountdown;
    if (apTravelUntil) {
        if (bootCancel && !fallCountdown) { apTravelUntil = 0; bootCancel = false; }   // BOOT brings Wi-Fi back
        else if (now >= apTravelUntil) apTravelUntil = 0;
        else if (!fallCountdown && !alerts.hasUnsent()) want = false;
    }
    if (want) startAP(); else stopAP();
    if (resetDone) stopAP();

    drawDisplay();
}

static void logicTask(void *)
{
    uint32_t lastMs = millis();
    for (;;) {
        while (SerialGPS.available()) gps.encode(SerialGPS.read());
        if (digitalRead(BUTTON_PIN) == LOW) bootCancel = true;   // BOOT cancels a fall countdown (spec D38)
        if (apOn) server.handleClient();
        uint32_t ms = millis();
        if (ms - lastMs >= 1000) {
            lastMs += 1000;
            if (ms - lastMs > 2000) lastMs = ms;   // do not try to catch up after a long pause
            onSecond();
        }
        vTaskDelay(pdMS_TO_TICKS(2));
    }
}

// ---------------- setup / loop ----------------
void setup()
{
    setupBoards();   // LilyGO board init: power chip, SPI, display, GPS (detects L76K or u-blox)

#ifdef USE_TFLM
    if (!nnInit()) Serial.println("nn: init failed, using placeholder rule");
#endif
    LittleFS.begin(true);
    LittleFS.mkdir("/r");
    prefs.begin("mon", false);
    firstConnection = prefs.getBool("conn", false);
    loadTrips();
    closeUnfinishedTrip();
    logOpen();
    logEvent("boot, build " __DATE__ " " __TIME__);

    pinMode(BUTTON_PIN, INPUT_PULLUP);
    pinMode(SPI_CS, OUTPUT);
    digitalWrite(SPI_CS, HIGH);
    imuOk = qmi.begin(SDCardSPI, IMU_CS);
    if (imuOk) {
        // same settings as the data logger, so the model sees the same kind of data it was trained on
        qmi.configAccelerometer(SensorQMI8658::ACC_RANGE_16G, SensorQMI8658::ACC_ODR_500Hz, SensorQMI8658::LPF_MODE_3);
        qmi.configGyroscope(SensorQMI8658::GYR_RANGE_1024DPS, SensorQMI8658::GYR_ODR_448_4Hz, SensorQMI8658::LPF_MODE_3);
        qmi.enableGyroscope();
        qmi.enableAccelerometer();
        accScale = qmi.getAccelerometerScales();
        gyrScale = qmi.getGyroscopeScales();
    }

    setupServer();
    startAP();
    xTaskCreatePinnedToCore(logicTask, "logic", 16384, nullptr, 1, nullptr, 0);
}

void loop()
{
    // IMU sampling at 100 Hz on core 1; nothing else runs here
    static uint32_t nextUs = micros() + 10000;
    uint32_t t = micros();
    if (!imuOk) { delay(100); return; }
    if ((int32_t)(t - nextUs) >= 0) {
        nextUs += 10000;
        if ((int32_t)(t - nextUs) > 50000) nextUs = t + 10000;   // resync after a long stall
        int16_t a[3], g[3];
        if (qmi.getAccelRaw(a) && qmi.getGyroRaw(g)) {
            uint32_t i = wr & (RING - 1);
            memcpy(RA[i], a, sizeof a);
            memcpy(RG[i], g, sizeof g);
            lastSampleUs = t;
            wr = wr + 1;
        }
    }
}
