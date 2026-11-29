// EPL428 fall-data logger, LilyGO T-Beam S3 Supreme.
//
// What it does
//   * Short hold on the BOOT button (about 0.4 s) starts / stops a recording.
//   * Each recording is one file /tNNNN.bin in flash (LittleFS). NNNN counts up.
//   * 6 raw IMU values (QMI8658 accel + gyro) are sampled at LOG_HZ and kept in RAM
//     (PSRAM if present) while recording, then written to flash when you stop.
//     Writing flash only after the recording avoids flash stalls that could drop samples.
//   * The OLED shows state, trial number, elapsed time, dropped samples and free space.
//   * USB serial commands (115200, newline terminated) move files to the laptop:
//        ls | get /tNNNN.bin | del /tNNNN.bin | delall | df | status
//     Use tools/fl_tool.py instead of typing these by hand.
//
// Record format (little endian, 16 bytes): uint32 t_ms, int16 ax ay az gx gy gz
// File header (32 bytes) holds sample rate and scale factors (see FileHeader).

#include <Arduino.h>
#include <LittleFS.h>
#include "LoRaBoards.h"
#include "SensorQMI8658.hpp"

// ---------------- settings you may change ----------------
static const uint16_t LOG_HZ = 100;            // sample rate written to the file
static const uint32_t MAX_RECORD_SEC = 20 * 60; // hard stop, protects RAM
static const uint32_t HOLD_MS = 400;           // BOOT hold time to toggle recording
// ---------------------------------------------------------

#pragma pack(push, 1)
struct Sample {
    uint32_t t_ms;
    int16_t a[3];
    int16_t g[3];
};
struct FileHeader {
    char magic[8];          // "FALLLOG1"
    uint16_t version;       // 1
    uint16_t hz;            // LOG_HZ
    uint16_t rec_size;      // 16
    uint16_t reserved;
    float acc_g_per_lsb;    // accel scale
    float gyr_dps_per_lsb;  // gyro scale
    uint32_t trial;
    uint32_t pad;
};
#pragma pack(pop)
static_assert(sizeof(Sample) == 16, "Sample must be 16 bytes");
static_assert(sizeof(FileHeader) == 32, "FileHeader must be 32 bytes");

static SensorQMI8658 qmi;
static float accScale = 16.0f / 32768.0f;
static float gyrScale = 1024.0f / 32768.0f;

enum State : uint8_t { ST_BOOT, ST_IDLE, ST_REC, ST_SAVING, ST_ERROR };
static volatile State state = ST_BOOT;
static volatile uint32_t shownTrial = 0;       // trial number shown on OLED
static volatile uint32_t shownCount = 0;       // samples recorded
static volatile uint32_t shownDropped = 0;     // late/missed ticks
static volatile uint32_t shownFreeKB = 0;
static volatile uint32_t shownSavedKB = 0;
static char errText[24] = "";

static Sample *buf = nullptr;
static uint32_t bufCap = 0;
static uint32_t nSamples = 0;
static uint32_t nDropped = 0;
static uint32_t trialNo = 0;
static bool fsOk = false;

// ------------- helpers -------------
static uint32_t nextTrialNumber()
{
    uint32_t best = 0;
    File root = LittleFS.open("/");
    if (!root) return 1;
    File f = root.openNextFile();
    while (f) {
        String n = f.name();
        if (n.startsWith("/")) n.remove(0, 1);
        if (n.length() == 9 && n[0] == 't' && n.endsWith(".bin")) {
            uint32_t v = (uint32_t)n.substring(1, 5).toInt();
            if (v > best) best = v;
        }
        f = root.openNextFile();
    }
    return best + 1;
}

static void updateFree()
{
    size_t total = LittleFS.totalBytes();
    size_t used = LittleFS.usedBytes();
    shownFreeKB = (uint32_t)((total - used) / 1024);
}

static bool allocBuffer()
{
    uint32_t want = (uint32_t)LOG_HZ * MAX_RECORD_SEC;
    buf = (Sample *)ps_malloc((size_t)want * sizeof(Sample));
    if (buf) {
        bufCap = want;
        return true;
    }
    // no PSRAM: fall back to a smaller internal buffer (about 60 s at 100 Hz)
    uint32_t small = (uint32_t)LOG_HZ * 60;
    buf = (Sample *)malloc((size_t)small * sizeof(Sample));
    if (buf) {
        bufCap = small;
        Serial.println("WARN: no PSRAM, max recording is 60 s");
        return true;
    }
    return false;
}

