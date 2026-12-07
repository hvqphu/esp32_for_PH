#include "ai_mode.h"
#include "config.h"
#include "pins.h"
#include "display.h"
#include "touch.h"
#include "wifi_manager.h"
#include "web_server.h"
#include "ws_lite.h"
#include <ArduinoJson.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_system.h>
#include <esp_sleep.h>
#include <esp_heap_caps.h>
#include "audio_manager.h"
#include "power.h"
#include <mbedtls/platform.h>

#define AI_TLS_PSRAM 1      // 1: mbedTLS cap phat trong PSRAM (tiet kiem ~40 KB RAM trong)
static void* tls_calloc(size_t n, size_t s) {
    void* p = heap_caps_calloc(n, s, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_calloc(n, s, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    return p;
}
static void tls_free(void* p) { heap_caps_free(p); }

// Opus: chi bat khi thu vien co san (cai "codec-opus" cua pschatzmann hoac thu vien Opus tuong duong co opus.h).
// Khong co -> che do AI chi chat bang chu (cau hoi mau).
// Arduino IDE chi tim thu vien khi gap #include THAT (khong tinh __has_include) -> include thang.
// Neu chua cai thu vien Opus: comment dong #include <opus.h> va doi 1 -> 0 ben duoi.
#if 1
  #include <opus.h>
  #define HAVE_OPUS 1
#else
  #define HAVE_OPUS 0
#endif

#define AI_MAGIC 0xA1C0FFEEu
RTC_NOINIT_ATTR static uint32_t s_ai_flag;

void ai_mode_request_restart() { s_ai_flag = AI_MAGIC; delay(150); esp_restart(); }
bool ai_mode_requested() {
    if (esp_reset_reason() == ESP_RST_SW && s_ai_flag == AI_MAGIC) { s_ai_flag = 0; return true; }
    s_ai_flag = 0;
    return false;
}

String xz_uuid() {
    Preferences p; p.begin("xz", false);
    String u = p.getString("uuid", "");
    if (u.length() != 36) {
        char b[40];
        uint32_t r[4] = { esp_random(), esp_random(), esp_random(), esp_random() };
        snprintf(b, sizeof(b), "%08x-%04x-4%03x-a%03x-%04x%08x", (unsigned)r[0], (unsigned)(r[1] >> 16),
                 (unsigned)(r[1] & 0xFFF), (unsigned)(r[2] & 0xFFF), (unsigned)(r[2] >> 16), (unsigned)r[3]);
        u = String(b);
        p.putString("uuid", u);
    }
    p.end();
    return u;
}

String vn_ascii(const String& in) {
    static const char* LATEXT = "AaAaAaAaAaAaAaAaAaAaAaAaAaAaEeEeEeEeEeEeEeEeEeEeEeEeIiIiOoOoOoOoOoOoOoOoOoOoOoOoOoOoUuUuUuUuUuUuUuUuUuUuYyYyYyYy";
    String out; out.reserve(in.length());
    const uint8_t* s = (const uint8_t*)in.c_str();
    size_t n = in.length();
    for (size_t i = 0; i < n;) {
        uint32_t cp; uint8_t b = s[i];
        if (b < 0x80) { out += (char)b; i++; continue; }
        else if ((b & 0xE0) == 0xC0 && i + 1 < n) { cp = ((b & 0x1F) << 6) | (s[i + 1] & 0x3F); i += 2; }
        else if ((b & 0xF0) == 0xE0 && i + 2 < n) { cp = ((b & 0x0F) << 12) | ((s[i + 1] & 0x3F) << 6) | (s[i + 2] & 0x3F); i += 3; }
        else if ((b & 0xF8) == 0xF0 && i + 3 < n) { i += 4; continue; }
        else { i++; continue; }
        char c = 0;
        if (cp >= 0x1EA0 && cp <= 0x1EF9) c = LATEXT[cp - 0x1EA0];
        else if (cp >= 0xC0 && cp <= 0xC3) c = 'A'; else if (cp >= 0xE0 && cp <= 0xE3) c = 'a';
        else if (cp >= 0xC8 && cp <= 0xCA) c = 'E'; else if (cp >= 0xE8 && cp <= 0xEA) c = 'e';
        else if (cp == 0xCC || cp == 0xCD) c = 'I'; else if (cp == 0xEC || cp == 0xED) c = 'i';
        else if (cp >= 0xD2 && cp <= 0xD5) c = 'O'; else if (cp >= 0xF2 && cp <= 0xF5) c = 'o';
        else if (cp == 0xD9 || cp == 0xDA) c = 'U'; else if (cp == 0xF9 || cp == 0xFA) c = 'u';
        else if (cp == 0xDD) c = 'Y'; else if (cp == 0xFD) c = 'y';
        else if (cp == 0x102) c = 'A'; else if (cp == 0x103) c = 'a';
        else if (cp == 0x110) c = 'D'; else if (cp == 0x111) c = 'd';
        else if (cp == 0x128) c = 'I'; else if (cp == 0x129) c = 'i';
        else if (cp == 0x168) c = 'U'; else if (cp == 0x169) c = 'u';
        else if (cp == 0x1A0) c = 'O'; else if (cp == 0x1A1) c = 'o';
        else if (cp == 0x1AF) c = 'U'; else if (cp == 0x1B0) c = 'u';
        else if (cp == 0x2018 || cp == 0x2019) c = 39;
        else if (cp == 0x201C || cp == 0x201D) c = 34;
        else if (cp == 0x2026) { out += "..."; continue; }
        if (c) out += c;
    }
    return out;
}

// ======================================================================
//  CHE DO AI
// ======================================================================
enum AiState { ST_WIFI, ST_CONNECT, ST_READY, ST_LISTEN, ST_WAIT, ST_SPEAK, ST_ERROR };
static AiState st = ST_WIFI;
static String  st_msg;
static WsLite  ws;
static String  session;
static bool    g_auto = false;          // che do nghe tu dong (server tu phat hien het cau -> khong can giu nut)
static bool    listen_auto = false;     // phien nghe hien tai la tu dong
static uint32_t listen_t0 = 0, ready_t = 0;
static bool    mic_on = false, mic_fresh = false;
static bool    g_opus_ok = false;      // Opus san sang (thu vien co + khoi tao duoc)

#if HAVE_OPUS
static OpusEncoder* enc = nullptr;
static OpusDecoder* dec = nullptr;
static int16_t* pcm_dec = nullptr;          // PSRAM
static int16_t* pcm_enc = nullptr;          // PSRAM
static uint8_t* bin_buf = nullptr;          // PSRAM
static int  dec_rate = 24000, dec_frame = 1440;    // cap nhat theo hello cua server
static bool out_open = false, drop_audio = false;
#define ENC_RATE 16000
#define ENC_FRAME 960                        // 60 ms @ 16 kHz
#define BIN_CAP 1600

static bool opus_setup() {
    int es = opus_encoder_get_size(1), ds = opus_decoder_get_size(1);
    enc = (OpusEncoder*)heap_caps_malloc(es, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    dec = (OpusDecoder*)heap_caps_malloc(ds, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    pcm_dec = (int16_t*)heap_caps_malloc(5760 * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    pcm_enc = (int16_t*)heap_caps_malloc(ENC_FRAME * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    bin_buf = (uint8_t*)heap_caps_malloc(BIN_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!enc || !dec || !pcm_dec || !pcm_enc || !bin_buf) return false;
    if (opus_encoder_init(enc, ENC_RATE, 1, OPUS_APPLICATION_VOIP) != OPUS_OK) return false;
    opus_encoder_ctl(enc, OPUS_SET_BITRATE(20000));
    opus_encoder_ctl(enc, OPUS_SET_COMPLEXITY(2));
    if (opus_decoder_init(dec, dec_rate, 1) != OPUS_OK) return false;
    Serial.printf("[AI] Opus OK enc=%dB dec=%dB (PSRAM)\n", es, ds);
    return true;
}
static void out_stop() {
    if (!out_open) return;
    delay(120);                              // cho DMA phat het
    AudioMgr::outClose(); AudioMgr::ampOff(); out_open = false;
}
#endif

#define N_LINES 10
#define LINE_CH 54
struct Line { char t[LINE_CH + 1]; uint16_t c; };
static Line lines[N_LINES];
static int  n_lines = 0;
static bool dirty_conv = true, dirty_head = true, dirty_hint = true;

static uint16_t C(uint8_t r, uint8_t g, uint8_t b) { return lcd.color565(r, g, b); }
// ---- Chu chay ngang o duoi man hinh (cau tra loi cua AI) ----
static String   mq_text;
static int      mq_off = 0, mq_tw = -1;      // mq_off: so pixel da cuon; mq_tw: do rong chu (tinh luc ve)
static bool     mq_run = false;
static void mq_add(const String& s) { (void)s; }      // da BO dong chu chay (gay lag): khong hien chu cua AI nua; duoi man hinh chi con dong trang thai/huong dan
static void push_line(const char* t, uint16_t col) { (void)col; mq_add(String(t)); }
static void push_text(const String& prefix, const String& text, uint16_t col) {
    (void)col;
    if (prefix.startsWith("Ban")) return;      // cau nguoi dung (stt): khong hien tren man hinh mat
    mq_add(text);
}

// ---- Bieu cam (server gui {"type":"llm","emotion":"happy"}) ----
enum Emo { E_NEUTRAL, E_HAPPY, E_LAUGH, E_SAD, E_ANGRY, E_SURPRISE, E_THINK, E_LOVE, E_SLEEPY, E_COOL, E_WINK };
static Emo emo = E_NEUTRAL;
static Emo emo_from(const String& e) {
    if (e == "happy" || e == "relaxed" || e == "delicious" || e == "confident" || e == "silly") return E_HAPPY;
    if (e == "laughing" || e == "funny") return E_LAUGH;
    if (e == "sad" || e == "crying" || e == "embarrassed") return E_SAD;
    if (e == "angry") return E_ANGRY;
    if (e == "surprised" || e == "shocked") return E_SURPRISE;
    if (e == "thinking" || e == "confused") return E_THINK;
    if (e == "loving" || e == "kissy") return E_LOVE;
    if (e == "sleepy") return E_SLEEPY;
    if (e == "cool") return E_COOL;
    if (e == "winking") return E_WINK;
    return E_NEUTRAL;
}
static bool face_partial = false;     // true: chi mieng thay doi -> chi day lai vung mieng ra man hinh (nhe, khong lam giat am thanh)
static void set_state(AiState s, const char* msg = "") { st = s; st_msg = msg; dirty_head = true; dirty_hint = true; dirty_conv = true; face_partial = false; }

// ================= Giao dien "mat" =================
#define TOP_H   25
#define FACE_Y  26
#define FACE_H  176
#define MQ_Y    206
#define MQ_H    30
#define BG      TFT_BLACK
static lgfx::LGFX_Sprite* face_spr = nullptr;     // ca 2 sprite nam trong PSRAM (khong ton RAM trong)
static lgfx::LGFX_Sprite* mq_spr   = nullptr;
static bool     blink_on = false, mouth_open = false;
static uint32_t ram_last = 0, bat_t = 0;
static int      bat_pct_v = -1;

static int bat_pct() {                                  // giong status_bar.cpp
    uint32_t sum = 0;
    for (int i = 0; i < 16; i++) { sum += analogReadMilliVolts(BAT_ADC); delay(1); }
    float mv = (sum / 16.0f) * 2.0f;
    if (mv < 2500.0f) return -1;
    static const float V[] = {3000, 3300, 3500, 3650, 3750, 3820, 3920, 4020, 4100};
    static const int   P[] = {   0,    5,   15,   30,   45,   55,   70,   85,  100};
    if (mv <= V[0]) return 0;
    if (mv >= V[8]) return 100;
    for (int i = 1; i < 9; i++) if (mv <= V[i]) return P[i-1] + (int)((mv - V[i-1]) * (P[i] - P[i-1]) / (V[i] - V[i-1]));
    return 100;
}

static void draw_head() {
    uint16_t topbg = C(22, 27, 34);
    lcd.fillRect(0, 0, 320, TOP_H, topbg);
    {   // nut bat/tat nghe tu dong (cham de doi)
        uint16_t cc = g_auto ? C(35, 134, 54) : C(48, 54, 61);
        lcd.fillRoundRect(2, 2, 92, 22, 5, cc);
        lcd.setFont(&lgfx::fonts::Font2); lcd.setTextSize(1);
        lcd.setTextColor(TFT_WHITE, cc);
        lcd.setCursor(8, 5); lcd.print(g_auto ? "Tu nghe: BAT" : "Tu nghe: TAT");
    }
    if (bat_t == 0 || millis() - bat_t > 30000) {
        bat_t = millis(); bat_pct_v = bat_pct();
        static int low_cnt = 0;
        low_cnt = (bat_pct_v == 0) ? low_cnt + 1 : 0;
        if (low_cnt >= 2) {                              // pin 0% 2 lan lien tiep -> ngu sau (nut BOOT de bat lai)
            lcd.fillScreen(TFT_BLACK);
            lcd.setTextColor(TFT_RED); lcd.setTextSize(1);
            lcd.setCursor(40, 100); lcd.print("Pin het - dang tat nguon");
            lcd.setCursor(40, 120); lcd.print("Sac pin roi nhan BOOT de bat");
            delay(3000);
            power_shutdown();
        }
    }
    {   // bieu tuong pin (giong thanh trang thai): khung + ruot theo % + phan trang thai
        const int bx = 186, by = 7, bw = 26, bh = 12;
        uint16_t bc = bat_pct_v < 0 ? C(139, 148, 158) : bat_pct_v < 20 ? C(255, 123, 114) : bat_pct_v < 40 ? C(227, 179, 65) : C(63, 185, 80);
        lcd.drawRoundRect(bx, by, bw, bh, 3, TFT_WHITE);
        lcd.fillRect(bx + bw, by + 3, 2, bh - 6, TFT_WHITE);                   // dau cuc pin
        int fw = bat_pct_v < 0 ? 0 : (bat_pct_v * (bw - 4)) / 100;
        if (bat_pct_v >= 0 && fw < 2) fw = 2;
        if (fw > 0) lcd.fillRect(bx + 2, by + 2, fw, bh - 4, bc);
        lcd.setFont(&lgfx::fonts::Font2); lcd.setTextSize(1);
        lcd.setTextColor(bat_pct_v >= 0 && bat_pct_v < 20 ? C(255, 123, 114) : TFT_WHITE, topbg);
        lcd.setCursor(bx + bw + 6, 5);
        if (bat_pct_v < 0) lcd.print("--"); else lcd.printf("%d%%", bat_pct_v);
    }
    lcd.fillRoundRect(254, 2, 62, 22, 5, C(218, 54, 51));
    lcd.setTextColor(TFT_WHITE, C(218, 54, 51));
    lcd.setCursor(266, 5); lcd.print("Thoat");
    ram_last = 0;                                       // ve lai dong RAM ngay
    dirty_head = false;
}
static void draw_ram() {
    if (millis() - ram_last < 1000) return;
    ram_last = millis();
    uint16_t topbg = C(22, 27, 34);
    lcd.fillRect(96, 0, 88, TOP_H, topbg);                // chi xoa vung giua (x 96..184): nut "Tu nghe" nam o x 2..94
    lcd.setFont(&lgfx::fonts::Font0); lcd.setTextSize(1);
    lcd.setTextColor(C(139, 148, 158), topbg);
    lcd.setCursor(100, 9);
    lcd.printf("R%uK P%uK", (unsigned)(ESP.getFreeHeap() / 1024), (unsigned)(ESP.getFreePsram() / 1024));
}

// ---- ve mat (mat mau theo trang thai, hinh dang theo cam xuc) ----
static void eye(lgfx::LGFXBase& g, int cx, int cy, int side, Emo e, uint16_t col, bool blink) {
    if (blink && e != E_LOVE) { g.fillRoundRect(cx - 36, cy - 3, 72, 7, 3, col); return; }
    switch (e) {
        case E_HAPPY: case E_LAUGH: case E_COOL:
            for (int t = -3; t <= 3; t++) { g.drawLine(cx - 30, cy + 14 + t, cx, cy - 14 + t, col); g.drawLine(cx, cy - 14 + t, cx + 30, cy + 14 + t, col); }
            break;
        case E_SLEEPY: g.fillRoundRect(cx - 30, cy - 3, 60, 7, 3, col); break;
        case E_WINK:   if (side < 0) g.fillRoundRect(cx - 30, cy - 3, 60, 7, 3, col); else g.fillRoundRect(cx - 36, cy - 32, 72, 64, 14, col); break;
        case E_SURPRISE: g.fillCircle(cx, cy, 33, col); break;
        case E_THINK:  if (side < 0) g.fillRoundRect(cx - 36, cy - 32, 72, 64, 14, col); else g.fillRoundRect(cx - 28, cy - 26, 56, 40, 12, col); break;
        case E_LOVE: {
            uint16_t R = C(255, 90, 130);
            g.fillCircle(cx - 16, cy - 8, 19, R); g.fillCircle(cx + 16, cy - 8, 19, R);
            g.fillTriangle(cx - 34, cy - 1, cx + 34, cy - 1, cx, cy + 34, R);
            break; }
        default:
            g.fillRoundRect(cx - 36, cy - 32, 72, 64, 14, col);
            if (e == E_SAD) { int xo = cx + side * 37; g.fillTriangle(xo, cy - 33, cx - side * 8, cy - 33, xo, cy - 4, BG); }
            if (e == E_ANGRY) { int xi = cx - side * 37; g.fillTriangle(xi, cy - 33, cx + side * 8, cy - 33, xi, cy - 4, BG); }
    }
}
static void mouth(lgfx::LGFXBase& g, int cx, int cy, Emo e, uint16_t col, bool talking) {
    auto curve = [&](bool smile) {
        int px = -28, py = 0;
        for (int x = -28; x <= 28; x += 4) {
            int y = smile ? 12 - (12 * x * x) / 784 : (12 * x * x) / 784;
            if (x > -28) for (int t = -1; t <= 1; t++) g.drawLine(cx + px, cy + py + t, cx + x, cy + y + t, col);
            px = x; py = y;
        }
    };
    if (e == E_SURPRISE) { g.fillCircle(cx, cy + 8, 13, col); g.fillCircle(cx, cy + 8, 8, BG); return; }
    if (talking)        { g.fillEllipse(cx, cy + 8, 22, 13, col); return; }
    switch (e) {
        case E_LAUGH:  g.fillEllipse(cx, cy + 8, 26, 16, col); g.fillRect(cx - 27, cy - 9, 54, 12, BG); break;
        case E_SAD: case E_ANGRY: curve(false); break;
        case E_SLEEPY: g.drawCircle(cx, cy + 8, 6, col); g.drawCircle(cx, cy + 8, 5, col); break;
        case E_THINK:  g.fillRoundRect(cx - 6, cy + 6, 36, 6, 3, col); break;
        case E_NEUTRAL: g.fillRoundRect(cx - 18, cy + 6, 36, 6, 3, col); break;
        default:       curve(true);
    }
}
static void draw_conv() {                                // = ve khuon mat
    if (!face_spr) {
        face_spr = new lgfx::LGFX_Sprite(&lcd);
        face_spr->setPsram(true); face_spr->setColorDepth(16);
        if (!face_spr->createSprite(320, FACE_H)) { delete face_spr; face_spr = nullptr; }
    }
    lgfx::LGFXBase* g = face_spr ? (lgfx::LGFXBase*)face_spr : (lgfx::LGFXBase*)&lcd;
    int oy = face_spr ? 0 : FACE_Y;
    Emo e = emo;
    if (st == ST_ERROR) e = E_SAD;
    else if (st == ST_WIFI || st == ST_CONNECT || (st == ST_WAIT && emo == E_NEUTRAL)) e = E_THINK;
    uint16_t col = st == ST_LISTEN ? C(255, 150, 20) : e == E_ANGRY ? C(255, 80, 80) : e == E_SAD ? C(120, 170, 255) : C(61, 224, 232);
    g->fillRect(0, oy, 320, FACE_H, BG);
    eye(*g, 84, oy + 62, -1, e, col, blink_on);
    eye(*g, 236, oy + 62, +1, e, col, blink_on);
    mouth(*g, 160, oy + 122, e, col, mouth_open && st == ST_SPEAK);
    if (face_spr) {
        if (face_partial) { lcd.setClipRect(120, FACE_Y + 105, 80, 55); face_spr->pushSprite(0, FACE_Y); lcd.clearClipRect(); }
        else face_spr->pushSprite(0, FACE_Y);
    }
    face_partial = false;
    dirty_conv = false;
}
static void face_tick() {
    static uint32_t nb = 0, mt = 0;
    uint32_t now = millis();
    if (st == ST_SPEAK) {
        // AI dang noi: mat khong chop, chi nhep mieng (~5 hinh/s, chi day lai vung mieng -> nhe)
        if (blink_on) { blink_on = false; dirty_conv = true; face_partial = false; }
        if (now - mt > 200) {
            mt = now; mouth_open = !mouth_open;
            if (!dirty_conv) face_partial = true;
            dirty_conv = true;
        }
    } else {
        // Cho / nghe / suy nghi: mieng dung yen, hai mat chop nhu cu
        if (mouth_open) { mouth_open = false; dirty_conv = true; face_partial = false; }
        if (!blink_on && now > nb)      { blink_on = true;  nb = now + 130;                      dirty_conv = true; face_partial = false; }
        else if (blink_on && now > nb)  { blink_on = false; nb = now + 2500 + random(3500);      dirty_conv = true; face_partial = false; }
    }
    if (now - bat_t > 30000) dirty_head = true;
}

// ---- khung chu o duoi ----
static lgfx::LGFXBase* mq_base(int& oy) {
    if (!mq_spr) {
        mq_spr = new lgfx::LGFX_Sprite(&lcd);
        mq_spr->setPsram(true); mq_spr->setColorDepth(16);
        if (!mq_spr->createSprite(316, MQ_H)) { delete mq_spr; mq_spr = nullptr; }
    }
    oy = mq_spr ? 0 : MQ_Y;
    return mq_spr ? (lgfx::LGFXBase*)mq_spr : (lgfx::LGFXBase*)&lcd;
}
static void mq_draw(const char* txt, int x, float size, uint16_t col) {
    int oy; lgfx::LGFXBase* g = mq_base(oy);
    int ox = mq_spr ? 0 : 2;
    g->fillRect(ox, oy, 316, MQ_H, C(22, 27, 34));
    g->setFont(&lgfx::fonts::Font2); g->setTextSize(size);
    g->setTextColor(col, C(22, 27, 34));
    g->setTextWrap(false);
    int th = (int)(16 * size);
    g->setCursor(ox + x, oy + (MQ_H - th) / 2);
    g->print(txt);
    if (mq_spr) mq_spr->pushSprite(2, MQ_Y);
    g->setTextSize(1);
}
static void draw_hint() {                                // chu tinh (trang thai / loi) khi khong co chu chay
    if (mq_run) { dirty_hint = false; return; }
    String h;
    uint16_t col = C(227, 179, 65);
    if (st == ST_ERROR)       { h = st_msg.length() ? st_msg : String("Loi"); col = C(255, 123, 114); }
    else if (st == ST_READY)  h = !g_opus_ok ? "Giu nut: gui cau hoi mau (chua co Opus)" : (g_auto ? "Tu dong nghe - cu noi, hoac giu nut" : "Giu nut de noi, nha ra de gui");
    else if (st == ST_LISTEN) { h = listen_auto ? "Dang nghe (tu dong)..." : "Dang nghe..."; col = C(255, 150, 20); }
    else if (st == ST_WAIT)   { h = "Dang suy nghi..."; col = C(88, 166, 255); }
    else if (st == ST_SPEAK)  h = "Bam nut de ngat loi AI";
    else                      h = st_msg;
    lcd.setFont(&lgfx::fonts::Font2); lcd.setTextSize(1);
    int w = lcd.textWidth(h.c_str());
    mq_draw(h.c_str(), w < 312 ? (312 - w) / 2 : 2, 1.0f, col);
    dirty_hint = false;
}
static void mq_tick() {
    static uint32_t t = 0;
    if (!mq_run) return;
    if (millis() - t < (st == ST_SPEAK ? 45 : 25)) return;       // khi AI dang noi: chu chay thua hon de uu tien am thanh
    t = millis();
    if (mq_tw < 0) { lcd.setFont(&lgfx::fonts::Font2); lcd.setTextSize(1.5f); mq_tw = lcd.textWidth(mq_text.c_str()); lcd.setTextSize(1); }
    int remain = 316 - mq_off + mq_tw;                  // chu con lai (px) phia sau mep phai
    mq_off += remain > 1500 ? 9 : (st == ST_SPEAK ? 6 : 4);                   // nhieu chu ton dong -> cuon nhanh hon
    if (316 - mq_off + mq_tw < 0) { mq_run = false; mq_text = ""; dirty_hint = true; return; }
    mq_draw(mq_text.c_str(), 316 - mq_off, 1.5f, TFT_WHITE);
}

static inline bool ai_btn_down() { return digitalRead(AI_BTN_PIN) == (AI_BTN_ACTIVE_LOW ? LOW : HIGH); }

static bool touch_toggle() {                           // canh len cua cham vao nut "Tu nghe" (goc trai tren)
    static bool was = false;
    int16_t x, y; bool p;
    bool hit = touch.read(&x, &y, &p) && p && x <= 96 && y <= 28;
    bool r = hit && !was;
    was = hit;
    return r;
}
static bool touch_exit() {
    int16_t x, y; bool p;
    if (touch.read(&x, &y, &p) && p && x >= 248 && y <= 28) return true;
    return false;
}
[[noreturn]] static void leave() {
    ws.close();
    lcd.fillScreen(TFT_BLACK);
    delay(100);
    ESP.restart();                     // co da xoa -> khoi dong vao giao dien binh thuong
    while (true) delay(1000);
}

// Ket noi that bai (chua kich hoat / token sai) -> lan sau vao app AI Chat se hien man hinh "Kich hoat" thay vi vao thang che do AI
static void need_act_set(bool v) {
    Preferences p; p.begin("xz", false);
    if (p.getBool("need_act", false) != v) p.putBool("need_act", v);
    p.end();
}
static bool ws_connect() {
    Preferences p; p.begin("xz", true);
    String url = p.getString("ws_url", ""), tok = p.getString("ws_tok", "");
    p.end();
    if (url.isEmpty()) { need_act_set(true); set_state(ST_ERROR, "Chua kich hoat: thoat, bam Kich hoat"); return false; }
    set_state(ST_CONNECT);
    draw_head(); draw_conv(); draw_hint();
    String mac = WiFi.macAddress(); mac.toLowerCase();
    String hdr = "Authorization: Bearer " + tok + "\r\nProtocol-Version: 1\r\nDevice-Id: " + mac + "\r\nClient-Id: " + xz_uuid() + "\r\n";
    String err;
    bool okc = false;                                     // thu toi 3 lan: DNS / WiFi vua len / mang chap chon
    for (int a = 0; a < 3 && !okc; a++) {
        okc = ws.connect(url, hdr, 10000, &err);
        if (!okc && a < 2) {
            Serial.printf("[AI] ket noi lan %d that bai: %s\n", a + 1, err.c_str());
            for (int w = 0; w < 12; w++) { if (touch_exit()) leave(); delay(100); }
        }
    }
    if (!okc) { if (err.startsWith("Handshake")) need_act_set(true); set_state(ST_ERROR, err.c_str()); return false; }
    Serial.printf("[AI] WS connected heap=%u max=%u min=%u\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap(), (unsigned)ESP.getMinFreeHeap());
    ws.sendText("{\"type\":\"hello\",\"version\":1,\"transport\":\"websocket\",\"audio_params\":{\"format\":\"opus\",\"sample_rate\":16000,\"channels\":1,\"frame_duration\":60},\"features\":{\"mcp\":true}}");
    uint32_t t0 = millis(); session = "";
    while (millis() - t0 < 5000 && session.isEmpty()) {
        String t; int r = ws.poll(t);
        if (r == 1) {
            Serial.printf("[AI] WS <- %s\n", t.c_str());
            JsonDocument d;
            if (!deserializeJson(d, t) && String((const char*)(d["type"] | "")) == "hello") {
                session = String((const char*)(d["session_id"] | ""));
#if HAVE_OPUS
                int sr = d["audio_params"]["sample_rate"] | 24000;
                if (sr != dec_rate && sr >= 8000 && sr <= 48000) { dec_rate = sr; if (dec) opus_decoder_init(dec, dec_rate, 1); }
                int fd = d["audio_params"]["frame_duration"] | 60;
                dec_frame = dec_rate * fd / 1000; if (dec_frame > 5760) dec_frame = 5760;
#endif
            }
        } else if (r < 0) break; else delay(10);
    }
    if (!ws.connected()) { need_act_set(true); set_state(ST_ERROR, "WS bi dong sau hello"); return false; }
    need_act_set(false);
    set_state(ST_READY);
    return true;
}

static void mcp_handle(JsonVariantConst pl);
static bool auto_rc = false; static uint32_t lost_t = 0;     // tu noi lai khi server cat ket noi
static void handle_ws() {
    for (int k = 0; k < 6; k++) {
        String t; uint32_t bl = 0;
        int r = ws.poll(t, &bl);
        if (r == 0) break;
        if (r < 0) {
#if HAVE_OPUS
            out_stop();
#endif
            auto_rc = true; lost_t = millis();
            Serial.printf("[AI] WS mat ket noi (heap=%u min=%u) -> tu noi lai\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());
            set_state(ST_ERROR, "Mat ket noi - dang tu noi lai...");
            break;
        }
        if (r == 2) {                         // am thanh Opus tu server
#if HAVE_OPUS
            if (dec && bl > 0 && !drop_audio) {
                if (st == ST_LISTEN && listen_auto) { if (mic_on) { AudioMgr::micClose(); mic_on = false; } listen_auto = false; set_state(ST_WAIT); }
                static uint32_t out_fail_ms = 0;   // mo I2S that bai (thieu RAM): thu lai moi 1,5 s, khong thu moi goi am thanh (~60 ms)
                if (!out_open && millis() - out_fail_ms > 1500) { out_open = AudioMgr::outOpen(dec_rate); if (out_open) AudioMgr::ampOn(); else out_fail_ms = millis(); }
                if (st == ST_WAIT || st == ST_READY) set_state(ST_SPEAK);
                int n = opus_decode(dec, bin_buf, (opus_int32)bl, pcm_dec, dec_frame, 0);
                if (n > 0 && out_open) AudioMgr::outWriteMono16(pcm_dec, n);
            }
#endif
            continue;
        }
        Serial.printf("[AI] WS <- %s\n", t.c_str());
        JsonDocument d;
        if (deserializeJson(d, t)) continue;
        String type = (const char*)(d["type"] | "");
        if (type == "llm") { Emo ne = emo_from(String((const char*)(d["emotion"] | ""))); if (ne != emo) { emo = ne; dirty_conv = true; face_partial = false; } }
        else if (type == "mcp") mcp_handle(d["payload"]);
        else if (type == "stt") push_text("Ban: ", vn_ascii(String((const char*)(d["text"] | ""))), C(139, 200, 255));
        else if (type == "tts") {
            String s = (const char*)(d["state"] | "");
            if (s == "start") {
#if HAVE_OPUS
                drop_audio = false;
#endif
                if (st == ST_LISTEN && listen_auto) { if (mic_on) { AudioMgr::micClose(); mic_on = false; } listen_auto = false; set_state(ST_SPEAK); }
                else if (st == ST_WAIT || st == ST_READY) set_state(ST_SPEAK);
            }
            else if (s == "sentence_start") push_text("AI: ", vn_ascii(String((const char*)(d["text"] | ""))), C(230, 237, 243));
            else if (s == "stop") {
#if HAVE_OPUS
                out_stop();
#endif
                emo = E_NEUTRAL;
                set_state(ST_READY);
                ready_t = millis();                              // cho 0.8 s truoc khi tu nghe lai (tranh nghe duoi cua loa)
            }
        }
    }
}

// ================= MCP (Model Context Protocol qua WebSocket cua Xiaozhi) =================
static void mcp_send(JsonDocument& payload) {
    JsonDocument d;
    d["session_id"] = session; d["type"] = "mcp"; d["payload"] = payload;
    String o; serializeJson(d, o);
    ws.sendText(o);
}
static void mcp_reply_result(JsonVariantConst id, const char* text, bool isErr = false) {
    JsonDocument r;
    r["jsonrpc"] = "2.0"; r["id"] = id;
    JsonObject res = r["result"].to<JsonObject>();
    JsonArray c = res["content"].to<JsonArray>();
    JsonObject t = c.add<JsonObject>(); t["type"] = "text"; t["text"] = text;
    res["isError"] = isErr;
    mcp_send(r);
}
static void mcp_reply_error(JsonVariantConst id, int code, const char* msg) {
    JsonDocument r;
    r["jsonrpc"] = "2.0"; r["id"] = id;
    r["error"]["code"] = code; r["error"]["message"] = msg;
    mcp_send(r);
}
static void mcp_add_tool(JsonArray& arr, const char* name, const char* desc, const char* prop, int mn, int mx) {
    JsonObject t = arr.add<JsonObject>();
    t["name"] = name; t["description"] = desc;
    JsonObject sc = t["inputSchema"].to<JsonObject>();
    sc["type"] = "object";
    JsonObject pr = sc["properties"].to<JsonObject>();
    if (prop) {
        JsonObject one = pr[prop].to<JsonObject>();
        one["type"] = "integer"; one["minimum"] = mn; one["maximum"] = mx;
        sc["required"].to<JsonArray>().add(prop);
    }
}
static void mcp_handle(JsonVariantConst pl) {
    const char* method = pl["method"] | "";
    JsonVariantConst id = pl["id"];
    if (id.isNull()) return;                                   // thong bao (vd notifications/initialized): khong tra loi
    if (!strcmp(method, "initialize")) {
        JsonDocument r; r["jsonrpc"] = "2.0"; r["id"] = id;
        JsonObject res = r["result"].to<JsonObject>();
        res["protocolVersion"] = "2024-11-05";
        res["capabilities"]["tools"].to<JsonObject>();
        res["serverInfo"]["name"] = "smart-display"; res["serverInfo"]["version"] = "6.2";
        mcp_send(r);
    } else if (!strcmp(method, "ping")) {
        JsonDocument r; r["jsonrpc"] = "2.0"; r["id"] = id; r["result"].to<JsonObject>();
        mcp_send(r);
    } else if (!strcmp(method, "tools/list")) {
        JsonDocument r; r["jsonrpc"] = "2.0"; r["id"] = id;
        JsonArray tools = r["result"]["tools"].to<JsonArray>();
        mcp_add_tool(tools, "self.get_device_status", "Lay trang thai thiet bi: pin %, am luong, do sang, WiFi, gio hien tai", nullptr, 0, 0);
        mcp_add_tool(tools, "self.audio_speaker.set_volume", "Dat am luong loa 0-100", "volume", 0, 100);
        mcp_add_tool(tools, "self.screen.set_brightness", "Dat do sang man hinh 5-100", "brightness", 5, 100);
        mcp_add_tool(tools, "self.system.exit_ai_mode", "Thoat che do AI, tro ve giao dien thiet bi", nullptr, 0, 0);
        mcp_send(r);
    } else if (!strcmp(method, "tools/call")) {
        const char* name = pl["params"]["name"] | "";
        JsonVariantConst args = pl["params"]["arguments"];
        if (!strcmp(name, "self.get_device_status")) {
            char b[200]; struct tm ti; char tm_s[24] = "?";
            time_t now = time(nullptr);
            if (now > 1700000000 && localtime_r(&now, &ti)) strftime(tm_s, sizeof(tm_s), "%H:%M %d/%m/%Y", &ti);
            snprintf(b, sizeof(b), "{\"battery\":%d,\"volume\":%d,\"brightness\":%d,\"wifi_rssi\":%d,\"time\":\"%s\"}",
                     bat_pct_v, (int)AudioMgr::getVolume(), (int)display_get_brightness(), (int)WiFi.RSSI(), tm_s);
            mcp_reply_result(id, b);
        } else if (!strcmp(name, "self.audio_speaker.set_volume")) {
            int v = args["volume"] | -1;
            if (v < 0 || v > 100) mcp_reply_error(id, -32602, "volume 0-100");
            else { AudioMgr::setVolume((uint8_t)v); g_settings.volume = (uint8_t)v; config_save_to_nvs(); mcp_reply_result(id, "true"); }
        } else if (!strcmp(name, "self.screen.set_brightness")) {
            int v = args["brightness"] | -1;
            if (v < 5 || v > 100) mcp_reply_error(id, -32602, "brightness 5-100");
            else { display_set_brightness((uint8_t)v); g_settings.brightness = (uint8_t)v; config_save_to_nvs(); mcp_reply_result(id, "true"); }
        } else if (!strcmp(name, "self.system.exit_ai_mode")) {
            mcp_reply_result(id, "true");
            delay(1500);                                        // de AI noi xong cau tra loi
            leave();
        } else mcp_reply_error(id, -32601, "Unknown tool");
    } else mcp_reply_error(id, -32601, "Method not found");
}

static void send_listen_text(const char* q) {
    JsonDocument d;
    d["session_id"] = session; d["type"] = "listen"; d["state"] = "detect"; d["text"] = q;
    String o; serializeJson(d, o);
    ws.sendText(o);
}

static void ai_main() {
    // TLS (mbedTLS) can ~40 KB RAM trong, trong khi sau khi cap 32 KB stack cho Opus chi con ~60 KB (khoi lon nhat ~31 KB < 2 bo dem 16 KB cua TLS)
    // -> loi -32512. Chuyen toan bo cap phat cua mbedTLS sang PSRAM. Neu bao loi bien dich/link ve mbedtls_platform_set_calloc_free: dat AI_TLS_PSRAM 0.
#if AI_TLS_PSRAM
    mbedtls_platform_set_calloc_free(tls_calloc, tls_free);
#endif
    g_settings.wifi_enabled = true;   // che do AI can mang: tu bat WiFi (chi trong RAM, khong ghi NVS; khoi dong lai se theo cai dat cu)
    WifiMgr::init();                  // khoi tao WiFi SAU khi da giu duoc stack (truoc day nam o setup() nen lam phan manh heap)
    Serial.printf("[AI] free=%u max=%u PSRAM=%u\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap(), (unsigned)ESP.getFreePsram());
    WiFi.setSleep(false);              // tat tiet kiem dien WiFi: giam tre/rot goi khi truyen am thanh
    lcd.setTextWrap(false);           // khong tu xuong dong o mep man hinh (gay chu chong len nhau)
    web_server_pause(true);
    AudioMgr::init();                                 // codec ES8311 (am luong / mic theo cai dat)
    pinMode(AI_BTN_PIN, AI_BTN_ACTIVE_LOW ? INPUT_PULLUP : INPUT_PULLDOWN);   // nut bam de noi (pins.h)
    lcd.fillScreen(TFT_BLACK);
    draw_head(); draw_conv(); draw_hint();
    push_line("Che do AI: da tat web, GPS, cam bien, giao dien.", C(139, 148, 158));
#if HAVE_OPUS
    bool opus_ok = opus_setup();
    push_line(opus_ok ? "Opus: san sang (noi chuyen bang giong)." : "Opus: LOI khoi tao - chi chat chu.", opus_ok ? C(63, 185, 80) : C(255, 123, 114));
    if (opus_ok) ws.setBinaryBuffer(bin_buf, BIN_CAP);
    g_opus_ok = opus_ok;
#else
    push_line("Opus: CHUA cai thu vien -> chi chat chu (cau hoi mau).", C(227, 179, 65));
#endif

    // 1) WiFi
    set_state(ST_WIFI);
    uint32_t t0 = millis();
    while (!WifiMgr::isConnected() && millis() - t0 < 25000) {
        WifiMgr::loop();
        if (touch_exit()) leave();
        face_tick(); mq_tick();
        if (dirty_head) draw_head();
        if (dirty_conv) draw_conv();
        if (dirty_hint) draw_hint();
        draw_ram();
        delay(20);
    }
    if (!WifiMgr::isConnected()) set_state(ST_ERROR, "Khong co WiFi");
    else ws_connect();
    if (dirty_head) draw_head(); if (dirty_hint) draw_hint();

    // 2) vong lap chinh
    bool btn_prev = false; uint32_t btn_t = 0;
    { Preferences ap; ap.begin("xz", true); g_auto = ap.getBool("auto", false); ap.end(); }
    dirty_head = true;
    uint32_t q_idx = 0;
    static const char* QS[] = { "xin chao", "hom nay ban khoe khong", "ke mot cau chuyen cuoi ngan", "may gio roi" };
    while (true) {
        WifiMgr::loop();
        if (touch_exit()) leave();
        if (touch_toggle()) {
            g_auto = !g_auto;
            { Preferences ap; ap.begin("xz", false); ap.putBool("auto", g_auto); ap.end(); }
            if (!g_auto && st == ST_LISTEN && listen_auto) {      // tat giua luc dang nghe tu dong -> ngung nghe
                if (mic_on) { AudioMgr::micClose(); mic_on = false; }
                JsonDocument d; d["session_id"] = session; d["type"] = "listen"; d["state"] = "stop";
                String o; serializeJson(d, o); ws.sendText(o);
                listen_auto = false; set_state(ST_READY); ready_t = millis();
            }
            dirty_head = true; dirty_hint = true;
        }
#if HAVE_OPUS
        // nghe tu dong: o trang thai san sang, khong giu nut -> mo mic va gui "listen start auto"; server tu bat het cau
        if (g_auto && g_opus_ok && st == ST_READY && !out_open && !ai_btn_down() && millis() - ready_t > 800) {
            JsonDocument d; d["session_id"] = session; d["type"] = "listen"; d["state"] = "start"; d["mode"] = "auto";
            String o; serializeJson(d, o); ws.sendText(o);
            mic_on = AudioMgr::micOpen(ENC_RATE); mic_fresh = true;
            listen_auto = mic_on; listen_t0 = millis();
            emo = E_NEUTRAL;
            if (mic_on) set_state(ST_LISTEN); else { ready_t = millis() + 4000; set_state(ST_READY); }
        }
        if (st == ST_LISTEN && listen_auto && millis() - listen_t0 > 25000) {   // 25 s khong ai noi -> nghi mot nhip roi nghe lai
            if (mic_on) { AudioMgr::micClose(); mic_on = false; }
            JsonDocument d; d["session_id"] = session; d["type"] = "listen"; d["state"] = "stop";
            String o; serializeJson(d, o); ws.sendText(o);
            listen_auto = false; set_state(ST_READY); ready_t = millis();
        }
#endif
        if (st == ST_READY || st == ST_LISTEN || st == ST_WAIT || st == ST_SPEAK) handle_ws();
        { static uint32_t pt = 0;                                   // ping moi 15 s de giu ket noi
          if (st == ST_READY && millis() - pt > 15000) { pt = millis(); ws.ping(); } }
        if (st == ST_ERROR && mic_on) { AudioMgr::micClose(); mic_on = false; }
        if (auto_rc && st == ST_ERROR && !ai_btn_down() && millis() - lost_t > 2500) {   // khong tu noi lai khi dang giu nut
            lost_t = millis();
            if (WifiMgr::isConnected()) {
                ws.close();
                if (ws_connect()) auto_rc = false;
                else if (st_msg.startsWith("TLS")) {           // bo nho da phan manh sau phien truoc -> khoi dong lai vao che do AI cho sach
                    Serial.println("[AI] TLS that bai khi noi lai -> khoi dong lai che do AI");
                    ai_mode_request_restart();
                } else { draw_head(); draw_hint(); }
            }
        }

        bool btn = ai_btn_down();
        if (btn != btn_prev && millis() - btn_t > 40) {           // chong doi
            btn_prev = btn; btn_t = millis();
            if (btn) {                                              // NHAN
                if (st == ST_LISTEN && listen_auto) {                // dang nghe tu dong: nut = ngung nghe
                    if (mic_on) { AudioMgr::micClose(); mic_on = false; }
                    JsonDocument d; d["session_id"] = session; d["type"] = "listen"; d["state"] = "stop";
                    String o; serializeJson(d, o); ws.sendText(o);
                    listen_auto = false; set_state(ST_READY); ready_t = millis() + 3000;
                } else if (st == ST_READY) {
#if HAVE_OPUS
                    if (g_opus_ok) {
                        out_stop();
                        JsonDocument d; d["session_id"] = session; d["type"] = "listen"; d["state"] = "start"; d["mode"] = "manual";
                        String o; serializeJson(d, o); ws.sendText(o);
                        mic_on = AudioMgr::micOpen(ENC_RATE); mic_fresh = true;
                        emo = E_NEUTRAL; set_state(ST_LISTEN, mic_on ? "Dang nghe... nha nut khi noi xong" : "Khong mo duoc mic");
                    } else
#endif
                    emo = E_NEUTRAL; set_state(ST_LISTEN, "Dang nghe... (chua co mic: nha ra de gui cau mau)");
                }
                else if (st == ST_SPEAK || st == ST_WAIT) {
                    JsonDocument d; d["session_id"] = session; d["type"] = "abort";
                    String o; serializeJson(d, o); ws.sendText(o);
#if HAVE_OPUS
                    drop_audio = true; out_stop();
#endif
                    set_state(ST_READY);
                } else if (st == ST_ERROR) {
                    if (!WifiMgr::isConnected()) set_state(ST_WIFI); else { ws.close(); ws_connect(); }
                }
            } else {                                                // THA
                if (st == ST_LISTEN) {
#if HAVE_OPUS
                    if (g_opus_ok) {
                        if (mic_on) { AudioMgr::micClose(); mic_on = false; }
                        JsonDocument d; d["session_id"] = session; d["type"] = "listen"; d["state"] = "stop";
                        String o; serializeJson(d, o); ws.sendText(o);
                        set_state(ST_WAIT);
                    } else
#endif
                    {
                        const char* q = QS[q_idx++ % 4];
                        // (server gui lai stt) push_text("Ban: ", q, C(139, 200, 255));
                        send_listen_text(q);
                        set_state(ST_WAIT);
                    }
                }
            }
        }
#if HAVE_OPUS
        // dang giu nut: thu mic -> Opus -> gui di (moi khung 60 ms)
        if (st == ST_LISTEN && mic_on) {
            static int fill = 0, skip = 0;
            if (mic_fresh) { fill = 0; skip = 2; mic_fresh = false; }          // bo 2 khung dau (tieng "tach" khi mo mic)
            int got = AudioMgr::micRead(pcm_enc + fill, ENC_FRAME - fill, 60);
            if (got > 0) fill += got;
            if (fill >= ENC_FRAME) {
                fill = 0;
                if (skip > 0) skip--;
                else {
                    uint8_t pkt[400];
                    int n = opus_encode(enc, pcm_enc, ENC_FRAME, pkt, sizeof(pkt));
                    if (n > 0) ws.sendBinary(pkt, n);
                }
            }
        }
#endif
        if (st == ST_WIFI && WifiMgr::isConnected()) ws_connect();
        face_tick(); mq_tick();
        if (dirty_head) draw_head();
        if (dirty_conv) draw_conv();
        if (dirty_hint) draw_hint();
        draw_ram();
        delay(5);
    }
}


// Opus can nhieu stack (vai chuc KB) nhung loopTask chi co 8 KB -> chay toan bo che do AI trong 1 task rieng 32 KB.
// Task duoc tao ngay luc khoi dong (heap chua bi phan manh) nen xin duoc 1 khoi lien tuc.
static void ai_task(void*) { ai_main(); vTaskDelete(NULL); }
void ai_mode_run() {
    // Xin stack truoc khi WiFi chiem RAM (WifiMgr::init() chuyen vao ai_main). Thu 32 -> 28 -> 24 KB; khong duoc -> bao tren man hinh roi khoi dong lai
    // (truoc day xin that bai thi loopTask bi xoa va thiet bi treo im).
    size_t maxb = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    Serial.printf("[AI] truoc khi tao task: free=%u max=%u\n", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT), (unsigned)maxb);
    static const uint32_t SZ[] = { 32768, 28672, 24576 };
    for (unsigned i = 0; i < sizeof(SZ) / sizeof(SZ[0]); i++) {
        if (xTaskCreatePinnedToCore(ai_task, "ai_main", SZ[i], nullptr, 5, nullptr, 1) == pdPASS) {
            Serial.printf("[AI] task stack %u KB\n", (unsigned)(SZ[i] / 1024));
            vTaskDelete(NULL);        // ket thuc loopTask (khong chay loop() cua giao dien thuong)
            return;
        }
    }
    Serial.println("[AI] KHONG tao duoc task (het RAM) -> quay lai giao dien thuong");
    lcd.fillScreen(TFT_BLACK);
    lcd.setTextColor(TFT_RED, TFT_BLACK);
    lcd.setTextSize(1);
    lcd.setCursor(6, 40);
    lcd.printf("Khong du RAM cho che do AI\n(khoi lon nhat %u KB)\nDang quay lai...", (unsigned)(maxb / 1024));
    delay(3500);
    esp_restart();                    // khong dat co AI -> khoi dong vao giao dien thuong
}
