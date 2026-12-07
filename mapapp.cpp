#include <esp_heap_caps.h>
#include <math.h>
#include <Preferences.h>
#include <new>
#include <JPEGDEC.h>
#include <WiFiClientSecure.h>
#include <TinyGPSPlus.h>
#include <mbedtls/platform.h>
#include <SD_MMC.h>
#include "display.h"
#include "mapapp.h"
#include "location.h"
#include "task_util.h"
#include "config.h"
#include "pins.h"
#include "wifi_manager.h"
#include "sd_card.h"
#include "gpslog.h"
#include "autorotate.h"
#include "vi_font.h"

MapApp mapApp;

static bool s_sd_ok = false;               // the SD co san sang -> luu/doc o ban do (chi kieu Duong)

// ============================================================================
//  Toa do Web Mercator
// ============================================================================
static const int TS = 256;                 // kich thuoc o ban do
static const int MARGIN = 128;             // le dem quanh khung nhin (de keo khong lo vung trong)
static const int ZMIN = 3, ZMAX = 18;
static inline double world_size(int z) { return (double)TS * (double)(1UL << z); }
static void ll2w(double lat, double lon, int z, double* x, double* y) {
    double n = world_size(z);
    *x = (lon + 180.0) / 360.0 * n;
    double r = lat * M_PI / 180.0;
    *y = (1.0 - log(tan(r) + 1.0 / cos(r)) / M_PI) / 2.0 * n;
}
static void w2ll(double x, double y, int z, double* lat, double* lon) {
    double n = world_size(z);
    *lon = x / n * 360.0 - 180.0;
    *lat = atan(sinh(M_PI * (1.0 - 2.0 * y / n))) * 180.0 / M_PI;
}

// ============================================================================
//  Tai o ban do: bo nho tam (PSRAM) -> mang. TLS cap phat trong PSRAM (RAM trong chi con ~48 KB, khong du cho 2 bo dem TLS 16 KB)
// ============================================================================
static const char* HOST = "server.arcgisonline.com";
static const char* PATH_FMT[2] = {"/ArcGIS/rest/services/World_Street_Map/MapServer/tile/%d/%d/%d",
                                  "/ArcGIS/rest/services/World_Imagery/MapServer/tile/%d/%d/%d"};

