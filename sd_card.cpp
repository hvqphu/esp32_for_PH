#include <esp_heap_caps.h>
#include "sd_card.h"
#include "applog.h"
#include "pins.h"

static bool        s_mounted = false;
static const char* s_error   = "Chưa thử mount";
static char        s_status[40] = "Chưa kiểm tra";
static uint32_t    s_last_try_ms = 0;
static bool        s_tried = false;

struct SdTry {
    bool     mode1bit;
    uint32_t freq_khz;
    const char* label;
};

// Thứ tự: nhanh nhất -> chậm/an toàn nhất. Thẻ chậm / dây dài / thẻ cũ
// thường chỉ mount được ở 1-bit và tần số thấp.
static const SdTry TRIES[] = {
    { false, 40000, "4-bit 40MHz" },      // toc do cao nhat; phai qua kiem tra ghi/doc, neu loi tu ha xuong
    { false, 20000, "4-bit 20MHz" },
    { true,  20000, "1-bit 20MHz" },
    { true,  10000, "1-bit 10MHz" },
    { true,   4000, "1-bit 4MHz"  },
    { true,    400, "1-bit 400kHz"},
};

bool sd_mounted() { return s_mounted; }

static int s_try_idx = -1;

// Ghi 256 KB mau co dinh roi doc lai so sanh -> phat hien thẻ/day khong chay on dinh o tan so cao
static bool sd_selftest() {
    const size_t CH = 16384, N = 16;
    uint8_t* b = (uint8_t*)heap_caps_malloc(CH, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!b) b = (uint8_t*)malloc(CH);
    if (!b) return true;                                  // khong du RAM de thu -> coi nhu qua
    bool ok = true;
    File f = SD_MMC.open("/_sdtest.tmp", FILE_WRITE);
    if (!f) { free(b); return false; }
    for (size_t k = 0; k < N && ok; k++) {
        for (size_t i = 0; i < CH; i++) b[i] = (uint8_t)((i * 131 + k * 17) ^ (i >> 5));
        if (f.write(b, CH) != CH) ok = false;
    }
    f.close();
    if (ok) {
        f = SD_MMC.open("/_sdtest.tmp", FILE_READ);
        if (!f) ok = false;
        for (size_t k = 0; f && k < N && ok; k++) {
            if (f.read(b, CH) != (int)CH) { ok = false; break; }
            for (size_t i = 0; i < CH; i++) if (b[i] != (uint8_t)((i * 131 + k * 17) ^ (i >> 5))) { ok = false; break; }
        }
        if (f) f.close();
    }
    SD_MMC.remove("/_sdtest.tmp");
    free(b);
    return ok;
}

// Do toc do ghi/doc tuan tu that (KB/s). Dung buffer 32 KB, tong kb KB.
bool sd_benchmark(SdBench* r, uint32_t kb) {
    if (!r) return false;
    memset(r, 0, sizeof(*r));
    if (!sd_mount()) { snprintf(r->mode, sizeof(r->mode), "chua gan the"); return false; }
    snprintf(r->mode, sizeof(r->mode), "%s", s_try_idx >= 0 ? TRIES[s_try_idx].label : "?");
    const size_t CH = 32768;
    uint8_t* b = (uint8_t*)heap_caps_malloc(CH, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!b) b = (uint8_t*)malloc(CH);
    if (!b) return false;
    for (size_t i = 0; i < CH; i++) b[i] = (uint8_t)(i * 7 + (i >> 8));
    uint32_t n = kb * 1024u / CH; if (n < 1) n = 1;
    File f = SD_MMC.open("/_bench.tmp", FILE_WRITE);
    if (!f) { free(b); return false; }
    uint32_t t0 = micros(); bool ok = true;
    for (uint32_t k = 0; k < n && ok; k++) if (f.write(b, CH) != CH) ok = false;
    f.flush(); f.close();
    uint32_t tw = micros() - t0;
    t0 = micros();
    f = SD_MMC.open("/_bench.tmp", FILE_READ);
    if (f) { for (uint32_t k = 0; k < n; k++) { if (f.read(b, CH) != (int)CH) { ok = false; break; } } f.close(); } else ok = false;
    uint32_t tr = micros() - t0;
    SD_MMC.remove("/_bench.tmp");
    free(b);
    float mb = (float)n * CH / 1024.0f;                    // KB
    r->w_kbs = tw ? mb * 1e6f / tw : 0; r->r_kbs = tr ? mb * 1e6f / tr : 0;
    r->ok = ok;
    Serial.printf("SD bench (%s): ghi %.0f KB/s, doc %.0f KB/s\n", r->mode, r->w_kbs, r->r_kbs);
    return ok;
}

void sd_unmount() {
    if (s_mounted) {
        SD_MMC.end();
        s_mounted = false;
        snprintf(s_status, sizeof(s_status), "Đã tháo");
    }
}

const char* sd_error()       { return s_error; }
const char* sd_status_text() { return s_status; }

bool sd_mount() {
    if (s_mounted) return true;

    // Tránh thử lại liên tục khi không có thẻ (mỗi lần thử mất vài giây)
    if (s_tried && (millis() - s_last_try_ms) < 3000) return false;
    s_tried = true;

    if (!SD_MMC.setPins(SD_CLK, SD_CMD, SD_D0, SD_D1, SD_D2, SD_D3)) {
        s_error = "Lỗi cấu hình chân SD";
        applog_set("sd", false, "lỗi cấu hình chân");
        snprintf(s_status, sizeof(s_status), "Lỗi chân SD");
        s_last_try_ms = millis();
        return false;
    }

    for (size_t i = 0; i < sizeof(TRIES) / sizeof(TRIES[0]); i++) {
        SD_MMC.end();
        delay(20);
        // format_if_mount_failed = false -> KHONG BAO GIO tu format the
        if (!SD_MMC.begin("/sdcard", TRIES[i].mode1bit, false, TRIES[i].freq_khz, 16)) continue;

        if (SD_MMC.cardType() == CARD_NONE) { SD_MMC.end(); continue; }

        if (TRIES[i].freq_khz > 20000 && !sd_selftest()) {      // 40 MHz khong on dinh -> thu che do cham hon
            Serial.printf("SD: %s loi doc/ghi, ha toc do\n", TRIES[i].label);
            SD_MMC.end(); continue;
        }
        s_try_idx = (int)i;
        s_mounted = true;
        s_error = "";
        snprintf(s_status, sizeof(s_status), "OK %s", TRIES[i].label);
        applog_set("sd", true, "ok %s", TRIES[i].label);
        Serial.printf("SD: mount OK (%s), %llu MB\n", TRIES[i].label,
                      (unsigned long long)(SD_MMC.cardSize() / (1024ULL * 1024ULL)));
        return true;
    }

    SD_MMC.end();
    s_last_try_ms = millis();
    s_error = "Hãy dùng thẻ FAT32 (không exFAT)";
    snprintf(s_status, sizeof(s_status), "Không đọc được");
    Serial.println("SD: mount that bai o moi che do");
    applog_set("sd", false, "không đọc được thẻ (FAT32?)");
    return false;
}
