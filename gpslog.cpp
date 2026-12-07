#include "gpslog.h"
#include <Preferences.h>
#include <math.h>
#include "sd_card.h"

#define GL_DIR        "/gpslog"
#define GL_ROTATE_B   (20UL * 1024UL * 1024UL)      // moi file toi da ~20 MB (de tai ve / chuyen doi tren dien thoai)

static File      s_f;
static char      s_name[40] = "";
static char      s_buf[2048];
static size_t    s_len = 0;
static uint32_t  s_flush_ms = 0, s_cap_ms = 0, s_last_log_ms = 0, s_last_write_ms = 0, s_last_time = 0xFFFFFFFF;
static uint32_t  s_fsize = 0;
static int8_t    s_en = -1;
static bool      s_moving = false;          // dang trong 1 hanh trinh (bat dau khi >= 5 km/h)
static uint32_t  s_still_ms = 0;            // thoi diem bat dau dung yen (toc do ~0)
static bool      s_session = false;

bool gpslog_enabled() {
    if (s_en < 0) { Preferences p; p.begin("gps", true); s_en = p.getBool("log", true) ? 1 : 0; p.end(); }
    return s_en == 1;
}
void gpslog_set_enabled(bool on) {
    s_en = on ? 1 : 0;
    Preferences p; p.begin("gps", false); p.putBool("log", on); p.end();
    if (!on) gpslog_stop();
}
void gpslog_session(bool on) { s_session = on; }
int gpslog_fixed_hz() { return 0; }              // v7.8: KHONG ep tan suat; log ghi theo tan suat tu dong 1-5 Hz cua GPS
const char* gpslog_current() { return s_f ? s_name : ""; }
bool gpslog_active() { return s_f && (millis() - s_last_write_ms) < 8000; }

static void gl_write_buf() {
    if (s_f && s_len) { s_f.write((const uint8_t*)s_buf, s_len); s_fsize += s_len; s_f.flush(); }
    s_len = 0; s_flush_ms = millis();
}
void gpslog_flush() { gl_write_buf(); }
void gpslog_stop() {
    gl_write_buf();
    if (s_f) s_f.close();
    s_name[0] = 0; s_fsize = 0; s_last_time = 0xFFFFFFFF; s_moving = false; s_still_ms = 0;
}

uint64_t gpslog_total_bytes() {
    if (!sd_mounted()) return 0;
    File d = SD_MMC.open(GL_DIR);
    if (!d || !d.isDirectory()) { if (d) d.close(); return 0; }
    uint64_t t = 0;
    for (File c = d.openNextFile(); c; c = d.openNextFile()) { if (!c.isDirectory()) t += c.size(); c.close(); }
    d.close();
    return t;
}
// Xoa file cu nhat (ten theo thoi gian nen sap theo ten) cho toi khi tong < GPSLOG_CAP_BYTES
void gpslog_enforce_cap() {
    if (!sd_mounted()) return;
    for (int guard = 0; guard < 64; guard++) {
        File d = SD_MMC.open(GL_DIR);
        if (!d || !d.isDirectory()) { if (d) d.close(); return; }
        uint64_t total = 0; char oldest[48] = "";
        for (File c = d.openNextFile(); c; c = d.openNextFile()) {
            if (!c.isDirectory()) {
                total += c.size();
                String n = String(c.name()); int sl = n.lastIndexOf('/'); if (sl >= 0) n = n.substring(sl + 1);
                if (n != String(strrchr(s_name, '/') ? strrchr(s_name, '/') + 1 : s_name) && n.endsWith(".csv") && (!oldest[0] || strcmp(n.c_str(), oldest) < 0)) strlcpy(oldest, n.c_str(), sizeof(oldest));
            }
            c.close();
        }
        d.close();
        if (total < GPSLOG_CAP_BYTES || !oldest[0]) return;
        char p[64]; snprintf(p, sizeof(p), GL_DIR "/%s", oldest);
        SD_MMC.remove(p);
        Serial.printf("GPSLOG: day %s -> xoa log cu %s\n", total < (1ULL << 40) ? "5GB" : "?", oldest);
    }
}