static void* tls_calloc(size_t n, size_t s) {
    void* p = heap_caps_calloc(n, s, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_calloc(n, s, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    return p;
}
static void tls_free(void* p) { heap_caps_free(p); }

struct CacheEnt { int8_t style; int8_t z; int32_t x, y; uint8_t* data; size_t len; uint32_t stamp; };
static const int NCACHE = 48;
static CacheEnt s_cache[NCACHE];
static uint32_t s_stamp = 0;
static WiFiClient* s_cl = nullptr;
static bool s_tls = false, s_404 = false;     // s_tls: da chuyen sang HTTPS (may chu chuyen huong / HTTP khong ket noi)
static volatile bool s_run = false, s_task_done = true;
static volatile uint32_t s_gen = 0;
static char s_err[48] = "";
static char s_why[24] = "";

static String read_line(WiFiClient* c, uint32_t to_ms) {
    String s; uint32_t t0 = millis();
    while (s_run && millis() - t0 < to_ms) {
        if (c->available()) { char ch = (char)c->read(); if (ch == '\n') return s; if (ch != '\r') s += ch; }
        else if (!c->connected()) break; else delay(2);
    }
    return s;
}
static bool read_n(WiFiClient* c, uint8_t* dst, size_t n, uint32_t idle_ms) {
    size_t got = 0; uint32_t t0 = millis();
    while (got < n && s_run) {
        int av = c->available();
        if (av > 0) { int r = c->read(dst + got, min((size_t)av, n - got)); if (r > 0) { got += r; t0 = millis(); } }
        else { if (!c->connected() || millis() - t0 > idle_ms) return false; delay(2); }
    }
    return got == n;
}
static void cl_drop() { if (s_cl) { s_cl->stop(); delete s_cl; s_cl = nullptr; } }

// Uu tien HTTP thuong (khong ton RAM TLS); may chu chuyen huong / khong ket noi -> HTTPS (TLS trong PSRAM)
static bool net_fetch(int style, int z, int x, int y, uint8_t** out, size_t* outlen) {
    s_404 = false;
    if (!WifiMgr::isConnected()) { strlcpy(s_err, "Chưa kết nối WiFi", sizeof(s_err)); return false; }
    char path[128]; snprintf(path, sizeof(path), PATH_FMT[style], z, y, x);
    for (int attempt = 0; attempt < 3 && s_run; attempt++) {
        if (!s_cl || !s_cl->connected()) {
            cl_drop();
            bool ok;
            if (s_tls) {
                WiFiClientSecure* c = new WiFiClientSecure(); c->setInsecure(); s_cl = c;
                ok = c->connect(HOST, 443, 10000);
            } else {
                s_cl = new WiFiClient();
                ok = s_cl->connect(HOST, 80, 6000);
            }
            if (!ok) {
                cl_drop();
                if (!s_tls) { strlcpy(s_why, "HTTP không kết nối", sizeof(s_why)); s_tls = true; continue; }
                snprintf(s_err, sizeof(s_err), "Không kết nối được máy chủ (%s)", s_why[0] ? s_why : "HTTPS");
                delay(300); continue;
            }
        }
        s_cl->print(String("GET ") + path + " HTTP/1.1\r\nHost: " + HOST + "\r\nUser-Agent: SmartDisplay/1.0\r\nAccept: image/jpeg\r\nConnection: keep-alive\r\n\r\n");
        String st = read_line(s_cl, 8000);
        int code = 0; { int sp = st.indexOf(' '); if (sp > 0) code = st.substring(sp + 1).toInt(); }
        long clen = -1; bool chunked = false, closeit = false;
        for (int i = 0; i < 40 && s_run; i++) {
            String h = read_line(s_cl, 8000); if (h.length() == 0) break;
            String lo = h; lo.toLowerCase();
            if (lo.startsWith("content-length:")) clen = lo.substring(15).toInt();
            else if (lo.startsWith("transfer-encoding:") && lo.indexOf("chunked") >= 0) chunked = true;
            else if (lo.startsWith("connection:") && lo.indexOf("close") >= 0) closeit = true;
        }
        if (code == 301 || code == 302 || code == 307 || code == 308) {
            cl_drop();
            if (!s_tls) { snprintf(s_why, sizeof(s_why), "HTTP chuyển %d", code); s_tls = true; continue; }
            snprintf(s_err, sizeof(s_err), "Máy chủ chuyển hướng (%d)", code); return false;
        }
        if (code != 200) { cl_drop(); snprintf(s_err, sizeof(s_err), "Máy chủ trả mã %d", code); if (code == 404) { s_404 = true; return false; } continue; }
        uint8_t* buf = nullptr; size_t len = 0;
        if (!chunked && clen > 0 && clen < 300000) {
            buf = (uint8_t*)heap_caps_malloc(clen, MALLOC_CAP_SPIRAM);
            if (buf && read_n(s_cl, buf, clen, 8000)) len = clen; else { free(buf); buf = nullptr; }
        } else if (chunked) {
            size_t cap = 65536; buf = (uint8_t*)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM); bool ok = buf != nullptr;
            while (ok && s_run) {
                String sz = read_line(s_cl, 8000); sz.trim();
                if (!sz.length()) { ok = false; break; }
                long n = strtol(sz.c_str(), nullptr, 16);
                if (n == 0) { read_line(s_cl, 2000); break; }
                if (len + n > cap) { size_t nc = cap * 2; while (nc < len + n) nc *= 2; if (nc > 400000) { ok = false; break; }
                    uint8_t* nb = (uint8_t*)heap_caps_realloc(buf, nc, MALLOC_CAP_SPIRAM); if (!nb) { ok = false; break; } buf = nb; cap = nc; }
                if (!read_n(s_cl, buf + len, n, 8000)) { ok = false; break; }
                len += n; read_line(s_cl, 2000);
            }
            if (!ok) { free(buf); buf = nullptr; len = 0; }
        }
        if (closeit || !buf) cl_drop();
        if (buf && len > 100 && buf[0] == 0xFF && buf[1] == 0xD8) { *out = buf; *outlen = len; return true; }
        if (buf) free(buf);
        strlcpy(s_err, "Tải ô bản đồ lỗi", sizeof(s_err));
    }
    return false;
}

static void cache_put(int style, int z, int x, int y, uint8_t* data, size_t len) {
    int idx = -1; uint32_t oldest = 0xFFFFFFFF;
    for (int i = 0; i < NCACHE; i++) { if (!s_cache[i].data) { idx = i; break; } if (s_cache[i].stamp < oldest) { oldest = s_cache[i].stamp; idx = i; } }
    if (s_cache[idx].data) free(s_cache[idx].data);
    s_cache[idx] = {(int8_t)style, (int8_t)z, x, y, data, len, ++s_stamp};
}
// ---- the SD: /map/s<kieu>/<z>/<x>/<y>.jpg (thu muc theo x de moi thu muc it file) ----
static void tile_path(char* o, size_t n, int style, int z, int x, int y) { snprintf(o, n, "/map/s%d/%d/%d/%d.jpg", style, z, x, y); }
static void sd_mkpath(int style, int z, int x) {
    static int ls = -1, lz = -1, lx = -1;
    if (ls == style && lz == z && lx == x) return;
    char p[40];
    SD_MMC.mkdir("/map");
    snprintf(p, sizeof(p), "/map/s%d", style); SD_MMC.mkdir(p);
    snprintf(p, sizeof(p), "/map/s%d/%d", style, z); SD_MMC.mkdir(p);
    snprintf(p, sizeof(p), "/map/s%d/%d/%d", style, z, x); SD_MMC.mkdir(p);
    ls = style; lz = z; lx = x;
}
static bool sd_write_tile(int style, int z, int x, int y, const uint8_t* d, size_t n) {
    if (!s_sd_ok) return false;
    sd_mkpath(style, z, x);
    char fn[48]; tile_path(fn, sizeof(fn), style, z, x, y);
    File f = SD_MMC.open(fn, FILE_WRITE);
    if (!f) return false;
    size_t w = f.write(d, n); f.close();
    if (w != n) { SD_MMC.remove(fn); return false; }
    return true;
}
// Tra ve con tro du lieu JPEG (thuoc bo nho tam, hop le toi lan get_tile ke tiep)
static bool get_tile(int style, int z, int x, int y, uint8_t** out, size_t* len) {
    for (int i = 0; i < NCACHE; i++) {
        CacheEnt& e = s_cache[i];
        if (e.data && e.style == style && e.z == z && e.x == x && e.y == y) { e.stamp = ++s_stamp; *out = e.data; *len = e.len; return true; }
    }
    if (s_sd_ok && style == 0) {
        char fn[48]; tile_path(fn, sizeof(fn), style, z, x, y);
        File f = SD_MMC.open(fn);
        if (f) {
            size_t n = f.size();
            uint8_t* b = (n > 100 && n < 300000) ? (uint8_t*)heap_caps_malloc(n, MALLOC_CAP_SPIRAM) : nullptr;
            if (b && f.read(b, n) == (int)n) { f.close(); cache_put(style, z, x, y, b, n); *out = b; *len = n; return true; }
            if (b) free(b);
            f.close();
        }
    }
    uint8_t* b = nullptr; size_t n = 0;
    if (!net_fetch(style, z, x, y, &b, &n)) return false;
    if (style == 0) sd_write_tile(style, z, x, y, b, n);          // luu lai de lan sau xem offline
    cache_put(style, z, x, y, b, n);
    *out = b; *len = n; return true;
}

// ============================================================================
//  Tai san khu vuc vao the SD (z10..z17) cho 4 thanh pho
// ============================================================================
struct DlCity { const char* name; double lat, lon; };
// 34 tinh/thanh pho sau sap nhap (toa do trung tam hanh chinh gan dung)
#define NDL 34
static const DlCity DLC[NDL] = {
    {"Hà Nội", 21.0285, 105.8542}, {"Huế", 16.4637, 107.5909}, {"Lai Châu", 22.3964, 103.4584}, {"Điện Biên", 21.3860, 103.0230},
    {"Sơn La", 21.3256, 103.9188}, {"Lạng Sơn", 21.8537, 106.7615}, {"Quảng Ninh", 20.9712, 107.0448}, {"Thanh Hóa", 19.8067, 105.7852},
    {"Nghệ An", 18.6796, 105.6813}, {"Hà Tĩnh", 18.3428, 105.9057}, {"Cao Bằng", 22.6657, 106.2522}, {"Tuyên Quang", 21.8236, 105.2180},
    {"Lào Cai", 22.4809, 103.9755}, {"Thái Nguyên", 21.5928, 105.8442}, {"Phú Thọ", 21.3227, 105.4020}, {"Bắc Ninh", 21.1861, 106.0763},
    {"Hưng Yên", 20.6464, 106.0511}, {"Hải Phòng", 20.8449, 106.6881}, {"Ninh Bình", 20.2506, 105.9745}, {"Quảng Trị", 17.4689, 106.6223},
    {"Đà Nẵng", 16.0544, 108.2022}, {"Quảng Ngãi", 15.1205, 108.7923}, {"Gia Lai", 13.7829, 109.2196}, {"Khánh Hòa", 12.2388, 109.1967},
    {"Lâm Đồng", 11.9404, 108.4583}, {"Đắk Lắk", 12.6667, 108.0383}, {"TP. Hồ Chí Minh", 10.7769, 106.7009}, {"Đồng Nai", 10.9574, 106.8426},
    {"Tây Ninh", 11.3100, 106.0980}, {"Cần Thơ", 10.0452, 105.7469}, {"Vĩnh Long", 10.2537, 105.9722}, {"Đồng Tháp", 10.4602, 105.6336},
    {"Cà Mau", 9.1769, 105.1524}, {"An Giang", 10.3711, 105.4328} };
static const uint64_t MAP_CAP = 5ULL * 1024ULL * 1024ULL * 1024ULL;      // gioi han 5 GB cho ban do
static const int DL_ZMIN = 10, DL_ZMAX = 17;
static const int DL_RAD[8] = {30, 30, 30, 30, 30, 20, 15, 8};     // ban kinh (km) cho z10..z17

static void deg2tile(double lat, double lon, int z, long* x, long* y) {
    double wx, wy; ll2w(lat, lon, z, &wx, &wy);
    long n = 1L << z;
    long tx = (long)floor(wx / TS), ty = (long)floor(wy / TS);
    *x = tx < 0 ? 0 : (tx >= n ? n - 1 : tx);
    *y = ty < 0 ? 0 : (ty >= n ? n - 1 : ty);
}
static void dl_bbox(int c, int z, long* x0, long* x1, long* y0, long* y1) {
    double km = DL_RAD[z - DL_ZMIN];
    double dlat = km / 111.32, dlon = km / (111.32 * cos(DLC[c].lat * M_PI / 180.0));
    long xa, ya, xb, yb;
    deg2tile(DLC[c].lat + dlat, DLC[c].lon - dlon, z, &xa, &ya);      // tren-trai
    deg2tile(DLC[c].lat - dlat, DLC[c].lon + dlon, z, &xb, &yb);      // duoi-phai
    *x0 = xa; *x1 = xb; *y0 = ya; *y1 = yb;
}
static uint32_t dl_count(int c) {
    uint32_t t = 0;
    for (int z = DL_ZMIN; z <= DL_ZMAX; z++) { long a, b, c2, d; dl_bbox(c, z, &a, &b, &c2, &d); t += (uint32_t)((b - a + 1) * (d - c2 + 1)); }
    return t;
}
struct Dl {
    volatile bool active = false;
    int cfirst = 0, clast = 0, c = 0, z = DL_ZMIN;
    long x0 = 0, x1 = 0, y0 = 0, y1 = 0, x = 0, y = 0;
    volatile uint32_t ok = 0, skip = 0, fail = 0, done = 0, total = 0;
    int streak = 0;
    bool del = false; uint64_t bytes = 0;
    char stop_msg[48] = "";
};
static Dl dl;
// Trang thai tung thanh pho: da tai xong chua + dung luong (luu /map/idx.txt)
static uint8_t s_done[NDL]; static uint32_t s_dbytes[NDL];
static void idx_load() {
    memset(s_done, 0, sizeof(s_done)); memset(s_dbytes, 0, sizeof(s_dbytes));
    if (!s_sd_ok) return;
    File f = SD_MMC.open("/map/idx.txt");
    if (!f) return;
    while (f.available()) { String l = f.readStringUntil('\n'); int id = -1; unsigned long b = 0; if (sscanf(l.c_str(), "%d %lu", &id, &b) == 2 && id >= 0 && id < NDL) { s_done[id] = 1; s_dbytes[id] = (uint32_t)b; } }
    f.close();
}
static void idx_save() {
    if (!s_sd_ok) return;
    SD_MMC.mkdir("/map");
    File f = SD_MMC.open("/map/idx.txt", FILE_WRITE);
    if (!f) return;
    for (int i = 0; i < NDL; i++) if (s_done[i]) f.printf("%d %lu\n", i, (unsigned long)s_dbytes[i]);
    f.close();
}
static uint64_t used_bytes() { uint64_t t = 0; for (int i = 0; i < NDL; i++) if (s_done[i]) t += s_dbytes[i]; return t; }
static uint32_t dl_count(int c);
static uint32_t avg_tile() {                         // dung luong trung binh 1 o (tu cac thanh pho da tai), mac dinh 30 KB
    uint64_t b = 0, n = 0;
    for (int i = 0; i < NDL; i++) if (s_done[i]) { b += s_dbytes[i]; n += dl_count(i); }
    return (n > 1000) ? (uint32_t)(b / n) : 30000u;
}
static volatile bool s_dl_cancel = false;

static void dl_enter_range() { dl_bbox(dl.c, dl.z, &dl.x0, &dl.x1, &dl.y0, &dl.y1); dl.x = dl.x0; dl.y = dl.y0; }
static void dl_begin(int which, bool del) {      // which = chi so thanh pho; del = xoa thay vi tai
    dl.cfirst = which; dl.clast = which; dl.del = del; dl.bytes = 0;
    dl.ok = dl.skip = dl.fail = dl.done = 0; dl.streak = 0; dl.stop_msg[0] = 0;
    dl.total = 0; for (int c = dl.cfirst; c <= dl.clast; c++) dl.total += dl_count(c);
    dl.c = dl.cfirst; dl.z = DL_ZMIN; dl_enter_range();
    s_dl_cancel = false; dl.active = true;
}
static void dl_finish() {                          // goi khi chay het 1 thanh pho
    int c = dl.c;
    if (c < 0 || c >= NDL) return;
    if (dl.del) { s_done[c] = 0; s_dbytes[c] = 0; idx_save(); strlcpy(dl.stop_msg, "Đã xóa", sizeof(dl.stop_msg)); }
    else if (dl.fail == 0 && !dl.stop_msg[0]) { s_done[c] = 1; s_dbytes[c] = dl.bytes > 0xFFFFFFFFULL ? 0xFFFFFFFFu : (uint32_t)dl.bytes; idx_save(); strlcpy(dl.stop_msg, "Tải xong", sizeof(dl.stop_msg)); }
    else if (!dl.stop_msg[0]) strlcpy(dl.stop_msg, "Xong, còn ô lỗi - bấm tải lại", sizeof(dl.stop_msg));
}
static void dl_advance() {
    dl.y++;
    if (dl.y > dl.y1) { dl.y = dl.y0; dl.x++;
        if (dl.x > dl.x1) { dl.z++;
            if (dl.z > DL_ZMAX) { dl.z = DL_ZMIN; dl.c++; if (dl.c > dl.clast) { dl.active = false; dl.c = dl.clast; dl_finish(); return; } }
            dl_enter_range();
        }
    }
}
static void dl_step() {                           // tai 1 o (chay trong task ban do)
    if (!s_sd_ok) { strlcpy(dl.stop_msg, "Không có thẻ nhớ", sizeof(dl.stop_msg)); dl.active = false; return; }
    char fn[48]; tile_path(fn, sizeof(fn), 0, dl.z, (int)dl.x, (int)dl.y);
    if (dl.del) {                                   // che do xoa: go cac o trong vung cua thanh pho
        for (int k = 0; k < 20 && dl.active; k++) {
            tile_path(fn, sizeof(fn), 0, dl.z, (int)dl.x, (int)dl.y);
            if (SD_MMC.remove(fn)) dl.ok++; else dl.skip++;
            dl.done++; dl_advance();
        }
        delay(1);
        return;
    }
    File ex = SD_MMC.open(fn);
    if (ex) { dl.bytes += ex.size(); ex.close(); dl.skip++; dl.streak = 0; }
    else {
        uint8_t* b = nullptr; size_t n = 0;
        if (net_fetch(0, dl.z, (int)dl.x, (int)dl.y, &b, &n)) {
            if (sd_write_tile(0, dl.z, (int)dl.x, (int)dl.y, b, n)) { dl.ok++; dl.bytes += n; } else { dl.fail++; strlcpy(dl.stop_msg, "Ghi thẻ lỗi", sizeof(dl.stop_msg)); }
            free(b); dl.streak = 0;
            if (used_bytes() + dl.bytes > MAP_CAP) { strlcpy(dl.stop_msg, "Đầy 5 GB: xóa bản đồ cũ để tải thêm", sizeof(dl.stop_msg)); dl.active = false; return; }
        } else if (s_404) { dl.skip++; dl.streak = 0; }
        else { dl.fail++; if (++dl.streak >= 8) { strlcpy(dl.stop_msg, "Dừng: lỗi mạng liên tiếp", sizeof(dl.stop_msg)); dl.active = false; return; } }
    }
    dl.done++;
    dl_advance();
}

// ============================================================================
//  Ve ban do vao bo dem (task rieng)
// ============================================================================
static JPEGDEC* s_jpeg = nullptr;                 // cap phat trong PSRAM (static JPEGDEC chiem ~10+ KB RAM trong .bss, lam nho khoi RAM lien tuc)
static uint16_t* s_dst = nullptr;
static int s_dw = 0, s_dh = 0;
static int tileDraw(JPEGDRAW* d) {
    if (!s_dst || !d || !d->pPixels) return 0;
    const int x0 = d->x < 0 ? 0 : d->x;
    const int x1 = (d->x + d->iWidth > s_dw) ? s_dw : d->x + d->iWidth;
    if (x0 >= x1) return 1;
    const int sx = x0 - d->x;
    for (int row = 0; row < d->iHeight; row++) {
        int dy = d->y + row;
        if (dy < 0 || dy >= s_dh) continue;
        memcpy(s_dst + (size_t)dy * s_dw + x0, d->pPixels + (size_t)row * d->iWidth + sx, (size_t)(x1 - x0) * 2);
    }
    return 1;
}

static uint16_t* s_buf[2] = {nullptr, nullptr};
static int s_BW = 0, s_BH = 0;
static volatile int  s_front = 0;
static double s_rcx = 0, s_rcy = 0; static int s_rz = 15, s_rstyle = 0;
static volatile bool s_req = false, s_ready = false;
static volatile int s_done_idx = 0, s_done_z = 0, s_done_style = 0, s_prog = 0, s_total = 0, s_fail = 0;
static double s_done_cx = 0, s_done_cy = 0;

struct TileRef { int tx, ty; double d; };

static bool render(uint32_t gen, double cx, double cy, int z, int style) {
    const int back = 1 - s_front;
    uint16_t* b = s_buf[back];
    s_dst = b; s_dw = s_BW; s_dh = s_BH;
    for (int i = 0, n = s_BW * s_BH; i < n; i++) b[i] = 0x2965;                 // nen xam toi cho vung chua tai
    const long ox = (long)floor(cx) - s_BW / 2, oy = (long)floor(cy) - s_BH / 2;
    const long nt = 1L << z;
    const long tx0 = (long)floor((double)ox / TS), tx1 = (long)floor((double)(ox + s_BW - 1) / TS);
    const long ty0 = (long)floor((double)oy / TS), ty1 = (long)floor((double)(oy + s_BH - 1) / TS);
    TileRef list[40]; int n = 0;
    for (long ty = ty0; ty <= ty1 && n < 40; ty++) for (long tx = tx0; tx <= tx1 && n < 40; tx++) {
        if (ty < 0 || ty >= nt) continue;
        double mx = tx * TS + TS / 2.0, my = ty * TS + TS / 2.0;
        list[n++] = {(int)tx, (int)ty, (mx - cx) * (mx - cx) + (my - cy) * (my - cy)};
    }
    for (int i = 1; i < n; i++) { TileRef t = list[i]; int j = i - 1; while (j >= 0 && list[j].d > t.d) { list[j + 1] = list[j]; j--; } list[j + 1] = t; }   // o gan tam truoc
    s_total = n; s_prog = 0; s_fail = 0; s_err[0] = 0;
    int netfail = 0;
    for (int i = 0; i < n; i++) {
        if (!s_run || gen != s_gen) return false;
        long wx = ((list[i].tx % nt) + nt) % nt;                                  // quan quanh kinh do
        uint8_t* data; size_t len;
        if (get_tile(style, z, (int)wx, list[i].ty, &data, &len)) {
            if (s_jpeg->openRAM(data, (int)len, tileDraw)) {
                s_jpeg->setPixelType(RGB565_LITTLE_ENDIAN);
                s_jpeg->decode((int)(list[i].tx * (long)TS - ox), (int)(list[i].ty * (long)TS - oy), 0);
                s_jpeg->close();
            } else s_fail++;
            netfail = 0;
        } else { s_fail++; if (!s_404 && ++netfail >= 3) break; }      // 3 o lien tiep loi mang -> bo (khong quay vong)
        s_prog = i + 1;
    }
    return gen == s_gen && s_run;
}

static void map_task(void*) {
    while (s_run) {
        if (!s_ready && s_req) {
            uint32_t g1, g2; double cx, cy; int z, st;
            do { g1 = s_gen; cx = s_rcx; cy = s_rcy; z = s_rz; st = s_rstyle; g2 = s_gen; } while (g1 != g2);
            s_req = false;
            if (render(g1, cx, cy, z, st)) {
                s_done_idx = 1 - s_front; s_done_cx = cx; s_done_cy = cy; s_done_z = z; s_done_style = st;
                s_ready = true;
            } else if (g1 != s_gen) s_req = true;                                // bi huy do yeu cau moi
            continue;
        }
        if (dl.active) {
            if (s_dl_cancel) { dl.active = false; strlcpy(dl.stop_msg, "Đã dừng tải", sizeof(dl.stop_msg)); }
            else { dl_step(); continue; }
        }
        delay(15);
    }
    cl_drop();
    s_task_done = true;
    vTaskDelete(NULL);
}

// ============================================================================
//  Giao dien
// ============================================================================
struct City { const char* name; double lat, lon; };
static const City CITIES[] = {
    {"Hà Nội", 21.0285, 105.8542}, {"TP. Hồ Chí Minh", 10.7769, 106.7009}, {"Đà Nẵng", 16.0544, 108.2022},
    {"Huế", 16.4637, 107.5909}, {"Hải Phòng", 20.8449, 106.6881}, {"Nha Trang", 12.2388, 109.1967},
    {"Đà Lạt", 11.9404, 108.4583}, {"Cần Thơ", 10.0452, 105.7469}, {"Vũng Tàu", 10.3460, 107.0843},
    {"Phú Quốc", 10.2899, 103.9840}, {"Quy Nhơn", 13.7765, 109.2237}, {"Vinh", 18.6796, 105.6813}, {"Bắc Giang", 21.2810, 106.1970},
};
static const int NCITY = sizeof(CITIES) / sizeof(CITIES[0]);

static lv_obj_t *s_view, *s_img, *s_info, *s_marker, *s_scr, *s_scale_bar, *s_scale_lbl, *s_list, *s_dlp, *s_btn_gps;
static lv_img_dsc_t s_dsc;
static double s_cx, s_cy;                 // tam logic (pixel the gioi o zoom hien tai)
static double s_dcx, s_dcy;               // tam cua bo dem dang hien
static int s_z = 15, s_style = 0, s_dz = 15, s_dstyle = 0;
static int s_VW, s_VH;
static bool s_follow = true, s_pending = false, s_moved = false, s_touching = false, s_gps_btn_on = false;
static uint32_t s_last_touch = 0;
static const uint32_t AUTO_FOLLOW_MS = 20000;   // sau chung nay khong cham man hinh -> tu bam theo vi tri lai
static uint32_t s_press_ms = 0, s_last_tap = 0;
static TinyGPSPlus s_gps;
static bool s_has_fix = false; static double s_glat = 0, s_glon = 0;
static uint32_t s_t_enter = 0; static bool s_fb9600 = false;
// ---- GPS: ket noi nhanh + tan suat tu dong 1-5 Hz + toc do + Total ----
static lv_obj_t *s_spd_ring = nullptr, *s_spd_lbl = nullptr;
static uint32_t s_baud = 0, s_baud_t = 0, s_chars0 = 0; static int s_baud_try = 0; static bool s_baud_ok = false;
static int s_hz = 1, s_maxhz = 5; static uint32_t s_rate_t = 0, s_eval_t = 0, s_good_ms = 0, s_bad_ms = 0;
static double s_tot = 0, s_tot_saved = 0, s_pl_lat = 0, s_pl_lon = 0; static bool s_pl_ok = false; static uint32_t s_tot_t = 0; static int s_spd_shown = -2;
static const uint32_t BAUD_LIST[3] = {115200, 9600, 38400};
static void gps_nmea(const char* body) {
    uint8_t cs = 0; for (const char* p = body; *p; p++) cs ^= (uint8_t)*p;
    char o[64]; snprintf(o, sizeof(o), "$%s*%02X\r\n", body, cs); Serial2.write((const uint8_t*)o, strlen(o));
}
static void gps_set_rate(int hz) {
    if (hz < 1) hz = 1; if (hz > s_maxhz) hz = s_maxhz;
    { int f = gpslog_fixed_hz(); if (f && s_maxhz >= f) { hz = f; if (hz == s_hz && s_baud_ok) return; } }   // dang ghi log: giu 3 Hz
    uint16_t ms = (uint16_t)(1000 / hz);
    uint8_t u[] = {0xB5,0x62,0x06,0x08,0x06,0x00,(uint8_t)(ms & 0xFF),(uint8_t)(ms >> 8),0x01,0x00,0x01,0x00,0,0};
    uint8_t a = 0, b = 0; for (int i = 2; i < 12; i++) { a += u[i]; b += a; } u[12] = a; u[13] = b;
    Serial2.write(u, sizeof(u));
    char body[20]; snprintf(body, sizeof(body), "PMTK220,%u", ms); gps_nmea(body);
    s_hz = hz; s_rate_t = millis(); s_good_ms = s_bad_ms = 0;
}
static void gps_open() {
    Preferences p; p.begin("gps", true); uint32_t sv = p.getUInt("baud", 0); p.end();
    s_baud_try = 0; s_baud_ok = false;
    s_baud = (sv == 115200 || sv == 9600 || sv == 38400) ? sv : 115200;      // thu baud lan truoc truoc
    Serial2.begin(s_baud, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
    s_baud_t = millis(); s_chars0 = s_gps.charsProcessed();
    s_maxhz = (s_baud >= 38400) ? 5 : 2; s_hz = 1; s_rate_t = millis(); s_good_ms = s_bad_ms = 0;
}
static void gps_link_step() {            // chua co du lieu sau 1.2 s -> doi sang baud khac ngay (nhanh hon cho 4 s truoc day)
    if (s_baud_ok) return;
    if (s_gps.charsProcessed() - s_chars0 >= 20) {
        s_baud_ok = true; s_maxhz = (s_baud >= 38400) ? 5 : 2;
        Preferences p; p.begin("gps", false); if (p.getUInt("baud", 0) != s_baud) p.putUInt("baud", s_baud); p.end();
        gps_set_rate(1); return;
    }
    if (millis() - s_baud_t < 1200) return;
    uint32_t nb = 0;
    for (int k = 0; k < 3 && !nb; k++) { s_baud_try++; uint32_t c = BAUD_LIST[(s_baud_try) % 3]; if (c != s_baud) nb = c; }
    if (!nb) nb = 9600;
    s_baud = nb; Serial2.updateBaudRate(nb); s_baud_t = millis(); s_chars0 = s_gps.charsProcessed();
}
static void gps_adapt() {                // 1-5 Hz theo chat luong tin hieu, nguong giong app GPS
    if (!s_baud_ok || millis() - s_eval_t < 250) return;
    s_eval_t = millis();
    bool good = false, bad = true;
    if (s_gps.location.isValid() && s_gps.hdop.isValid()) {
        float h = s_gps.hdop.hdop(); int n = s_gps.satellites.isValid() ? (int)s_gps.satellites.value() : 0;
        good = (h < 2.5f) && (n >= 6); bad = (h > 4.0f) || (n < 4);
    }
    if (good) { s_good_ms += 250; s_bad_ms = 0; }
    else if (bad) { s_bad_ms += 250; s_good_ms = 0; }
    else { if (s_good_ms > 100) s_good_ms -= 100; if (s_bad_ms > 100) s_bad_ms -= 100; }
    if (s_bad_ms >= 2000 && s_hz > 1) gps_set_rate(s_hz - 1);
    else if (s_good_ms >= 3000 && s_hz < s_maxhz) gps_set_rate(s_hz + 1);
}
static double hav_m(double la1, double lo1, double la2, double lo2) {
    double dx = (lo2 - lo1) * 111320.0 * cos((la1 + la2) * 0.5 * M_PI / 180.0), dy = (la2 - la1) * 110574.0;
    return sqrt(dx * dx + dy * dy);
}
static void tot_save(bool force) {
    if (s_tot - s_tot_saved < (force ? 0.5 : 20.0)) return;
    Preferences p; p.begin("gps", false); p.putDouble("total", p.getDouble("total", 0.0) + (s_tot - s_tot_saved)); p.end();   // cong vao Total cua app GPS
    s_tot_saved = s_tot; s_tot_t = millis();
}
static void gps_stats() {                // cung quy tac update_stats cua app GPS
    if (!s_gps.location.isValid() || !s_gps.location.isUpdated()) return;
    bool okfix = s_gps.hdop.isValid() && s_gps.hdop.hdop() < 5.0 && s_gps.satellites.isValid() && s_gps.satellites.value() >= 4;
    double la = s_gps.location.lat(), lo = s_gps.location.lng();
    if (okfix) loc_report_gps(la, lo);   // luu vi tri cho thoi tiet
    double kmh = s_gps.speed.isValid() ? s_gps.speed.kmph() : 0;
    if (okfix && kmh >= 5.0) {
        if (s_pl_ok) { double d = hav_m(s_pl_lat, s_pl_lon, la, lo); if (d >= 3.0 && d < 200.0) { s_tot += d; s_pl_lat = la; s_pl_lon = lo; } }
        else { s_pl_lat = la; s_pl_lon = lo; s_pl_ok = true; }
    } else if (!okfix || kmh < 5.0) { if (kmh < 5.0) { s_pl_lat = la; s_pl_lon = lo; s_pl_ok = okfix; } }
    if (millis() - s_tot_t > 60000) tot_save(false);
}
static void gps_status_text(char* o, size_t n) {         // giong dong trang thai cua app GPS
    static uint32_t pass = 0, pass_ms = 0;
    uint32_t pc = s_gps.passedChecksum(); if (pc != pass) { pass = pc; pass_ms = millis(); }
    bool nmea_ok = (millis() - pass_ms) < 3000;
    int sv = s_gps.satellites.isValid() ? (int)s_gps.satellites.value() : 0;
    if (s_has_fix) snprintf(o, n, "%d Hz  %d sat%s", s_hz, sv, gpslog_active() ? "  LOG" : "");
    else snprintf(o, n, "tìm sat s%d %s e%u", sv, nmea_ok ? "ok" : "MAT", (unsigned)s_gps.failedChecksum());
}
static void update_speed() {
    if (!s_spd_lbl) return;
    int v = -1;
    if (s_has_fix && s_gps.speed.isValid()) { v = (int)(s_gps.speed.kmph() + 0.5); if (v < 3) v = 0; if (v > 999) v = 999; }
    if (v == s_spd_shown) return;
    s_spd_shown = v;
    char b[8]; if (v < 0) strcpy(b, "--"); else snprintf(b, sizeof(b), "%d", v);
    lv_label_set_text(s_spd_lbl, b);
}
static uint32_t s_last_ui = 0;

static void request_render() {
    s_rcx = s_cx; s_rcy = s_cy; s_rz = s_z; s_rstyle = s_style;
    s_gen = s_gen + 1; s_req = true; s_pending = true;
}
static void place_img() {
    double px = s_dcx - s_cx, py = s_dcy - s_cy;                           // lech giua bo dem dang hien va tam logic
    if (px > MARGIN) { s_cx = s_dcx - MARGIN; px = MARGIN; } else if (px < -MARGIN) { s_cx = s_dcx + MARGIN; px = -MARGIN; }
    if (py > MARGIN) { s_cy = s_dcy - MARGIN; py = MARGIN; } else if (py < -MARGIN) { s_cy = s_dcy + MARGIN; py = -MARGIN; }
    lv_obj_set_pos(s_img, (s_VW - s_BW) / 2 + (int)px, (s_VH - s_BH) / 2 + (int)py);
}
static void update_marker() {
    if (!s_marker) return;
    if (!s_has_fix) { lv_obj_add_flag(s_marker, LV_OBJ_FLAG_HIDDEN); return; }
    double gx, gy; ll2w(s_glat, s_glon, s_z, &gx, &gy);
    int sx = s_VW / 2 + (int)(gx - s_cx), sy = s_VH / 2 + (int)(gy - s_cy);
    if (sx < -10 || sy < -10 || sx > s_VW + 10 || sy > s_VH + 10) { lv_obj_add_flag(s_marker, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_clear_flag(s_marker, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_pos(s_marker, sx - 8, sy - 8);
}
static void update_scale() {
    double lat, lon; w2ll(s_cx, s_cy, s_z, &lat, &lon);
    double mpp = 40075016.686 * cos(lat * M_PI / 180.0) / world_size(s_z);          // met / pixel
    static const double NICE[] = {5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 50000, 100000, 200000, 500000, 1000000, 2000000, 5000000};
    double pick = NICE[0];
    for (unsigned i = 0; i < sizeof(NICE) / sizeof(NICE[0]); i++) { if (NICE[i] / mpp <= 90) pick = NICE[i]; }
    int px = (int)(pick / mpp); if (px < 8) px = 8;
    lv_obj_set_width(s_scale_bar, px);
    char b[16]; if (pick >= 1000) snprintf(b, sizeof(b), "%g km", pick / 1000.0); else snprintf(b, sizeof(b), "%g m", pick);
    lv_label_set_text(s_scale_lbl, b);
}
static void set_zoom(int nz) {
    nz = constrain(nz, ZMIN, ZMAX);
    if (nz == s_z) return;
    double f = pow(2.0, nz - s_z);
    s_cx *= f; s_cy *= f; s_z = nz;
    request_render();
}
static void center_on_gps() {
    if (!s_has_fix) return;
    ll2w(s_glat, s_glon, s_z, &s_cx, &s_cy);
    s_follow = true;
    request_render();
}
static void goto_ll(double lat, double lon, int z) {
    s_z = constrain(z, ZMIN, ZMAX);
    ll2w(lat, lon, s_z, &s_cx, &s_cy);
    s_follow = false; s_last_touch = millis();
    request_render();
}
static lv_obj_t* round_btn(lv_obj_t* parent, int x, int y, int w, int h, const char* txt, lv_event_cb_t cb) {
    lv_obj_t* b = lv_btn_create(parent);
    lv_obj_set_size(b, w, h); lv_obj_set_pos(b, x, y);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x000000), 0); lv_obj_set_style_bg_opa(b, LV_OPA_60, 0);
    lv_obj_set_style_shadow_width(b, 0, 0); lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, txt); lv_obj_set_style_text_color(l, lv_color_white(), 0); lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}
// ===================== TIM / DAN DUONG BANG TOA DO =====================
static lv_obj_t *s_dpin = nullptr, *s_nav_lbl = nullptr, *s_nline = nullptr, *s_np = nullptr, *s_np_lbl = nullptr;
static bool s_dest_on = false, s_nav_on = false; static double s_dlat = 0, s_dlon = 0;
static char s_np_txt[56] = "";
static lv_point_t s_nline_pts[2];
static float s_nav_spd = 0;
static double bearing_deg(double la1, double lo1, double la2, double lo2) {
    double p1 = la1 * M_PI / 180, p2 = la2 * M_PI / 180, dl = (lo2 - lo1) * M_PI / 180;
    double y = sin(dl) * cos(p2), x = cos(p1) * sin(p2) - sin(p1) * cos(p2) * cos(dl);
    double b = atan2(y, x) * 180 / M_PI; if (b < 0) b += 360; return b;
}
static bool parse_coord(const char* t, double* out) {          // "16.4857" hoac do*phut*giay "16*29*8.6"
    double v[3] = {0, 0, 0}; int n = 0; const char* p = t;
    while (n < 3 && *p) {
        char* e; v[n] = strtod(p, &e); if (e == p) return false; n++; p = e;
        if (*p == '*') p++; else break;
    }
    if (*p) return false;
    bool neg = (t[0] == '-');
    double a = fabs(v[0]) + fabs(v[1]) / 60.0 + fabs(v[2]) / 3600.0;
    if (n > 1 && (fabs(v[1]) >= 60 || fabs(v[2]) >= 60)) return false;
    *out = neg ? -a : a; return true;
}
static bool parse_ll(const char* s, double* lat, double* lon) {
    char t[40]; strncpy(t, s, sizeof(t) - 1); t[sizeof(t) - 1] = 0;
    for (char* p = t; *p; p++) if (*p == ',' || *p == ';') *p = ' ';
    char ta[24], tb[24]; if (sscanf(t, "%23s %23s", ta, tb) != 2) return false;
    double a, b; if (!parse_coord(ta, &a) || !parse_coord(tb, &b)) return false;
    if (fabs(a) > 90 && fabs(b) <= 90) { double x = a; a = b; b = x; }        // nhap nham thu tu lon,lat -> tu doi
    if (fabs(a) > 90 || fabs(b) > 180) return false;
    *lat = a; *lon = b; return true;
}
static void dest_save() {
    Preferences p; p.begin("map", false);
    p.putBool("don", s_dest_on); p.putFloat("dlat", (float)s_dlat); p.putFloat("dlon", (float)s_dlon); p.end();
}
static void update_dest() {
    if (!s_dpin) return;
    bool vis = false; int sx = 0, sy = 0;
    if (s_dest_on) {
        double gx, gy; ll2w(s_dlat, s_dlon, s_z, &gx, &gy);
        sx = s_VW / 2 + (int)(gx - s_cx); sy = s_VH / 2 + (int)(gy - s_cy);
        vis = !(sx < -10 || sy < -10 || sx > s_VW + 10 || sy > s_VH + 10);
    }
    if (vis) { lv_obj_clear_flag(s_dpin, LV_OBJ_FLAG_HIDDEN); lv_obj_set_pos(s_dpin, sx - 7, sy - 7); }
    else lv_obj_add_flag(s_dpin, LV_OBJ_FLAG_HIDDEN);
    if (s_nline) {
        if (s_dest_on && s_nav_on && s_has_fix) {
            double gx, gy; ll2w(s_glat, s_glon, s_z, &gx, &gy);
            int ax = s_VW / 2 + (int)(gx - s_cx), ay = s_VH / 2 + (int)(gy - s_cy);
            double dx = sx - ax, dy = sy - ay; double d = sqrt(dx * dx + dy * dy);
            if (d > 3000) { double k = 3000.0 / d; sx = ax + (int)(dx * k); sy = ay + (int)(dy * k); }   // gioi han toa do cuc xa
            s_nline_pts[0].x = ax; s_nline_pts[0].y = ay; s_nline_pts[1].x = sx; s_nline_pts[1].y = sy;
            lv_line_set_points(s_nline, s_nline_pts, 2);
            lv_obj_clear_flag(s_nline, LV_OBJ_FLAG_HIDDEN);
        } else lv_obj_add_flag(s_nline, LV_OBJ_FLAG_HIDDEN);
    }
}
static void nav_hud() {
    if (!s_nav_lbl) return;
    if (!(s_dest_on && s_nav_on)) { lv_obj_add_flag(s_nav_lbl, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_clear_flag(s_nav_lbl, LV_OBJ_FLAG_HIDDEN);
    char b[96];
    if (!s_has_fix) { lv_label_set_text(s_nav_lbl, "Dẫn đường: chờ GPS..."); return; }
    double d = hav_m(s_glat, s_glon, s_dlat, s_dlon), br = bearing_deg(s_glat, s_glon, s_dlat, s_dlon);
    if (d < 30) { lv_label_set_text(s_nav_lbl, "Đã đến nơi"); s_nav_on = false; return; }
    static const char* D8[] = {"B", "ĐB", "Đ", "ĐN", "N", "TN", "T", "TB"};
    const char* dir = D8[((int)((br + 22.5) / 45)) & 7];
    float spd = s_gps.speed.isValid() ? (float)s_gps.speed.kmph() : 0;
    s_nav_spd = s_nav_spd * 0.9f + spd * 0.1f;
    float v = s_nav_spd < 5 ? 40.0f : s_nav_spd;                                     // chua chay: gia dinh 40 km/h
    int eta = (int)(d / 1000.0 / v * 60.0 + 0.5);
    char ds[16]; if (d >= 1000) snprintf(ds, sizeof(ds), "%.1f km", d / 1000.0); else snprintf(ds, sizeof(ds), "%d m", (int)d);
    char turn[24] = "";
    if (spd > 5 && s_gps.course.isValid()) {
        double rel = br - s_gps.course.deg(); while (rel > 180) rel -= 360; while (rel < -180) rel += 360;
        if (fabs(rel) < 20) strcpy(turn, " | Đi thẳng");
        else if (fabs(rel) > 150) strcpy(turn, " | Quay đầu");
        else if (rel > 0) strcpy(turn, rel > 70 ? " | Rẽ phải" : " | Chếch phải");
        else strcpy(turn, rel < -70 ? " | Rẽ trái" : " | Chếch trái");
    }
    snprintf(b, sizeof(b), "%s | %d° %s | %d phút%s", ds, (int)br, dir, eta, turn);
    lv_label_set_text(s_nav_lbl, b);
}
// ===================== TOA DO YEU THICH (luu NVS "mapfav", toi da 20) =====================
#define MAX_FAV 20
static double s_fav[MAX_FAV][2]; static char s_favn[MAX_FAV][24]; static int s_nfav = 0;
static double s_pend_lat = 0, s_pend_lon = 0;          // toa do cho dat ten (nhap ten o man hinh ngang)
static bool s_want_name = false, s_open_fav_after = false;
static lv_obj_t *s_name_ov = nullptr, *s_name_ta = nullptr;
static lv_obj_t* s_favp = nullptr;
static void fav_load() {
    s_nfav = 0;
    Preferences p; p.begin("mapfav", true);
    int n = p.getInt("n", 0); if (n > MAX_FAV) n = MAX_FAV;
    for (int i = 0; i < n; i++) {
        char k[8]; snprintf(k, sizeof(k), "f%d", i);
        String v = p.getString(k, ""); double la, lo; char nm[24] = "";
        int got = sscanf(v.c_str(), "%lf,%lf|%23[^\n]", &la, &lo, nm);
        if (got >= 2) { s_fav[s_nfav][0] = la; s_fav[s_nfav][1] = lo; snprintf(s_favn[s_nfav], sizeof(s_favn[0]), "%s", got == 3 ? nm : ""); s_nfav++; }
    }
    p.end();
}
static void fav_save() {
    Preferences p; p.begin("mapfav", false);
    p.putInt("n", s_nfav);
    for (int i = 0; i < s_nfav; i++) { char k[8], v[64]; snprintf(k, sizeof(k), "f%d", i); snprintf(v, sizeof(v), "%.6f,%.6f|%s", s_fav[i][0], s_fav[i][1], s_favn[i]); p.putString(k, v); }
    p.end();
}
static int fav_add(double la, double lo, const char* name) {   // 1 = da them, 0 = da co (cap nhat ten), -1 = day
    fav_load();
    for (int i = 0; i < s_nfav; i++) if (fabs(s_fav[i][0] - la) < 1e-5 && fabs(s_fav[i][1] - lo) < 1e-5) {
        if (name && name[0]) { strncpy(s_favn[i], name, 23); s_favn[i][23] = 0; fav_save(); }
        return 0;
    }
    if (s_nfav >= MAX_FAV) return -1;
    s_fav[s_nfav][0] = la; s_fav[s_nfav][1] = lo; strncpy(s_favn[s_nfav], name ? name : "", 23); s_favn[s_nfav][23] = 0; s_nfav++;
    fav_save();
    return 1;
}
static void close_fav() { if (s_favp) { lv_obj_del_async(s_favp); s_favp = nullptr; } }
static void open_fav();
static void on_fav(lv_event_t* e) {
    int v = (int)(intptr_t)lv_event_get_user_data(e), i = v >> 2, k = v & 3;
    if (k == 3) { close_fav(); return; }
    if (i < 0 || i >= s_nfav) return;
    if (k == 2) {                                        // xoa
        for (int j = i; j < s_nfav - 1; j++) { s_fav[j][0] = s_fav[j + 1][0]; s_fav[j][1] = s_fav[j + 1][1]; strcpy(s_favn[j], s_favn[j + 1]); }
        s_nfav--; fav_save(); close_fav(); open_fav(); return;
    }
    s_dlat = s_fav[i][0]; s_dlon = s_fav[i][1]; s_dest_on = true; s_nav_on = (k == 1); s_nav_spd = 0; dest_save();
    close_fav();
    if (s_nav_on && s_has_fix) center_on_gps(); else goto_ll(s_dlat, s_dlon, 16);
    update_dest(); nav_hud();
}
static void open_fav() {
    if (s_favp) return;
    fav_load();
    s_favp = lv_obj_create(s_view);
    lv_obj_set_size(s_favp, s_VW, s_VH); lv_obj_set_pos(s_favp, 0, 0);
    lv_obj_set_style_bg_color(s_favp, lv_color_hex(0x1B1F2A), 0); lv_obj_set_style_bg_opa(s_favp, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_favp, 0, 0); lv_obj_set_style_radius(s_favp, 0, 0); lv_obj_set_style_pad_all(s_favp, 0, 0);
    lv_obj_clear_flag(s_favp, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* t = lv_label_create(s_favp);
    lv_label_set_text_fmt(t, "Tọa độ yêu thích (%d/%d)", s_nfav, MAX_FAV);
    lv_obj_set_style_text_font(t, &vi_font_14, 0); lv_obj_set_style_text_color(t, lv_color_white(), 0);
    lv_obj_set_pos(t, 8, 10);
    lv_obj_t* cb = lv_btn_create(s_favp);
    lv_obj_set_size(cb, 60, 28); lv_obj_set_pos(cb, s_VW - 64, 4);
    lv_obj_set_style_bg_color(cb, lv_color_hex(0x7A2323), 0); lv_obj_set_style_shadow_width(cb, 0, 0);
    lv_obj_t* cl = lv_label_create(cb); lv_label_set_text(cl, "Đóng"); lv_obj_set_style_text_font(cl, &vi_font_12, 0); lv_obj_center(cl);
    lv_obj_add_event_cb(cb, on_fav, LV_EVENT_CLICKED, (void*)(intptr_t)3);
    lv_obj_t* list = lv_obj_create(s_favp);
    lv_obj_set_size(list, s_VW - 8, s_VH - 42); lv_obj_set_pos(list, 4, 38);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(list, 0, 0); lv_obj_set_style_pad_all(list, 0, 0);
    lv_obj_set_style_pad_row(list, 4, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN); lv_obj_set_scroll_dir(list, LV_DIR_VER);
    if (s_nfav == 0) {
        lv_obj_t* l = lv_label_create(list);
        lv_label_set_text(l, "Chưa có tọa độ yêu thích.\n\nBấm \"Đến\", nhập tọa độ rồi bấm \"Lưu\" để đặt tên (để trống = lưu tâm bản đồ đang xem).");
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_width(l, lv_pct(100));
        lv_obj_set_style_text_font(l, &vi_font_12, 0); lv_obj_set_style_text_color(l, lv_color_hex(0x8B949E), 0);
    }
    for (int i = 0; i < s_nfav; i++) {
        lv_obj_t* row = lv_obj_create(list);
        lv_obj_set_size(row, lv_pct(100), 36);
        lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(row, 0, 0); lv_obj_set_style_pad_all(row, 0, 0);
        lv_obj_set_style_pad_column(row, 4, 0); lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        for (int k = 0; k < 3; k++) {
            lv_obj_t* b = lv_btn_create(row);
            lv_obj_set_height(b, 34); lv_obj_set_style_shadow_width(b, 0, 0);
            if (k == 0) { lv_obj_set_flex_grow(b, 1); lv_obj_set_style_bg_color(b, lv_color_hex(0x30363D), 0); }
            else if (k == 1) { lv_obj_set_width(b, 46); lv_obj_set_style_bg_color(b, lv_color_hex(0x0B6B2B), 0); }
            else { lv_obj_set_width(b, 34); lv_obj_set_style_bg_color(b, lv_color_hex(0x7A2323), 0); }
            lv_obj_t* l = lv_label_create(b);
            if (k == 0) { if (s_favn[i][0]) lv_label_set_text(l, s_favn[i]); else lv_label_set_text_fmt(l, "%.5f, %.5f", s_fav[i][0], s_fav[i][1]); }
            else lv_label_set_text(l, k == 1 ? "Dẫn" : "x");
            lv_obj_set_style_text_font(l, &vi_font_12, 0); lv_obj_center(l);
            lv_obj_add_event_cb(b, on_fav, LV_EVENT_CLICKED, (void*)(intptr_t)((i << 2) | k));
        }
    }
}

// ---- Nhap ten dia diem: ep man hinh NGANG (giong Cai dat > Mat khau web), ban phim toan man hinh ----
static void name_done(bool ok) {
    if (ok && s_name_ta) {
        char nm[24]; strncpy(nm, lv_textarea_get_text(s_name_ta), sizeof(nm) - 1); nm[sizeof(nm) - 1] = 0;
        int r = fav_add(s_pend_lat, s_pend_lon, nm);
        (void)r;
        s_open_fav_after = true;                         // xong -> mo danh sach yeu thich de thay ket qua
    }
    if (s_name_ta) lv_obj_add_flag(s_name_ta, LV_OBJ_FLAG_HIDDEN);      // tranh nhan them su kien phim truoc khi o nhap bi xoa
    lv_async_call([](void*) {                            // tra man hinh ve huong cu (co the dung lai giao dien app)
        // xoa o nhap NGAY TRONG viec nay (khong dung lv_obj_del_async: lenh async chay sau co the tro vao doi tuong da bi dung lai giao dien xoa -> crash)
        if (s_name_ov) { lv_obj_del(s_name_ov); s_name_ov = nullptr; s_name_ta = nullptr; }
        lv_obj_t* old = s_scr;
        autorotate_force_land(false);
        if (s_scr == old && s_open_fav_after) { s_open_fav_after = false; open_fav(); }
    }, NULL);
}
static void open_name() {
    s_want_name = false;
    if (s_name_ov || !s_view) return;
    s_name_ov = lv_obj_create(s_view);
    lv_obj_set_size(s_name_ov, s_VW, s_VH); lv_obj_set_pos(s_name_ov, 0, 0);
    lv_obj_set_style_bg_color(s_name_ov, lv_color_hex(0x1B1F2A), 0); lv_obj_set_style_bg_opa(s_name_ov, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_name_ov, 0, 0); lv_obj_set_style_radius(s_name_ov, 0, 0); lv_obj_set_style_pad_all(s_name_ov, 0, 0);
    lv_obj_clear_flag(s_name_ov, LV_OBJ_FLAG_SCROLLABLE);
    s_name_ta = lv_textarea_create(s_name_ov);
    lv_obj_set_size(s_name_ta, s_VW - 76, 36); lv_obj_set_pos(s_name_ta, 4, 4);
    lv_textarea_set_one_line(s_name_ta, true); lv_textarea_set_max_length(s_name_ta, 22);
    lv_textarea_set_placeholder_text(s_name_ta, "Tên địa điểm (không bắt buộc)");
    lv_obj_set_style_text_font(s_name_ta, &vi_font_14, 0);
    lv_obj_t* cb = lv_btn_create(s_name_ov);
    lv_obj_set_size(cb, 64, 36); lv_obj_set_pos(cb, s_VW - 68, 4);
    lv_obj_set_style_bg_color(cb, lv_color_hex(0x7A2323), 0); lv_obj_set_style_shadow_width(cb, 0, 0);
    lv_obj_t* cl = lv_label_create(cb); lv_label_set_text(cl, "Hủy"); lv_obj_set_style_text_font(cl, &vi_font_14, 0); lv_obj_center(cl);
    lv_obj_add_event_cb(cb, [](lv_event_t*) { name_done(false); }, LV_EVENT_CLICKED, NULL);
    lv_obj_t* kb = lv_keyboard_create(s_name_ov);
    lv_obj_set_size(kb, s_VW, s_VH - 44); lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_pad_all(kb, 2, 0); lv_obj_set_style_pad_column(kb, 2, LV_PART_MAIN); lv_obj_set_style_pad_row(kb, 3, LV_PART_MAIN);
    lv_keyboard_set_textarea(kb, s_name_ta);
    lv_btnmatrix_set_btn_ctrl_all(kb, (lv_btnmatrix_ctrl_t)(LV_BTNMATRIX_CTRL_NO_REPEAT | LV_BTNMATRIX_CTRL_CLICK_TRIG));   // 1 cham = 1 ky tu
    lv_obj_add_event_cb(s_name_ta, [](lv_event_t*) {     // chong doi phim: bo ky tu den trong 150 ms sau ky tu truoc
        static uint32_t last = 0; uint32_t n = lv_tick_get();
        bool dup = last && n - last < 200; last = n; if (dup) lv_textarea_set_insert_replace(s_name_ta, "");
    }, LV_EVENT_INSERT, NULL);
    lv_obj_add_event_cb(kb, [](lv_event_t* e) {
        lv_event_code_t c = lv_event_get_code(e);
        if (c == LV_EVENT_READY) name_done(true); else if (c == LV_EVENT_CANCEL) name_done(false);
    }, LV_EVENT_ALL, NULL);
}
static void start_name(void*) {                           // chay qua lv_async_call (khong dung lai giao dien trong luc dang xu ly phim)
    lv_obj_t* old = s_scr;
    autorotate_force_land(true);                          // dang doc -> doi sang ngang, dung lai Ban do, onEnter mo o nhap ten
    if (s_scr == old) open_name();                        // da ngang san
}
static void np_refresh() {
    if (!s_np_lbl) return;
    lv_label_set_text(s_np_lbl, s_np_txt[0] ? s_np_txt : "vd: 10.7769, 106.7009  hoặc  16 29 8.6 107 33 43.3");
}
static void close_np() { if (s_np) { lv_obj_del(s_np); s_np = nullptr; s_np_lbl = nullptr; } }
static void np_key(lv_event_t* e) {
    const char* k = (const char*)lv_event_get_user_data(e);
    size_t n = strlen(s_np_txt);
    if (!strcmp(k, "<")) { if (n) s_np_txt[n - 1] = 0; }
    else if (!strcmp(k, "C")) s_np_txt[0] = 0;
    else if (!strcmp(k, "x")) { close_np(); return; }
    else if (!strcmp(k, "Xóa")) { s_dest_on = false; s_nav_on = false; dest_save(); update_dest(); nav_hud(); close_np(); return; }
    else if (!strcmp(k, "Thích")) { close_np(); open_fav(); return; }
    else if (!strcmp(k, "Lưu")) {
        double la, lo;
        if (s_np_txt[0]) { if (!parse_ll(s_np_txt, &la, &lo)) { lv_label_set_text(s_np_lbl, "Tọa độ sai, không lưu được"); return; } }
        else w2ll(s_cx, s_cy, s_z, &la, &lo);                      // de trong: luu tam ban do dang xem
        fav_load();
        bool dup = false; for (int i = 0; i < s_nfav; i++) if (fabs(s_fav[i][0] - la) < 1e-5 && fabs(s_fav[i][1] - lo) < 1e-5) dup = true;
        if (!dup && s_nfav >= MAX_FAV) { char m[60]; snprintf(m, sizeof(m), "Danh sách yêu thích đã đầy (%d)", MAX_FAV); lv_label_set_text(s_np_lbl, m); return; }
        s_pend_lat = la; s_pend_lon = lo; s_want_name = true;
        close_np();
        lv_async_call(start_name, NULL);
        return;
    }
    else if (!strcmp(k, "Tìm") || !strcmp(k, "Dẫn")) {
        double la, lo;
        if (!parse_ll(s_np_txt, &la, &lo)) { lv_label_set_text(s_np_lbl, "Tọa độ sai! Nhập: vĩ độ, kinh độ (độ, hoặc độ phút giây)"); return; }
        s_dlat = la; s_dlon = lo; s_dest_on = true; s_nav_on = !strcmp(k, "Dẫn"); s_nav_spd = 0; dest_save();
        close_np();
        if (s_nav_on && s_has_fix) { center_on_gps(); }
        else goto_ll(la, lo, 16);
        update_dest(); nav_hud();
        return;
    }
    else if (n < sizeof(s_np_txt) - 2) { s_np_txt[n] = k[0]; s_np_txt[n + 1] = 0; }
    np_refresh();
}
static void open_np() {
    if (s_np) return;
    if (s_dest_on) snprintf(s_np_txt, sizeof(s_np_txt), "%.6f, %.6f", s_dlat, s_dlon);
    else s_np_txt[0] = 0;
    s_np = lv_obj_create(s_view);
    lv_obj_set_size(s_np, s_VW, s_VH); lv_obj_set_pos(s_np, 0, 0);
    lv_obj_set_style_bg_color(s_np, lv_color_hex(0x1B1F2A), 0); lv_obj_set_style_bg_opa(s_np, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_np, 0, 0); lv_obj_set_style_radius(s_np, 0, 0); lv_obj_set_style_pad_all(s_np, 0, 0);
    lv_obj_clear_flag(s_np, LV_OBJ_FLAG_SCROLLABLE);
    s_np_lbl = lv_label_create(s_np);
    lv_obj_set_style_text_font(s_np_lbl, &vi_font_14, 0); lv_obj_set_style_text_color(s_np_lbl, lv_color_white(), 0);
    lv_obj_set_style_bg_color(s_np_lbl, lv_color_black(), 0); lv_obj_set_style_bg_opa(s_np_lbl, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s_np_lbl, 4, 0);
    lv_label_set_long_mode(s_np_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s_np_lbl, s_VW - 8); lv_obj_set_pos(s_np_lbl, 4, 4);
    // moi phan tu: {nhan, du lieu, hang, so phan do rong}; moi hang chia deu chieu ngang theo trong so
    struct NpKey { const char* lbl; const char* val; int row; int w; };
    static const NpKey KEYS[] = {
        {"1", "1", 0, 1}, {"2", "2", 0, 1}, {"3", "3", 0, 1}, {"<", "<", 0, 1}, {"C", "C", 0, 1},
        {"4", "4", 1, 1}, {"5", "5", 1, 1}, {"6", "6", 1, 1}, {"-", "-", 1, 1}, {"*", "*", 1, 1},
        {"7", "7", 2, 1}, {"8", "8", 2, 1}, {"9", "9", 2, 1}, {".", ".", 2, 1}, {",", ",", 2, 1},
        {"0", "0", 3, 1}, {"Dấu cách", " ", 3, 2}, {"Lưu", "Lưu", 3, 1}, {"Thích", "Thích", 3, 1},
        {"Tìm", "Tìm", 4, 1}, {"Dẫn", "Dẫn", 4, 1}, {"Xóa", "Xóa", 4, 1}, {"Đóng", "x", 4, 1},
    };
    const int NK = sizeof(KEYS) / sizeof(KEYS[0]), rows = 5, top = 50, gap = 3;
    int bh = (s_VH - top - gap * (rows + 1)) / rows; if (bh > 40) bh = 40;
    for (int r = 0; r < rows; r++) {
        int tw = 0, nk = 0;
        for (int i = 0; i < NK; i++) if (KEYS[i].row == r) { tw += KEYS[i].w; nk++; }
        int unit = (s_VW - gap * (nk + 1)) / tw, x = gap;
        for (int i = 0; i < NK; i++) {
            if (KEYS[i].row != r) continue;
            int w = unit * KEYS[i].w + (KEYS[i].w > 1 ? 0 : 0);
            lv_obj_t* bt = lv_btn_create(s_np);
            lv_obj_set_size(bt, w, bh); lv_obj_set_pos(bt, x, top + gap + r * (bh + gap)); x += w + gap;
            lv_obj_set_style_radius(bt, 8, 0); lv_obj_set_style_shadow_width(bt, 0, 0);
            lv_obj_set_style_bg_color(bt, r == 4 ? lv_color_hex(0x1F6FEB) : lv_color_hex(0x3A4052), 0);
            if (!strcmp(KEYS[i].val, "x")) lv_obj_set_style_bg_color(bt, lv_color_hex(0x7A2323), 0);
            lv_obj_t* l = lv_label_create(bt);
            lv_obj_set_style_text_font(l, &vi_font_14, 0); lv_obj_set_style_text_color(l, lv_color_white(), 0);
            lv_label_set_text(l, KEYS[i].lbl); lv_obj_center(l);
            lv_obj_add_event_cb(bt, np_key, LV_EVENT_CLICKED, (void*)KEYS[i].val);
        }
    }
    np_refresh();
}
static void on_view(lv_event_t* e) {
    lv_event_code_t c = lv_event_get_code(e);
    lv_indev_t* in = lv_indev_get_act();
    if (c == LV_EVENT_PRESSED) {
        s_moved = false; s_press_ms = millis(); s_touching = true; s_last_touch = millis();
    } else if (c == LV_EVENT_PRESSING) {
        if (!in) return;
        lv_point_t v; lv_indev_get_vect(in, &v);
        if (v.x || v.y) {
            if (abs(v.x) + abs(v.y) > 1) s_moved = true;
            s_cx -= v.x; s_cy -= v.y; s_follow = false; s_last_touch = millis(); place_img(); update_marker(); update_dest();
        }
    } else if (c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) {
        uint32_t now = millis();
        s_touching = false; s_last_touch = now;
        if (c == LV_EVENT_RELEASED && !s_moved && now - s_press_ms < 350) {              // cham nhanh: 2 lan -> phong to tai diem cham
            if (now - s_last_tap < 450 && s_z < ZMAX && in) {
                lv_point_t p; lv_indev_get_point(in, &p);
                lv_area_t a; lv_obj_get_coords(s_view, &a);
                double dx = (p.x - a.x1) - s_VW / 2.0, dy = (p.y - a.y1) - s_VH / 2.0;
                s_cx = s_cx * 2 + dx; s_cy = s_cy * 2 + dy; s_z++; s_follow = false;
                request_render(); s_last_tap = 0; return;
            }
            s_last_tap = now;
        }
        if (fabs(s_dcx - s_cx) > 1 || fabs(s_dcy - s_cy) > 1) request_render();
    }
}
static void save_view() {
    double lat, lon; w2ll(s_cx, s_cy, s_z, &lat, &lon);
    Preferences p; p.begin("map", false);
    p.putFloat("lat", (float)lat); p.putFloat("lon", (float)lon); p.putInt("z", s_z); p.putInt("st", s_style);
    p.end();
}
static void close_list() { if (s_list) { lv_obj_del_async(s_list); s_list = nullptr; } }
static void close_dlp() { if (s_dlp) { lv_obj_del_async(s_dlp); s_dlp = nullptr; } }
static void mbox(const char* title, const char* msg) {
    static const char* btns[] = { "OK", "" };
    lv_obj_t* mb = lv_msgbox_create(NULL, title, msg, btns, false);
    lv_obj_set_width(mb, s_VW - 30);
    lv_obj_add_event_cb(mb, [](lv_event_t* e) { lv_msgbox_close_async(lv_event_get_current_target(e)); }, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_center(mb);
}
static int s_del_pending = -1;
static void del_confirm_cb(lv_event_t* e) {
    lv_obj_t* mb = lv_event_get_current_target(e);
    uint16_t id = lv_msgbox_get_active_btn(mb);
    lv_msgbox_close_async(mb);
    if (id == 0 && !dl.active && s_del_pending >= 0) dl_begin(s_del_pending, true);
}
static void on_dl(lv_event_t* e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    close_dlp();
    if (i == 999) { s_dl_cancel = true; return; }
    if (!s_sd_ok || dl.active) return;
    if (i >= 100) {                                           // xoa ban do cua 1 thanh pho (hoi lai truoc)
        s_del_pending = i - 100;
        static char msg[160];
        snprintf(msg, sizeof(msg), "Xóa bản đồ %s trên thẻ?\nÔ nằm chung vùng với tỉnh lân cận cũng bị xóa.", DLC[s_del_pending].name);
        static const char* btns[] = { "Xóa", "Hủy", "" };
        lv_obj_t* mb = lv_msgbox_create(NULL, "Xóa bản đồ", msg, btns, false);
        lv_obj_set_width(mb, s_VW - 30);
        lv_obj_add_event_cb(mb, del_confirm_cb, LV_EVENT_VALUE_CHANGED, nullptr);
        lv_obj_center(mb);
        return;
    }
    if (!WifiMgr::isConnected()) { mbox("Chưa có WiFi", "Hãy kết nối WiFi rồi tải lại."); return; }
    uint64_t used = used_bytes(), est = (uint64_t)dl_count(i) * avg_tile();
    if (used + est > MAP_CAP) {
        static char msg[200];
        snprintf(msg, sizeof(msg), "Đã dùng %.2f / 5 GB, thành phố này cần thêm ~%u MB.\nHãy xóa bản đồ cũ để tải thêm.", used / 1073741824.0, (unsigned)(est >> 20));
        mbox("Bản đồ đã đầy", msg);
        return;
    }
    dl_begin(i, false);
}
static void open_dl() {
    if (s_dlp) { close_dlp(); return; }
    s_dlp = lv_obj_create(s_view);
    lv_obj_set_size(s_dlp, s_VW - 70, s_VH - 16); lv_obj_set_pos(s_dlp, 8, 8);
    lv_obj_set_style_bg_color(s_dlp, lv_color_hex(0x161B22), 0); lv_obj_set_style_bg_opa(s_dlp, LV_OPA_90, 0);
    lv_obj_set_style_radius(s_dlp, 10, 0); lv_obj_set_style_pad_all(s_dlp, 4, 0); lv_obj_set_style_pad_row(s_dlp, 4, 0);
    lv_obj_set_flex_flow(s_dlp, LV_FLEX_FLOW_COLUMN);
    lv_obj_t* t = lv_label_create(s_dlp);
    lv_obj_set_width(t, lv_pct(100)); lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(t, lv_color_white(), 0);
    if (!s_sd_ok) { lv_label_set_text(t, "Không có thẻ nhớ: không thể tải"); return; }
    { char b[96]; snprintf(b, sizeof(b), "Bản đồ trên thẻ: %.2f / 5 GB (z10–z17)", used_bytes() / 1073741824.0); lv_label_set_text(t, b); }
    if (dl.active) {
        lv_obj_t* bt = lv_btn_create(s_dlp);
        lv_obj_set_width(bt, lv_pct(100)); lv_obj_set_height(bt, 32);
        lv_obj_set_style_bg_color(bt, lv_color_hex(0xDA3633), 0);
        lv_obj_t* l = lv_label_create(bt); lv_label_set_text(l, "Dừng"); lv_obj_center(l);
        lv_obj_add_event_cb(bt, on_dl, LV_EVENT_CLICKED, (void*)(intptr_t)999);
    }
    const uint32_t avg = avg_tile();
    for (int i = 0; i < NDL; i++) {
        char b[72];
        if (s_done[i]) snprintf(b, sizeof(b), "Xóa  %s  (%u MB)", DLC[i].name, (unsigned)(s_dbytes[i] >> 20));
        else snprintf(b, sizeof(b), "Tải  %s  (~%u MB)", DLC[i].name, (unsigned)(((uint64_t)dl_count(i) * avg) >> 20));
        lv_obj_t* bt = lv_btn_create(s_dlp);
        lv_obj_set_width(bt, lv_pct(100)); lv_obj_set_height(bt, 30);
        lv_obj_set_style_bg_color(bt, s_done[i] ? lv_color_hex(0x9E2A2B) : lv_color_hex(0x1F6FEB), 0);
        lv_obj_t* l = lv_label_create(bt);
        lv_obj_set_style_text_font(l, &vi_font_12, 0);
        lv_label_set_text(l, b); lv_obj_center(l);
        lv_obj_add_event_cb(bt, on_dl, LV_EVENT_CLICKED, (void*)(intptr_t)(s_done[i] ? 100 + i : i));
    }
}
static void on_city(lv_event_t* e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    close_list();
    if (i < 0) { center_on_gps(); return; }
    if (i < NCITY) goto_ll(CITIES[i].lat, CITIES[i].lon, 13);
}
static void open_list() {
    if (s_list) { close_list(); return; }
    s_list = lv_obj_create(s_view);
    lv_obj_set_size(s_list, s_VW - 70, s_VH - 16); lv_obj_set_pos(s_list, 8, 8);
    lv_obj_set_style_bg_color(s_list, lv_color_hex(0x161B22), 0); lv_obj_set_style_bg_opa(s_list, LV_OPA_90, 0);
    lv_obj_set_style_radius(s_list, 10, 0); lv_obj_set_style_pad_all(s_list, 4, 0);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);
    for (int i = -1; i < NCITY; i++) {
        lv_obj_t* b = lv_btn_create(s_list);
        lv_obj_set_width(b, lv_pct(100)); lv_obj_set_height(b, 32);
        lv_obj_set_style_bg_color(b, i < 0 ? lv_color_hex(0x1F6FEB) : lv_color_hex(0x30363D), 0);
        lv_obj_t* l = lv_label_create(b);
        lv_label_set_text(l, i < 0 ? LV_SYMBOL_GPS "  Vị trí của tôi" : CITIES[i].name);
        lv_obj_center(l);
        lv_obj_add_event_cb(b, on_city, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
}

void MapApp::onCreate() {}
void MapApp::onDestroy() {}

void MapApp::onEnter() {
    static bool tls_hooked = false;
    if (!tls_hooked) { mbedtls_platform_set_calloc_free(tls_calloc, tls_free); tls_hooked = true; }   // TLS (HTTPS) cap phat trong PSRAM
    const int W = screen_w(), H = screen_h();
    s_VW = W; s_VH = H - 24;
    s_BW = W + 2 * MARGIN; s_BH = s_VH + 2 * MARGIN;
    for (int i = 0; i < NCACHE; i++) s_cache[i].data = nullptr;
    s_buf[0] = (uint16_t*)heap_caps_malloc((size_t)s_BW * s_BH * 2, MALLOC_CAP_SPIRAM);
    s_buf[1] = (uint16_t*)heap_caps_malloc((size_t)s_BW * s_BH * 2, MALLOC_CAP_SPIRAM);
    if (!s_jpeg) { void* mem = heap_caps_malloc(sizeof(JPEGDEC), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); if (mem) s_jpeg = new (mem) JPEGDEC(); }
    s_sd_ok = sd_mount(); s_dlp = nullptr; idx_load();
    s_tls = false; s_why[0] = 0; s_front = 0; s_ready = false; s_req = false; s_pending = false; s_has_fix = false; s_fb9600 = false; s_list = nullptr;

    double lat = 10.7769, lon = 106.7009; s_z = 15; s_style = 0;
    { Preferences p; p.begin("map", true); lat = p.getFloat("lat", (float)lat); lon = p.getFloat("lon", (float)lon); s_z = constrain(p.getInt("z", 15), ZMIN, ZMAX); s_style = p.getInt("st", 0) ? 1 : 0; p.end(); }
    ll2w(lat, lon, s_z, &s_cx, &s_cy);
    s_dcx = s_cx; s_dcy = s_cy; s_dz = s_z; s_dstyle = s_style; s_follow = true;

    s_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_scr, lv_color_hex(0x1B1F2A), 0);
    lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(s_scr);

    s_view = lv_obj_create(s_scr);
    lv_obj_set_size(s_view, s_VW, s_VH); lv_obj_set_pos(s_view, 0, 24);
    lv_obj_set_style_bg_color(s_view, lv_color_hex(0x2A2E3A), 0);
    lv_obj_set_style_border_width(s_view, 0, 0); lv_obj_set_style_radius(s_view, 0, 0); lv_obj_set_style_pad_all(s_view, 0, 0);
    lv_obj_clear_flag(s_view, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_view, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_view, on_view, LV_EVENT_ALL, NULL);

    if (s_buf[0] && s_buf[1]) {
        for (int i = 0, n = s_BW * s_BH; i < n; i++) s_buf[0][i] = 0x2965;
        memset(&s_dsc, 0, sizeof(s_dsc));
        s_dsc.header.always_zero = 0; s_dsc.header.w = s_BW; s_dsc.header.h = s_BH; s_dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
        s_dsc.data_size = (uint32_t)s_BW * s_BH * 2; s_dsc.data = (const uint8_t*)s_buf[0];
        s_img = lv_img_create(s_view);
        lv_img_set_src(s_img, &s_dsc);
        lv_obj_clear_flag(s_img, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(s_img, LV_OBJ_FLAG_EVENT_BUBBLE);
        place_img();
    } else s_img = nullptr;

    s_marker = lv_obj_create(s_view);                                      // cham xanh = vi tri GPS
    lv_obj_set_size(s_marker, 16, 16);
    lv_obj_set_style_radius(s_marker, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_marker, lv_color_hex(0x1F6FEB), 0); lv_obj_set_style_bg_opa(s_marker, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_marker, lv_color_white(), 0); lv_obj_set_style_border_width(s_marker, 3, 0);
    lv_obj_clear_flag(s_marker, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_add_flag(s_marker, LV_OBJ_FLAG_HIDDEN);

    { Preferences p; p.begin("map", true); s_dest_on = p.getBool("don", false); s_dlat = p.getFloat("dlat", 0); s_dlon = p.getFloat("dlon", 0); p.end(); }
    s_nav_on = false; s_np = nullptr;
    s_nline = lv_line_create(s_view);                                      // duong thang tu vi tri toi diem den
    lv_obj_set_style_line_color(s_nline, lv_color_hex(0xFF8A00), 0); lv_obj_set_style_line_width(s_nline, 3, 0);
    lv_obj_clear_flag(s_nline, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_add_flag(s_nline, LV_OBJ_FLAG_HIDDEN);
    s_dpin = lv_obj_create(s_view);                                        // cham do = diem den
    lv_obj_set_size(s_dpin, 14, 14);
    lv_obj_set_style_radius(s_dpin, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_dpin, lv_color_hex(0xE02020), 0); lv_obj_set_style_bg_opa(s_dpin, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_dpin, lv_color_white(), 0); lv_obj_set_style_border_width(s_dpin, 3, 0);
    lv_obj_clear_flag(s_dpin, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_add_flag(s_dpin, LV_OBJ_FLAG_HIDDEN);
    s_nav_lbl = lv_label_create(s_view);
    lv_obj_set_style_text_font(s_nav_lbl, &vi_font_12, 0); lv_obj_set_style_text_color(s_nav_lbl, lv_color_white(), 0);
    lv_obj_set_style_bg_color(s_nav_lbl, lv_color_hex(0x0B6B2B), 0); lv_obj_set_style_bg_opa(s_nav_lbl, LV_OPA_80, 0);
    lv_obj_set_style_pad_all(s_nav_lbl, 3, 0);
    lv_label_set_long_mode(s_nav_lbl, LV_LABEL_LONG_WRAP); lv_obj_set_width(s_nav_lbl, s_VW - 56 - 72);
    lv_obj_set_pos(s_nav_lbl, 72, 4); lv_obj_add_flag(s_nav_lbl, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_nav_lbl, LV_OBJ_FLAG_CLICKABLE);
    round_btn(s_view, 4, 4, 64, 28, LV_SYMBOL_LEFT " Back", [](lv_event_t*) { lv_async_call([](void*) { closeApp(); }, NULL); });
    round_btn(s_view, 4, 36, 64, 28, LV_SYMBOL_RIGHT " Đến", [](lv_event_t*) { s_last_touch = millis(); open_np(); });
    const int bx = s_VW - 44;
    round_btn(s_view, bx, 4, 40, 32, LV_SYMBOL_IMAGE, [](lv_event_t*) { s_style = 1 - s_style; request_render(); });
    round_btn(s_view, bx, 39, 40, 32, LV_SYMBOL_PLUS, [](lv_event_t*) { set_zoom(s_z + 1); });
    round_btn(s_view, bx, 74, 40, 32, LV_SYMBOL_MINUS, [](lv_event_t*) { set_zoom(s_z - 1); });
    s_btn_gps = round_btn(s_view, bx, 109, 40, 32, LV_SYMBOL_GPS, [](lv_event_t*) { s_last_touch = millis(); center_on_gps(); });
    s_gps_btn_on = false;
    round_btn(s_view, bx, 144, 40, 32, LV_SYMBOL_LIST, [](lv_event_t*) { if (s_dlp) close_dlp(); open_list(); });
    round_btn(s_view, bx, 179, 40, 32, LV_SYMBOL_DOWNLOAD, [](lv_event_t*) { if (s_list) close_list(); open_dl(); });

    s_scale_bar = lv_obj_create(s_view);                                   // thuoc ty le
    lv_obj_set_size(s_scale_bar, 40, 5); lv_obj_set_pos(s_scale_bar, 6, s_VH - 52);
    lv_obj_set_style_bg_color(s_scale_bar, lv_color_white(), 0); lv_obj_set_style_bg_opa(s_scale_bar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_scale_bar, lv_color_black(), 0); lv_obj_set_style_border_width(s_scale_bar, 1, 0);
    lv_obj_set_style_radius(s_scale_bar, 0, 0); lv_obj_set_style_pad_all(s_scale_bar, 0, 0);
    lv_obj_clear_flag(s_scale_bar, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    s_scale_lbl = lv_label_create(s_view);
    lv_obj_set_style_text_font(s_scale_lbl, &vi_font_10, 0);
    lv_obj_set_style_text_color(s_scale_lbl, lv_color_white(), 0);
    lv_obj_set_style_bg_color(s_scale_lbl, lv_color_black(), 0); lv_obj_set_style_bg_opa(s_scale_lbl, LV_OPA_50, 0);
    lv_obj_set_pos(s_scale_lbl, 6, s_VH - 66);
    lv_label_set_text(s_scale_lbl, "");
    s_spd_ring = lv_obj_create(s_view);                                    // vong toc do (kieu bien bao gioi han toc do)
    lv_obj_set_size(s_spd_ring, 38, 38); lv_obj_set_pos(s_spd_ring, 4, s_VH - 106);
    lv_obj_set_style_radius(s_spd_ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_spd_ring, lv_color_white(), 0); lv_obj_set_style_bg_opa(s_spd_ring, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_spd_ring, lv_color_hex(0xD81E1E), 0); lv_obj_set_style_border_width(s_spd_ring, 4, 0);
    lv_obj_set_style_pad_all(s_spd_ring, 0, 0);
    lv_obj_clear_flag(s_spd_ring, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    s_spd_lbl = lv_label_create(s_spd_ring);
    lv_obj_set_style_text_font(s_spd_lbl, &vi_font_14, 0); lv_obj_set_style_text_color(s_spd_lbl, lv_color_black(), 0);
    lv_label_set_text(s_spd_lbl, "--"); lv_obj_center(s_spd_lbl); s_spd_shown = -2;

    s_info = lv_label_create(s_view);
    lv_obj_set_style_text_font(s_info, &vi_font_10, 0);
    lv_obj_set_style_text_color(s_info, lv_color_white(), 0);
    lv_obj_set_style_bg_color(s_info, lv_color_hex(0x000000), 0); lv_obj_set_style_bg_opa(s_info, LV_OPA_60, 0);
    lv_obj_set_style_pad_all(s_info, 3, 0);
    lv_label_set_long_mode(s_info, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s_info, s_VW - 8);
    lv_obj_align(s_info, LV_ALIGN_BOTTOM_LEFT, 4, -4);
    lv_obj_set_style_max_height(s_info, 48, 0);
    lv_label_set_text(s_info, "© Esri | Đang tải bản đồ...");
    update_scale();

    // GPS: doc UART nhu app La ban
    s_t_enter = millis();
    { Preferences p; p.begin("gps", true); s_tot = s_tot_saved = 0; p.end(); s_pl_ok = false; s_tot_t = millis(); s_eval_t = 0; }
    gpslog_session(true);
    if (g_settings.gps_enabled) gps_open();

    if (s_buf[0] && s_buf[1] && s_jpeg) {
        s_run = true; s_task_done = false;
        static PsTask s_map_pt;                              // het RAM trong -> stack task dat trong PSRAM (task chi doc/ghi SD + mang, khong ghi flash)
        if (!task_create_any(s_map_pt, map_task, "maptile", 12288, NULL, 2, 0)) { s_run = false; s_task_done = true; lv_label_set_text(s_info, "Hết bộ nhớ (task)"); }
        else request_render();
    } else lv_label_set_text(s_info, "Hết bộ nhớ cho bản đồ");
    if (s_want_name) open_name();                                           // vua doi sang ngang de nhap ten yeu thich
    else if (s_open_fav_after) { s_open_fav_after = false; open_fav(); }    // vua tra ve huong cu sau khi luu
}

void MapApp::onUpdate() {
    if (!s_scr) return;
    // GPS
    while (Serial2.available()) s_gps.encode((char)Serial2.read());
    if (g_settings.gps_enabled) { gps_link_step(); gps_adapt(); gps_stats(); gpslog_feed(s_gps); }
    bool fix = g_settings.gps_enabled && s_gps.location.isValid() && s_gps.location.age() < 3000;
    bool first = fix && !s_has_fix;
    s_has_fix = fix;
    if (fix) { s_glat = s_gps.location.lat(); s_glon = s_gps.location.lng(); }
    // Tu dong bam theo vi tri khi dang di chuyen (khong lam khi nguoi dung dang keo ban do); roi tay > 20 s thi tu bam lai
    if (fix && !s_follow && !s_touching && millis() - s_last_touch > AUTO_FOLLOW_MS) s_follow = true;
    if (fix && s_follow && !s_touching) {
        double gx, gy; ll2w(s_glat, s_glon, s_z, &gx, &gy);
        s_cx = gx; s_cy = gy;
        if (fabs(s_dcx - s_cx) <= MARGIN - 8 && fabs(s_dcy - s_cy) <= MARGIN - 8 && s_dz == s_z) place_img();   // dich anh theo vi tri (muot)
        if (!s_pending && (s_dz != s_z || fabs(s_dcx - s_cx) > 40 || fabs(s_dcy - s_cy) > 40)) request_render();      // ve lai bo dem khi lech xa
        update_marker(); update_dest();
    }
    // doi bo dem moi khi task ve xong
    if (s_ready && s_img) {
        int idx = s_done_idx;
        s_front = idx; s_dcx = s_done_cx; s_dcy = s_done_cy; s_dz = s_done_z; s_dstyle = s_done_style;
        s_dsc.data = (const uint8_t*)s_buf[idx];
        lv_img_set_src(s_img, &s_dsc);
        s_pending = (s_rz != s_dz || s_rstyle != s_dstyle || s_req);
        s_ready = false;
        place_img(); lv_obj_invalidate(s_img);
    }
    if (millis() - s_last_ui < 300) return;
    s_last_ui = millis();
    update_marker(); update_dest(); nav_hud();
    update_scale();
    update_speed();
    if (s_btn_gps && s_gps_btn_on != s_follow) {            // nut GPS sang xanh khi dang bam theo vi tri
        s_gps_btn_on = s_follow;
        lv_obj_set_style_bg_color(s_btn_gps, s_follow ? lv_color_hex(0x1F6FEB) : lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(s_btn_gps, s_follow ? LV_OPA_COVER : LV_OPA_60, 0);
    }
    double lat, lon; w2ll(s_cx, s_cy, s_z, &lat, &lon);
    char b[120];
    if (dl.active && !s_pending) {
        unsigned pct = dl.total ? (unsigned)((uint64_t)dl.done * 100 / dl.total) : 0;
        if (dl.del) snprintf(b, sizeof(b), "Xóa %s z%d | %u/%u (%u%%)", DLC[dl.c].name, dl.z, (unsigned)dl.done, (unsigned)dl.total, pct);
        else snprintf(b, sizeof(b), "Tải %s z%d | %u/%u (%u%%) | mới %u, lỗi %u | %.2f/5 GB", DLC[dl.c].name, dl.z, (unsigned)dl.done, (unsigned)dl.total, pct, (unsigned)dl.ok, (unsigned)dl.fail, (used_bytes() + dl.bytes) / 1073741824.0);
    } else if (!dl.active && dl.total && dl.done && !s_pending) {
        if (dl.del) snprintf(b, sizeof(b), "%s %s: %u ô", dl.stop_msg[0] ? dl.stop_msg : "Đã xóa", DLC[dl.c].name, (unsigned)dl.ok);
        else snprintf(b, sizeof(b), "%s: %s %u/%u ô (mới %u, lỗi %u)", dl.stop_msg[0] ? dl.stop_msg : "Tải xong", DLC[dl.c].name, (unsigned)dl.done, (unsigned)dl.total, (unsigned)dl.ok, (unsigned)dl.fail);
    } else if (s_pending && s_total > 0) snprintf(b, sizeof(b), "© Esri | z%d | Đang tải %d/%d%s%s", s_z, s_prog, s_total, s_fail ? " | " : "", s_fail ? s_err : "");
    else if (s_fail) snprintf(b, sizeof(b), "© Esri | z%d | Lỗi: %s", s_z, s_err[0] ? s_err : "không tải được ô");
    else { char g[40]; gps_status_text(g, sizeof(g)); snprintf(b, sizeof(b), "© Esri | z%d | %s", s_z, g); }
    lv_label_set_text(s_info, b);
}

void MapApp::onExit() {
    s_dl_cancel = true; dl.active = false; dl.total = dl.done = 0;
    s_run = false;
    uint32_t t0 = millis();
    while (!s_task_done && millis() - t0 < 15000) delay(10);
    tot_save(true);
    gpslog_stop(); gpslog_session(false);
    if (g_settings.gps_enabled) gps_set_rate(1);          // tra ve 1 Hz nhu app GPS (giu module chay nen)
    if (s_scr) save_view();
    if (s_scr) { lv_obj_del(s_scr); s_scr = nullptr; }
    s_view = s_img = s_info = s_marker = s_scale_bar = s_scale_lbl = s_list = s_dlp = s_btn_gps = s_spd_ring = s_spd_lbl = nullptr;
    s_dpin = s_nav_lbl = s_nline = s_np = s_np_lbl = s_favp = s_name_ov = s_name_ta = nullptr;
    if (s_buf[0]) { free(s_buf[0]); s_buf[0] = nullptr; }
    if (s_buf[1]) { free(s_buf[1]); s_buf[1] = nullptr; }
    for (int i = 0; i < NCACHE; i++) { if (s_cache[i].data) { free(s_cache[i].data); s_cache[i].data = nullptr; } }
    cl_drop();
}
