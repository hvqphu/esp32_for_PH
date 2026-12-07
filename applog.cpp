#include "applog.h"
#include "app_manager.h"
#include <Arduino.h>
#include <LittleFS.h>
#include <esp_heap_caps.h>
#include <stdarg.h>
#include <string.h>

#define LOG_MAX 40
struct Entry { char tag[14]; char msg[56]; bool ok; };
static Entry s_e[LOG_MAX];
static int   s_n = 0;
static bool  s_dirty = false;
static uint32_t s_last_save = 0;
static const char* LOG_FILE = "/applog.txt";

// --- phat hien cap phat bo nho that bai (het RAM) ---
static volatile bool        s_fail = false;
static volatile uint32_t    s_fail_size = 0, s_fail_caps = 0;
static volatile uint32_t    s_fail_count = 0;
static void on_alloc_fail(size_t size, uint32_t caps, const char* fn) {
    (void)fn;
    s_fail_size = (uint32_t)size; s_fail_caps = caps; s_fail_count = s_fail_count + 1; s_fail = true;
}

static const char* APP_NAMES[APP_COUNT] = {
    "home", "máy tính", "đồng hồ", "cài đặt", "ảnh", "nhạc", "visualizer",
    "ghi âm", "gps", "thời tiết", "mpu", "ai chat", "video", "media", "giải trí", "tải lên", "audio fx", "radio", "ban do"
};

static void save_file() {
    File f = LittleFS.open(LOG_FILE, "w");
    if (!f) return;
    for (int i = 0; i < s_n; i++) if (!s_e[i].ok) f.printf("%s|%s\n", s_e[i].tag, s_e[i].msg);
    f.close();
}

void applog_init() {
    s_n = 0;
    File f = LittleFS.open(LOG_FILE, "r");
    if (f) {
        while (f.available() && s_n < LOG_MAX) {
            String line = f.readStringUntil('\n'); line.trim();
            int p = line.indexOf('|');
            if (p <= 0) continue;
            strlcpy(s_e[s_n].tag, line.substring(0, p).c_str(), sizeof(s_e[s_n].tag));
            strlcpy(s_e[s_n].msg, line.substring(p + 1).c_str(), sizeof(s_e[s_n].msg));
            s_e[s_n].ok = false;
            s_n++;
        }
        f.close();
    }
    heap_caps_register_failed_alloc_callback(on_alloc_fail);
}

void applog_set(const char* tag, bool ok, const char* fmt, ...) {
    char msg[56];
    va_list ap; va_start(ap, fmt); vsnprintf(msg, sizeof(msg), fmt, ap); va_end(ap);
    int idx = -1;
    for (int i = 0; i < s_n; i++) if (strcmp(s_e[i].tag, tag) == 0) { idx = i; break; }
    if (idx < 0) {
        if (s_n >= LOG_MAX) {                      // day: bo dong ok cu nhat
            int victim = 0;
            for (int i = 0; i < s_n; i++) if (s_e[i].ok) { victim = i; break; }
            for (int i = victim; i < s_n - 1; i++) s_e[i] = s_e[i + 1];
            s_n--;
        }
        idx = s_n++;
    }
    bool changed = strcmp(s_e[idx].msg, msg) != 0 || s_e[idx].ok != ok || strcmp(s_e[idx].tag, tag) != 0;
    strlcpy(s_e[idx].tag, tag, sizeof(s_e[idx].tag));
    strlcpy(s_e[idx].msg, msg, sizeof(s_e[idx].msg));
    bool was_err = !s_e[idx].ok;
    s_e[idx].ok = ok;
    if (changed && (!ok || was_err)) s_dirty = true;
    Serial.printf("LOG %s: %s %s\n", tag, ok ? "ok" : "LOI", msg);
}

int  applog_count() { return s_n; }
bool applog_get(int i, const char** tag, const char** msg, bool* ok) {
    if (i < 0 || i >= s_n) return false;
    *tag = s_e[i].tag; *msg = s_e[i].msg; *ok = s_e[i].ok; return true;
}
int applog_error_count() { int c = 0; for (int i = 0; i < s_n; i++) if (!s_e[i].ok) c++; return c; }

void applog_clear_all() {
    s_n = 0;
    LittleFS.remove(LOG_FILE);
    s_dirty = false;
}

void applog_clear_errors() {
    int w = 0;
    for (int i = 0; i < s_n; i++) if (s_e[i].ok) s_e[w++] = s_e[i];
    s_n = w;
    LittleFS.remove(LOG_FILE);
    s_dirty = false;
}

void applog_poll() {
    if (s_fail) {
        uint32_t sz = s_fail_size, caps = s_fail_caps, cnt = s_fail_count;
        s_fail = false;
        AppId id = AppManager::instance().getCurrentAppId();
        char tag[14]; snprintf(tag, sizeof(tag), "ram:%s", (id < APP_COUNT) ? APP_NAMES[id] : "?");
        const char* kind = (caps & MALLOC_CAP_SPIRAM) ? "PSRAM" : ((caps & MALLOC_CAP_DMA) ? "DMA" : "RAM");
        applog_set(tag, false, "hết %s: cần %uB (lần %u)", kind, (unsigned)sz, (unsigned)cnt);
    }
    if (s_dirty && millis() - s_last_save > 5000) { s_last_save = millis(); s_dirty = false; save_file(); }
}