// ------------- OLED task (core 0, the only code that draws) -------------
static void displayTask(void *)
{
    for (;;) {
        if (disp) {
            char l1[24], l2[24], l3[24], l4[24];
            State s = state;
            const char *name = s == ST_IDLE ? "READY" : s == ST_REC ? "REC" : s == ST_SAVING ? "SAVING" : s == ST_ERROR ? "ERROR" : "BOOT";
            snprintf(l1, sizeof l1, "%s", name);
            if (s == ST_REC || s == ST_SAVING) snprintf(l2, sizeof l2, "trial %04lu", (unsigned long)shownTrial);
            else snprintf(l2, sizeof l2, "next  %04lu", (unsigned long)shownTrial);
            if (s == ST_REC) {
                uint32_t c = shownCount;
                snprintf(l3, sizeof l3, "%lu.%lus", (unsigned long)(c / LOG_HZ), (unsigned long)((c % LOG_HZ) * 10 / LOG_HZ));
                snprintf(l4, sizeof l4, "late %lu", (unsigned long)shownDropped);
            } else if (s == ST_ERROR) {
                snprintf(l3, sizeof l3, "%s", errText);
                l4[0] = 0;
            } else {
                snprintf(l3, sizeof l3, "free %luKB", (unsigned long)shownFreeKB);
                if (shownSavedKB) snprintf(l4, sizeof l4, "saved %luKB", (unsigned long)shownSavedKB);
                else l4[0] = 0;
            }
            disp->clearBuffer();
            disp->setFont(u8g2_font_logisoso20_tr);
            disp->drawStr(0, 22, l1);
            disp->setFont(u8g2_font_8x13_tf);
            disp->drawStr(0, 40, l2);
            disp->drawStr(0, 54, l3);
            disp->drawStr(0, 64, l4);
            disp->sendBuffer();
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

// ------------- recording -------------
static void startRecording()
{
    if (!fsOk || !buf) return;
    trialNo = nextTrialNumber();
    nSamples = 0;
    nDropped = 0;
    shownTrial = trialNo;
    shownCount = 0;
    shownDropped = 0;
    shownSavedKB = 0;
    state = ST_REC;
}

static void stopAndSave()
{
    state = ST_SAVING;
    char path[16];
    snprintf(path, sizeof path, "/t%04lu.bin", (unsigned long)trialNo);
    File f = LittleFS.open(path, "w");
    bool ok = (bool)f;
    if (ok) {
        FileHeader h = {};
        memcpy(h.magic, "FALLLOG1", 8);
        h.version = 1;
        h.hz = LOG_HZ;
        h.rec_size = sizeof(Sample);
        h.acc_g_per_lsb = accScale;
        h.gyr_dps_per_lsb = gyrScale;
        h.trial = trialNo;
        ok = f.write((const uint8_t *)&h, sizeof h) == sizeof h;
        const uint8_t *p = (const uint8_t *)buf;
        size_t left = (size_t)nSamples * sizeof(Sample);
        while (ok && left) {
            size_t n = left > 4096 ? 4096 : left;
            ok = f.write(p, n) == n;
            p += n;
            left -= n;
        }
        f.close();
    }
    updateFree();
    if (ok) {
        shownSavedKB = (uint32_t)(((size_t)nSamples * sizeof(Sample) + sizeof(FileHeader)) / 1024);
        state = ST_IDLE;
    } else {
        strncpy(errText, "save failed", sizeof errText);
        state = ST_ERROR;
    }
    // next trial number shown on the OLED
    if (state == ST_IDLE) shownTrial = nextTrialNumber();
}

// ------------- serial commands (only while not recording) -------------
static void cmdLs()
{
    File root = LittleFS.open("/");
    File f = root.openNextFile();
    while (f) {
        String n = f.name();
        if (!n.startsWith("/")) n = "/" + n;
        Serial.printf("FILE %s %u\n", n.c_str(), (unsigned)f.size());
        f = root.openNextFile();
    }
    Serial.println("END");
}

static void cmdGet(const String &path)
{
    File f = LittleFS.open(path, "r");
    if (!f) {
        Serial.println("ERR nofile");
        return;
    }
    uint32_t size = f.size();
    Serial.printf("SIZE %u\n", (unsigned)size);
    Serial.flush();
    uint8_t chunk[512];
    uint32_t sum = 0;
    uint32_t left = size;
    while (left) {
        size_t n = f.read(chunk, left > sizeof chunk ? sizeof chunk : left);
        if (n == 0) break;
        for (size_t i = 0; i < n; i++) sum += chunk[i];
        size_t off = 0;
        while (off < n) {
            size_t w = Serial.write(chunk + off, n - off);
            if (w == 0) delay(1);
            off += w;
        }
        left -= n;
    }
    Serial.printf("\nSUM %lu\n", (unsigned long)sum);
}

static void handleSerial()
{
    static String line;
    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c == '\r') continue;
        if (c != '\n') {
            if (line.length() < 80) line += c;
            continue;
        }
        String cmd = line;
        line = "";
        cmd.trim();
        if (cmd.length() == 0) continue;
        if (cmd == "status") {
            Serial.printf("STATUS state=%d trial=%lu free_kb=%lu hz=%u\n", (int)state, (unsigned long)shownTrial, (unsigned long)shownFreeKB, LOG_HZ);
            continue;
        }
        if (state == ST_REC || state == ST_SAVING) {
            Serial.println("ERR busy");
            continue;
        }
        if (cmd == "ls") cmdLs();
        else if (cmd.startsWith("get ")) cmdGet(cmd.substring(4));
        else if (cmd.startsWith("del ")) {
            String p = cmd.substring(4);
            Serial.println(LittleFS.remove(p) ? "OK" : "ERR nofile");
            updateFree();
            shownTrial = nextTrialNumber();
        } else if (cmd == "delall") {
            File root = LittleFS.open("/");
            File f = root.openNextFile();
            String names[200];
            int n = 0;
            while (f && n < 200) {
                String nm = f.name();
                if (!nm.startsWith("/")) nm = "/" + nm;
                names[n++] = nm;
                f = root.openNextFile();
            }
            for (int i = 0; i < n; i++) LittleFS.remove(names[i]);
            updateFree();
            shownTrial = nextTrialNumber();
            Serial.println("OK");
        } else if (cmd == "df") {
            Serial.printf("DF total=%u used=%u\n", (unsigned)LittleFS.totalBytes(), (unsigned)LittleFS.usedBytes());
        } else {
            Serial.println("ERR unknown");
        }
    }
}

// ------------- setup / loop -------------
void setup()
{
    setupBoards();   // LilyGO board init: power chip, SPI, display, GPS (prints GPS model)

    xTaskCreatePinnedToCore(displayTask, "oled", 4096, nullptr, 1, nullptr, 0);

    fsOk = LittleFS.begin(true);   // true = format on first use
    if (!fsOk) {
        strncpy(errText, "FS fail", sizeof errText);
        state = ST_ERROR;
        return;
    }
    if (!allocBuffer()) {
        strncpy(errText, "no RAM", sizeof errText);
        state = ST_ERROR;
        return;
    }

    pinMode(SPI_CS, OUTPUT);    // SD card chip select high; the SD card shares the SPI bus with the IMU
    digitalWrite(SPI_CS, HIGH);

    if (!qmi.begin(SDCardSPI, IMU_CS)) {
        strncpy(errText, "IMU not found", sizeof errText);
        state = ST_ERROR;
        return;
    }

    // +-16 g so impacts do not clip; +-1024 dps for fast rotation in a fall.
    // Low-pass about 13% of output rate (about 60 Hz) so a 100 Hz log is not badly aliased.
    qmi.configAccelerometer(SensorQMI8658::ACC_RANGE_16G, SensorQMI8658::ACC_ODR_500Hz, SensorQMI8658::LPF_MODE_3);
    qmi.configGyroscope(SensorQMI8658::GYR_RANGE_1024DPS, SensorQMI8658::GYR_ODR_448_4Hz, SensorQMI8658::LPF_MODE_3);
    qmi.enableGyroscope();
    qmi.enableAccelerometer();
    accScale = qmi.getAccelerometerScales();
    gyrScale = qmi.getGyroscopeScales();

    pinMode(BUTTON_PIN, INPUT_PULLUP);
    updateFree();
    shownTrial = nextTrialNumber();
    state = ST_IDLE;
    Serial.printf("READY hz=%u acc_scale=%.6f gyr_scale=%.6f buf=%lu samples\n", LOG_HZ, accScale, gyrScale, (unsigned long)bufCap);
}

void loop()
{
    static uint32_t pressStart = 0;
    static bool pressHandled = false;
    static uint32_t nextTickUs = 0;

    if (state == ST_ERROR || state == ST_BOOT) {
        handleSerial();
        delay(20);
        return;
    }

    // --- button: hold BOOT for HOLD_MS to toggle ---
    bool down = digitalRead(BUTTON_PIN) == LOW;
    if (down) {
        if (pressStart == 0) pressStart = millis();
        if (!pressHandled && millis() - pressStart >= HOLD_MS) {
            pressHandled = true;
            if (state == ST_IDLE) {
                startRecording();
                nextTickUs = micros() + 1000000UL / LOG_HZ;
            } else if (state == ST_REC) {
                stopAndSave();
            }
        }
    } else {
        pressStart = 0;
        pressHandled = false;
    }

    if (state == ST_REC) {
        uint32_t now = micros();
        if ((int32_t)(now - nextTickUs) >= 0) {
            // count ticks we were too late for (more than one period behind)
            uint32_t period = 1000000UL / LOG_HZ;
            int32_t late = (int32_t)(now - nextTickUs);
            if (late >= (int32_t)period) {
                uint32_t missed = (uint32_t)late / period;
                nDropped += missed;
                shownDropped = nDropped;
                nextTickUs += missed * period;
            }
            nextTickUs += period;

            Sample s;
            int16_t a[3], g[3];
            bool okA = qmi.getAccelRaw(a);
            bool okG = qmi.getGyroRaw(g);
            if (okA && okG && nSamples < bufCap) {
                s.t_ms = millis();
                memcpy(s.a, a, sizeof a);
                memcpy(s.g, g, sizeof g);
                buf[nSamples++] = s;
                shownCount = nSamples;
            } else if (!(okA && okG)) {
                nDropped++;
                shownDropped = nDropped;
            }
            if (nSamples >= bufCap) {
                stopAndSave();   // buffer full
            }
        }
        // no serial printing and no delay here: keep the timing tight
        handleSerial();
    } else {
        handleSerial();
        delay(5);
    }
}