static bool gl_open(TinyGPSPlus& g) {
    if (!sd_mounted() && !sd_mount()) return false;
    SD_MMC.mkdir(GL_DIR);
    snprintf(s_name, sizeof(s_name), GL_DIR "/%04u%02u%02u_%02u%02u%02u.csv",
             (unsigned)g.date.year(), (unsigned)g.date.month(), (unsigned)g.date.day(),
             (unsigned)g.time.hour(), (unsigned)g.time.minute(), (unsigned)g.time.second());
    s_f = SD_MMC.open(s_name, FILE_WRITE);
    if (!s_f) { s_name[0] = 0; return false; }
    s_fsize = 0; s_len = 0;
    const char* hdr = "#Smart Display GPS log v1 | time = UTC+0\n"
                      "time_utc,lat,lon,alt_m,speed_kmh,course_deg\n";
    s_f.write((const uint8_t*)hdr, strlen(hdr)); s_fsize += strlen(hdr); s_f.flush();
    gpslog_enforce_cap(); s_cap_ms = millis();
    return true;
}

void gpslog_feed(TinyGPSPlus& g) {
    if (!gpslog_enabled()) return;
    uint32_t now = millis();
    // dinh ky: day buffer ra the, kiem tra dung luong
    if (s_f && now - s_flush_ms > 5000) gl_write_buf();
    if (s_f && now - s_cap_ms > 600000UL) { s_cap_ms = now; gpslog_enforce_cap(); }

    if (!g.location.isValid() || !g.date.isValid() || !g.time.isValid() || g.location.age() > 2000) return;
    uint32_t tv = g.time.value();
    if (tv == s_last_time) return;                          // chua co cau moi
    s_last_time = tv;
    if (!(g.hdop.isValid() ? g.hdop.hdop() < 5.0 : false) || !g.satellites.isValid() || g.satellites.value() < 4) return;   // chi ghi khi fix tot
    double kmh = g.speed.isValid() ? g.speed.kmph() : 0;
    // Bat dau ghi khi toc do >= 5 km/h; ghi lien tuc; dung ghi khi toc do < 1 km/h (~0) lien tuc 2 giay
    if (!s_moving) {
        if (kmh < 5.0) return;
        s_moving = true; s_still_ms = 0;
    } else if (kmh < 1.0) {
        if (!s_still_ms) s_still_ms = now;
        else if (now - s_still_ms >= 2000) { s_moving = false; s_still_ms = 0; gl_write_buf(); return; }
    } else s_still_ms = 0;
    s_last_log_ms = now;

    if (!s_f || s_fsize + s_len > GL_ROTATE_B) { if (s_f) gpslog_stop(); if (!gl_open(g)) return; }
    char course[8] = "";
    if (g.course.isValid() && kmh >= 1.0) snprintf(course, sizeof(course), "%d", (int)(g.course.deg() + 0.5) % 360);
    char line[96];
    int n = snprintf(line, sizeof(line), "%04u-%02u-%02uT%02u:%02u:%02u.%uZ,%.6f,%.6f,%.1f,%.1f,%s\n",
        (unsigned)g.date.year(), (unsigned)g.date.month(), (unsigned)g.date.day(),
        (unsigned)g.time.hour(), (unsigned)g.time.minute(), (unsigned)g.time.second(), (unsigned)(g.time.centisecond() / 10),
        g.location.lat(), g.location.lng(), g.altitude.isValid() ? g.altitude.meters() : 0.0, kmh, course);
    if (n <= 0) return;
    if (s_len + n >= sizeof(s_buf)) gl_write_buf();
    memcpy(s_buf + s_len, line, n); s_len += n;
    s_last_write_ms = now;
}
