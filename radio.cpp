#include "task_util.h"
#include <esp_heap_caps.h>
#include "display.h"
#include "radio.h"
#include "sd_card.h"
#include "audio_manager.h"
#include "codec.h"
#include "wifi_manager.h"
#include <WiFiClientSecure.h>
#include <mbedtls/platform.h>
#define MINIMP3_ONLY_MP3
#include "minimp3.h"          // chi khai bao; phan cai dat nam trong pcmfile.cpp
#include "vi_font.h"

RadioApp radioApp;

// ---------------- Danh sach dai ----------------
#define MAX_ST 40
struct Station { char name[40]; char url[168]; };
static Station* s_st = nullptr;     // cap phat trong PSRAM (40 x 208 B)
static int     s_stn = 0;
static int     s_sel = 0;           // dai dang chon / dang phat
static bool    s_loaded = false;

// TLS (https) cap phat trong PSRAM vi RAM trong khong du cho 2 bo dem 16 KB
static void* tls_calloc(size_t n, size_t sz) {
    void* p = heap_caps_calloc(n, sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_calloc(n, sz, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    return p;
}
static void tls_free(void* p) { heap_caps_free(p); }

// Cat chuoi UTF-8 khong cat giua ky tu
static void utf8_copy(char* dst, size_t n, const char* src) {
    size_t i = 0, last = 0;
    while (src[i] && i + 1 < n) {
        size_t l = 1; unsigned char c = (unsigned char)src[i];
        if (c >= 0xF0) l = 4; else if (c >= 0xE0) l = 3; else if (c >= 0xC0) l = 2;
        if (i + l >= n) break;
        for (size_t k = 0; k < l && src[i + k]; k++) dst[i + k] = src[i + k];
        i += l; last = i;
    }
    dst[last] = 0;
}
static void st_add(const char* n, const char* u) {
    if (!s_st || s_stn >= MAX_ST || !n[0] || strncmp(u, "http", 4)) return;
    utf8_copy(s_st[s_stn].name, sizeof(s_st[0].name), n);
    strlcpy(s_st[s_stn].url, u, sizeof(s_st[0].url));
    s_stn++;
}
static void st_save() {                 // ghi danh sach vao the SD (/radio.txt)
    if (!sd_mount()) return;
    SD_MMC.remove("/radio.txt");
    File f = SD_MMC.open("/radio.txt", FILE_WRITE);
    if (!f) return;
    for (int i = 0; i < s_stn; i++) { f.print(s_st[i].name); f.print('|'); f.println(s_st[i].url); }
    f.close();
}
static void st_load() {
    if (!s_st) s_st = (Station*)heap_caps_calloc(MAX_ST, sizeof(Station), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_stn = 0; s_loaded = true;
    if (!s_st) return;
    if (sd_mount() && SD_MMC.exists("/radio.txt")) {
        File f = SD_MMC.open("/radio.txt");
        while (f && f.available() && s_stn < MAX_ST) {
            String l = f.readStringUntil('\n'); l.trim();
            int p = l.indexOf('|');
            if (p <= 0 || l[0] == '#') continue;
            String n = l.substring(0, p), u = l.substring(p + 1); n.trim(); u.trim();
            st_add(n.c_str(), u.c_str());
        }
        if (f) f.close();
    }
    if (s_stn == 0) {   // mac dinh: cac luong MP3 pho bien (chua kiem tra tren thiet bi; sua qua /radio.txt neu dai doi dia chi)
        st_add("SomaFM Groove Salad", "http://ice1.somafm.com/groovesalad-128-mp3");
        st_add("SomaFM Secret Agent", "http://ice1.somafm.com/secretagent-128-mp3");
        st_add("SomaFM Defcon",       "http://ice1.somafm.com/defcon-128-mp3");
        st_add("Radio Paradise",      "http://stream.radioparadise.com/mp3-128");
        st_add("Radio Paradise Mellow","http://stream.radioparadise.com/mellow-128");
    }
    if (s_sel >= s_stn) s_sel = 0;
}

// ---- API cho trang web (them / xoa dai) ----
int radio_station_count() { if (!s_loaded) st_load(); return s_stn; }
const char* radio_station_name(int i) { if (!s_loaded) st_load(); return (i >= 0 && i < s_stn) ? s_st[i].name : ""; }
const char* radio_station_url(int i)  { if (!s_loaded) st_load(); return (i >= 0 && i < s_stn) ? s_st[i].url : ""; }
bool radio_station_add(const char* name, const char* url, const char** err) {
    if (!s_loaded) st_load();
    if (!s_st) { *err = "Het bo nho"; return false; }
    if (!name[0] || strchr(name, '|') || strchr(name, '\n') || strchr(name, '\r')) { *err = "Ten dai khong hop le"; return false; }
    if (strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) { *err = "URL phai bat dau bang http:// hoac https://"; return false; }
    if (strlen(url) >= sizeof(s_st[0].url)) { *err = "URL qua dai (toi da 167 ky tu)"; return false; }
    if (strchr(url, '\n') || strchr(url, '\r') || strchr(url, '|')) { *err = "URL khong hop le"; return false; }
    if (!sd_mount()) { *err = "Can the nho de luu danh sach dai"; return false; }
    for (int i = 0; i < s_stn; i++) if (!strcmp(s_st[i].url, url)) { *err = "Dai nay da co trong danh sach"; return false; }
    if (s_stn >= MAX_ST) { *err = "Danh sach da day (toi da 40 dai)"; return false; }
    st_add(name, url); st_save();
    return true;
}
bool radio_station_remove(int i) {
    if (!s_loaded) st_load();
    if (i < 0 || i >= s_stn) return false;
    for (int k = i; k + 1 < s_stn; k++) s_st[k] = s_st[k + 1];
    s_stn--;
    if (s_sel >= s_stn) s_sel = 0;
    st_save();
    return true;
}

// ---------------- Dong phat (task) ----------------
enum { R_IDLE = 0, R_CONN, R_BUF, R_PLAY, R_ERR };
static volatile int  s_state = R_IDLE;
static volatile bool s_run = false, s_task_done = true;
static volatile int  s_kbps = 0, s_hz = 0;
static char          s_err[40] = "";
static char          s_url[168];
static bool          s_muted = false;

static void set_err(const char* m) { strlcpy(s_err, m, sizeof(s_err)); s_state = R_ERR; }

static bool split_url(const String& u, bool& tls, String& host, uint16_t& port, String& path) {
    int p = u.indexOf("://"); if (p < 0) return false;
    tls = u.startsWith("https");
    int hs = p + 3, pe = u.indexOf('/', hs);
    String hp = pe < 0 ? u.substring(hs) : u.substring(hs, pe);
    path = pe < 0 ? "/" : u.substring(pe);
    int c = hp.indexOf(':');
    if (c >= 0) { host = hp.substring(0, c); port = (uint16_t)hp.substring(c + 1).toInt(); }
    else { host = hp; port = tls ? 443 : 80; }
    return host.length() > 0;
}

static String read_line(WiFiClient* c, uint32_t to_ms) {
    String s; uint32_t t0 = millis();
    while (s_run && millis() - t0 < to_ms) {
        if (c->available()) { char ch = (char)c->read(); if (ch == '\n') return s; if (ch != '\r') s += ch; }
        else if (!c->connected()) break; else delay(5);
    }
    return s;
}

static void radio_task(void*) {
    static const int IBUF = 65536;                // ~4 giay o 128 kbps, trong PSRAM: chiu duoc mang giat
    mp3dec_t* dec = (mp3dec_t*)malloc(sizeof(mp3dec_t));
    uint8_t*  ib  = (uint8_t*)heap_caps_malloc(IBUF, MALLOC_CAP_SPIRAM);
    if (!ib) ib = (uint8_t*)malloc(IBUF);
    int16_t*  pcm = (int16_t*)heap_caps_malloc(MINIMP3_MAX_SAMPLES_PER_FRAME * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pcm) pcm = (int16_t*)malloc(MINIMP3_MAX_SAMPLES_PER_FRAME * sizeof(int16_t));
    WiFiClient* cl = nullptr; WiFiClientSecure* scl = nullptr;   // scl: cung doi tuong voi cl khi dung https (de xoa dung kieu)
    if (!dec || !ib || !pcm) { set_err("Hết bộ nhớ"); goto done; }
    {
      bool retry = false;
      for (int attempt = 0; attempt < 6 && s_run; attempt++) {          // mat luong giua chung -> tu noi lai toi 6 lan
        retry = false;
        String url = s_url; bool tls; String host, path; uint16_t port;
        bool ok = false;
        for (int hop = 0; hop < 4 && s_run; hop++) {
            if (!split_url(url, tls, host, port, path)) { set_err("URL sai"); goto done; }
            if (path.indexOf(".m3u8") >= 0 || path.indexOf(".aac") >= 0) { set_err("Không hỗ trợ AAC/HLS"); goto done; }
            if (cl) { cl->stop(); if (scl) delete scl; else delete cl; cl = nullptr; scl = nullptr; }
            if (tls) { scl = new WiFiClientSecure(); scl->setInsecure(); cl = scl; }
            else cl = new WiFiClient();
            if (!cl->connect(host.c_str(), port, 8000)) { if (attempt > 0 && s_run) { retry = true; break; } set_err("Không kết nối được"); goto done; }
            cl->print(String("GET ") + path + " HTTP/1.0\r\nHost: " + host + "\r\nUser-Agent: SmartDisplay/1.0\r\nIcy-MetaData: 0\r\nConnection: close\r\n\r\n");
            String st = read_line(cl, 10000);
            int code = 0; { int sp = st.indexOf(' '); if (sp > 0) code = st.substring(sp + 1).toInt(); }
            if (st.startsWith("ICY 200")) code = 200;
            String loc, ctype;
            for (int i = 0; i < 40 && s_run; i++) {
                String h = read_line(cl, 10000); if (h.length() == 0) break;
                String lo = h; lo.toLowerCase();
                if (lo.startsWith("location:")) { loc = h.substring(9); loc.trim(); }
                else if (lo.startsWith("content-type:")) { ctype = lo.substring(13); ctype.trim(); }
            }
            if (code >= 300 && code < 400 && loc.length()) {
                if (loc.startsWith("/")) loc = String(tls ? "https://" : "http://") + host + loc;
                url = loc; continue;
            }
            if (code != 200) { char b[40]; snprintf(b, sizeof(b), "Lỗi máy chủ %d", code); set_err(b); goto done; }
            if (ctype.indexOf("aac") >= 0 || ctype.indexOf("mpegurl") >= 0 || ctype.indexOf("ogg") >= 0) { set_err("Không hỗ trợ định dạng này"); goto done; }
            ok = true; break;
        }
        if (retry && attempt < 5) { s_state = R_CONN; delay(1500); continue; }
        if (!ok) { if (s_run) set_err(retry ? "Không kết nối được" : "Chuyển hướng lỗi"); goto done; }

        s_state = R_BUF;
        int ilen = 0, ioff = 0; bool started = false;
        uint32_t t_start = millis(), t_data = millis(), t_ok = millis(), phase = 0;
        mp3dec_init(dec);
        static int16_t out[256]; int on = 0;
        while (s_run) {
            // nap du lieu (chi gom bo dem khi can, tranh memmove lien tuc)
            if (ioff > 0 && (ioff >= 32768 || IBUF - ilen < 4096)) { memmove(ib, ib + ioff, ilen - ioff); ilen -= ioff; ioff = 0; }
            if (IBUF - ilen > 0) {
                int av = cl->available();
                if (av > 0) {
                    int n = cl->read(ib + ilen, min(av, IBUF - ilen));
                    if (n > 0) { ilen += n; t_data = millis(); }
                } else if (!cl->connected() && ilen - ioff < 1500) { retry = true; break; }   // het du lieu va may chu dong ket noi
            }
            if (millis() - t_data > 10000) { retry = true; break; }
            if (started && ilen - ioff < 1500) { started = false; t_start = millis(); s_state = R_BUF; }   // can bo dem: dung phat, nap lai (khong phat tung manh)
            if (!started) {
                const int have = ilen - ioff;
                if (have >= 24576 || (have >= 8192 && millis() - t_start > 6000) || (have >= 1500 && !cl->connected())) { started = true; s_state = R_PLAY; }
                else { delay(10); continue; }
            }
            mp3dec_frame_info_t info;
            int s = mp3dec_decode_frame(dec, ib + ioff, ilen - ioff, pcm, &info);
            if (info.frame_bytes > 0) ioff += info.frame_bytes;
            else if (ilen - ioff >= 16384) ioff += 8192;   // khong tim thay khung trong 16 KB: bo bot du lieu rac
            else { delay(5); continue; }
            if (s <= 0) continue;
            s_kbps = info.bitrate_kbps; s_hz = info.hz;
            // tron mono, doi toc do lay mau ve 44100 neu can
            const uint32_t step = (uint32_t)(((uint64_t)info.hz << 16) / 44100);
            const int ch = info.channels;
            uint32_t idx = phase;
            while ((idx >> 16) < (uint32_t)s) {
                int i = idx >> 16;
                out[on++] = ch == 2 ? (int16_t)(((int)pcm[2 * i] + pcm[2 * i + 1]) / 2) : pcm[i];
                if (on == 256) { AudioMgr::outWriteMono16(out, on); on = 0; }
                idx += step;
            }
            phase = idx - ((uint32_t)s << 16);
        }
        if (on > 0 && s_run) AudioMgr::outWriteMono16(out, on);
        if (!retry) break;
        Serial.printf("[Radio] mat luong, noi lai lan %d\n", attempt + 1);
        if (attempt >= 5) { set_err("Mất luồng dữ liệu"); break; }
        if (millis() - t_ok > 60000) attempt = -1;                   // da phat on dinh > 1 phut: dem lai tu dau
        s_state = R_CONN; delay(1000);
      }
    }
done:
    if (cl) { cl->stop(); if (scl) delete scl; else delete cl; }
    free(dec); free(ib); free(pcm);
    if (s_run && s_state != R_ERR) s_state = R_IDLE;
    s_task_done = true;
    vTaskDelete(NULL);
}

static void radio_stop() {
    s_run = false;
    uint32_t t0 = millis();
    while (!s_task_done && millis() - t0 < 9000) delay(10);
    AudioMgr::outClose();
    AudioMgr::ampOff();
    if (s_state != R_ERR) s_state = R_IDLE;
}
static void radio_start(int idx) {
    if (idx < 0 || idx >= s_stn) return;
    radio_stop();
    s_sel = idx; s_kbps = 0; s_hz = 0; s_err[0] = 0;
    if (!WifiMgr::isConnected()) { set_err("Chưa kết nối WiFi"); return; }
    strlcpy(s_url, s_st[idx].url, sizeof(s_url));
    if (!AudioMgr::outOpen(44100)) { set_err("Không mở được I2S"); return; }
    s_state = R_CONN; s_run = true; s_task_done = false;
    static PsTask s_pt;
    if (!task_create_any(s_pt, radio_task, "radio", 28672, NULL, 3, 0)) {
        s_run = false; s_task_done = true; AudioMgr::outClose(); set_err("Hết bộ nhớ (task)"); return;
    }
    AudioMgr::ampOn();
    if (s_muted) Codec::mute(true);
}

// ---------------- Giao dien ----------------
#define LED_COLS 16
#define LED_SEGS 7
static lv_obj_t *s_leds, *s_name, *s_stat, *s_play_l, *s_mute_l, *s_list, *s_rows[MAX_ST];
static lv_timer_t* s_led_timer;
static uint8_t s_lvl[LED_COLS];
static int s_last_state = -1, s_last_kbps = -1, s_last_sel = -1;

static void leds_draw(lv_event_t* e) {
    lv_obj_t* o = lv_event_get_target(e);
    lv_draw_ctx_t* ctx = lv_event_get_draw_ctx(e);
    lv_area_t a; lv_obj_get_coords(o, &a);
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
    d.radius = 1; d.bg_opa = LV_OPA_COVER; d.border_width = 0;
    const int cw = 8, gap = 1, sh = 4, sg = 1;
    for (int c = 0; c < LED_COLS; c++) {
        int on = (s_lvl[c] * LED_SEGS + 127) / 255;
        for (int s = 0; s < LED_SEGS; s++) {
            d.bg_color = lv_color_hex(s >= on ? 0x1E2733 : (s < 4 ? 0x2EE66B : (s < 6 ? 0xF2C94C : 0xF2504B)));
            lv_area_t r; r.x1 = a.x1 + c * (cw + gap); r.x2 = r.x1 + cw - 1; r.y2 = a.y2 - s * (sh + sg); r.y1 = r.y2 - sh + 1;
            lv_draw_rect(ctx, &d, &r);
        }
    }
}
static void leds_timer(lv_timer_t*) {
    if (!s_leds) return;
    uint8_t raw[LED_COLS]; bool act = s_state == R_PLAY;
    if (act) AudioMgr::spectrum(raw);
    for (int i = 0; i < LED_COLS; i++) {
        int t = act ? raw[i] : 0;
        if (t > s_lvl[i]) s_lvl[i] = (uint8_t)((s_lvl[i] + t * 3) / 4); else s_lvl[i] = (uint8_t)(s_lvl[i] * 3 / 4);
    }
    lv_obj_invalidate(s_leds);
}
static lv_obj_t* glass_btn(lv_obj_t* parent, int w, int h, int x, int y, const char* sym, const lv_font_t* f, lv_obj_t** lab = nullptr) {
    lv_obj_t* b = lv_btn_create(parent);
    lv_obj_set_size(b, w, h); lv_obj_set_pos(b, x, y);
    lv_obj_set_style_radius(b, h / 2, 0);
    lv_obj_set_style_bg_color(b, lv_color_white(), 0); lv_obj_set_style_bg_opa(b, LV_OPA_20, 0);
    lv_obj_set_style_shadow_width(b, 0, 0); lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, sym); lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, lv_color_white(), 0);
    lv_obj_center(l);
    if (lab) *lab = l;
    return b;
}
static void highlight() {
    for (int i = 0; i < s_stn; i++) {
        if (!s_rows[i]) continue;
        bool cur = (i == s_sel);
        lv_obj_set_style_bg_opa(s_rows[i], cur ? LV_OPA_20 : LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_opa(s_rows[i], cur ? LV_OPA_50 : LV_OPA_TRANSP, 0);
    }
    if (s_name && s_stn) lv_label_set_text(s_name, s_st[s_sel].name);
}
static void on_row(lv_event_t* e) { radio_start((int)(intptr_t)lv_obj_get_user_data(lv_event_get_target(e))); highlight(); }
static void on_play(lv_event_t*) {
    if (s_state == R_CONN || s_state == R_BUF || s_state == R_PLAY) radio_stop(); else radio_start(s_sel);
}
static void step_sel(int d) {
    if (!s_stn) return;
    bool was = (s_state == R_CONN || s_state == R_BUF || s_state == R_PLAY);
    s_sel = (s_sel + d + s_stn) % s_stn;
    highlight();
    if (was) radio_start(s_sel);
}
static void on_mute(lv_event_t*) {
    s_muted = !s_muted; Codec::mute(s_muted);
    if (s_mute_l) lv_label_set_text(s_mute_l, s_muted ? LV_SYMBOL_MUTE : LV_SYMBOL_VOLUME_MAX);
}

void RadioApp::onCreate() {}
void RadioApp::onDestroy() {}

void RadioApp::onEnter() {
    AudioMgr::ampOff(); AudioMgr::outClose(); AudioMgr::micClose();
    s_run = false; s_task_done = true; s_state = R_IDLE; s_err[0] = 0; s_muted = false;
    s_last_state = s_last_kbps = s_last_sel = -1;
    { static bool hooked = false; if (!hooked) { mbedtls_platform_set_calloc_free(tls_calloc, tls_free); hooked = true; } }
    st_load();
    WiFi.setSleep(false);          // tat ngu WiFi khi nghe radio de luong khong bi giat
    const bool P = screen_h() > screen_w();
    const int W = screen_w();

    screen_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(0x1C2230), 0);
    lv_obj_set_style_bg_grad_color(screen_, lv_color_hex(0x07090D), 0);
    lv_obj_set_style_bg_grad_dir(screen_, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_text_color(screen_, lv_color_hex(0xF0F6FC), 0);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(screen_);

    lv_obj_t* back = glass_btn(screen_, 64, 26, 6, 30, LV_SYMBOL_LEFT " Back", &vi_font_12);
    lv_obj_add_event_cb(back, [](lv_event_t*) { lv_async_call([](void*) { closeApp(); }, NULL); }, LV_EVENT_CLICKED, NULL);
    lv_obj_t* tt = lv_label_create(screen_);
    lv_label_set_text(tt, "Radio online");
    lv_obj_set_style_text_font(tt, &vi_font_14, 0);
    lv_obj_align(tt, LV_ALIGN_TOP_MID, 0, 34);
    lv_obj_t* mb = glass_btn(screen_, 30, 26, W - 36, 30, LV_SYMBOL_VOLUME_MAX, &vi_font_12, &s_mute_l);
    lv_obj_add_event_cb(mb, on_mute, LV_EVENT_CLICKED, NULL);

    const int tw = P ? W - 20 : 160;
    s_name = lv_label_create(screen_);
    lv_obj_set_style_text_font(s_name, &vi_font_16, 0);
    lv_label_set_long_mode(s_name, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_size(s_name, tw, 20);
    lv_obj_set_pos(s_name, P ? 10 : 8, 62);
    lv_obj_set_style_text_align(s_name, P ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT, 0);
    s_stat = lv_label_create(screen_);
    lv_obj_set_style_text_font(s_stat, &vi_font_12, 0);
    lv_obj_set_style_text_color(s_stat, lv_color_hex(0x9AA4B2), 0);
    lv_label_set_long_mode(s_stat, LV_LABEL_LONG_DOT);
    lv_obj_set_size(s_stat, tw, 16);
    lv_obj_set_pos(s_stat, P ? 10 : 8, 84);
    lv_obj_set_style_text_align(s_stat, P ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT, 0);

    s_leds = lv_obj_create(screen_);
    lv_obj_set_size(s_leds, LED_COLS * 9, 34);
    if (P) lv_obj_set_pos(s_leds, (W - LED_COLS * 9) / 2, 104); else lv_obj_set_pos(s_leds, 172, 62);
    lv_obj_set_style_bg_opa(s_leds, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(s_leds, 0, 0); lv_obj_set_style_pad_all(s_leds, 0, 0);
    lv_obj_clear_flag(s_leds, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_leds, leds_draw, LV_EVENT_DRAW_MAIN, NULL);
    memset(s_lvl, 0, sizeof(s_lvl));
    s_led_timer = lv_timer_create(leds_timer, 60, NULL);

    s_list = lv_obj_create(screen_);
    lv_obj_set_size(s_list, W - 8, P ? 136 : 96);
    lv_obj_set_pos(s_list, 4, P ? 144 : 104);
    lv_obj_set_style_bg_opa(s_list, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(s_list, 0, 0);
    lv_obj_set_style_pad_all(s_list, 0, 0); lv_obj_set_style_pad_row(s_list, 2, 0);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN); lv_obj_set_scroll_dir(s_list, LV_DIR_VER);
    for (int i = 0; i < MAX_ST; i++) s_rows[i] = nullptr;
    for (int i = 0; i < s_stn; i++) {
        lv_obj_t* r = lv_btn_create(s_list); s_rows[i] = r;
        lv_obj_set_size(r, W - 14, 32);
        lv_obj_set_style_radius(r, 12, 0);
        lv_obj_set_style_bg_color(r, lv_color_white(), 0); lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
        lv_obj_set_style_shadow_width(r, 0, 0);
        lv_obj_set_style_border_width(r, 1, 0); lv_obj_set_style_border_color(r, lv_color_white(), 0); lv_obj_set_style_border_opa(r, LV_OPA_TRANSP, 0);
        lv_obj_t* ic = lv_label_create(r); lv_label_set_text(ic, LV_SYMBOL_AUDIO);
        lv_obj_set_style_text_color(ic, lv_color_hex(0xFF6B81), 0); lv_obj_align(ic, LV_ALIGN_LEFT_MID, 8, 0);
        lv_obj_t* l = lv_label_create(r); lv_label_set_text(l, s_st[i].name);
        lv_obj_set_style_text_font(l, &vi_font_14, 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_size(l, W - 60, 18); lv_obj_align(l, LV_ALIGN_LEFT_MID, 32, 0);
        lv_obj_set_user_data(r, (void*)(intptr_t)i);
        lv_obj_add_event_cb(r, on_row, LV_EVENT_CLICKED, NULL);
    }
    if (!s_stn) {
        lv_obj_t* e = lv_label_create(s_list);
        lv_label_set_text(e, "Chưa có đài nào\nTạo /radio.txt trên thẻ SD");
        lv_obj_set_style_text_align(e, LV_TEXT_ALIGN_CENTER, 0);
    }

    const int cy = P ? 286 : 206;
    lv_obj_t* bp = glass_btn(screen_, P ? 44 : 56, 30, P ? 52 : 74, cy, LV_SYMBOL_PREV, &vi_font_16);
    lv_obj_set_style_bg_opa(bp, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(bp, [](lv_event_t*) { step_sel(-1); }, LV_EVENT_CLICKED, NULL);
    lv_obj_t* bt = lv_btn_create(screen_);
    lv_obj_set_size(bt, 40, 40); lv_obj_set_pos(bt, P ? 100 : 140, P ? 281 : 202);
    lv_obj_set_style_radius(bt, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_bg_color(bt, lv_color_white(), 0); lv_obj_set_style_shadow_width(bt, 0, 0);
    s_play_l = lv_label_create(bt); lv_label_set_text(s_play_l, LV_SYMBOL_PLAY);
    lv_obj_set_style_text_font(s_play_l, &vi_font_16, 0); lv_obj_set_style_text_color(s_play_l, lv_color_hex(0x0D1117), 0);
    lv_obj_center(s_play_l);
    lv_obj_add_event_cb(bt, on_play, LV_EVENT_CLICKED, NULL);
    lv_obj_t* bn = glass_btn(screen_, P ? 44 : 56, 30, P ? 144 : 190, cy, LV_SYMBOL_NEXT, &vi_font_16);
    lv_obj_set_style_bg_opa(bn, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(bn, [](lv_event_t*) { step_sel(1); }, LV_EVENT_CLICKED, NULL);

    highlight();
    if (s_name && !s_stn) lv_label_set_text(s_name, "Radio");
    lv_label_set_text(s_stat, "Bấm Play để nghe");
}

void RadioApp::onUpdate() {
    if (!screen_ || !s_stat) return;
    int st = s_state, kb = s_kbps;
    if (st == s_last_state && kb == s_last_kbps) return;
    s_last_state = st; s_last_kbps = kb;
    char b[64];
    switch (st) {
        case R_CONN: lv_label_set_text(s_stat, "Đang kết nối..."); break;
        case R_BUF:  lv_label_set_text(s_stat, "Đang đệm dữ liệu..."); break;
        case R_PLAY: snprintf(b, sizeof(b), "Đang phát  %d kbps  %.1f kHz", kb, s_hz / 1000.0f); lv_label_set_text(s_stat, b); break;
        case R_ERR:  snprintf(b, sizeof(b), "Lỗi: %s", s_err); lv_label_set_text(s_stat, b); break;
        default:     lv_label_set_text(s_stat, "Đã dừng"); break;
    }
    bool on = (st == R_CONN || st == R_BUF || st == R_PLAY);
    lv_label_set_text(s_play_l, on ? LV_SYMBOL_STOP : LV_SYMBOL_PLAY);
    if (st == R_ERR && s_task_done) { AudioMgr::outClose(); AudioMgr::ampOff(); }   // task da thoat do loi: nha loa
}

void RadioApp::onExit() {
    if (s_led_timer) { lv_timer_del(s_led_timer); s_led_timer = nullptr; }
    s_leds = nullptr;
    radio_stop();
    s_state = R_IDLE;
    WiFi.setSleep(WIFI_PS_MIN_MODEM);
    if (screen_) { lv_obj_del(screen_); screen_ = nullptr; }
    s_name = s_stat = s_play_l = s_mute_l = s_list = nullptr;
    for (int i = 0; i < MAX_ST; i++) s_rows[i] = nullptr;
}
