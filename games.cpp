#include "games.h"
#include "display.h"
#include "touch.h"
#include "config.h"
#include <Preferences.h>
#include <esp_heap_caps.h>
#include "audio_manager.h"
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include "vi_font.h"

GamesApp gamesApp;

// ============================================================================
//  Ha tang chung: dau vao cam ung, sprite 1-bit, diem cao (NVS), vong lap
// ============================================================================
namespace {

typedef lgfx::LGFX_Sprite Spr;

struct In {                          // trang thai cam ung moi khung hinh
    bool down = false, pressed = false, released = false, hud = false;
    int  x = 0, y = 0, sx = 0, sy = 0;
};

static inline uint16_t C(int r, int g, int b) { return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }
static inline bool inR(int x, int y, int rx, int ry, int rw, int rh) { return x >= rx && x < rx + rw && y >= ry && y < ry + rh; }

static const char* NAMES[8] = {"Ran san moi", "Xep hinh", "Chim bay", "Pha gach", "2048", "Nhay cao", "Dua xe", "Ban may bay"};          // ve bang LovyanGFX (ASCII)
static const char* NAMES_VI[8] = {"Rắn săn mồi", "Xếp hình", "Chim bay", "Phá gạch", "2048", "Nhảy cao", "Đua xe", "Bắn máy bay"};      // menu LVGL (co dau)
static int hs_get(int id) { char k[8]; snprintf(k, sizeof(k), "h%d", id); Preferences p; p.begin("games", true); int v = p.getInt(k, 0); p.end(); return v; }
static void hs_put(int id, int v) { char k[8]; snprintf(k, sizeof(k), "h%d", id); Preferences p; p.begin("games", false); p.putInt(k, v); p.end(); }

// Sprite 1-bit: moi hang 1 byte (bit cao = cot trai). 8x8 = 8 byte. 'sc' = he so phong to.
static void blit(Spr* s, int x, int y, const uint8_t* rows, int h, int w, uint16_t col, int sc) {
    for (int r = 0; r < h; r++)
        for (int c = 0; c < w; c++)
            if (rows[r] & (0x80 >> c)) s->fillRect(x + c * sc, y + r * sc, sc, sc, col);
}
static const uint8_t SPR_HEAD[6]  = {0x78, 0xFC, 0xB4, 0xFC, 0xFC, 0x78};      // dau ran (mat)
static const uint8_t SPR_BODY[6]  = {0x78, 0xFC, 0xFC, 0xFC, 0xFC, 0x78};
static const uint8_t SPR_APPLE[6] = {0x10, 0x20, 0x78, 0xFC, 0xFC, 0x78};
static const uint8_t SPR_BIRD[8]  = {0x3C, 0x7E, 0xFF, 0xFF, 0xFF, 0xFF, 0x7E, 0x3C};


// ---------------------------------------------------------------------------
//  Am thanh: tieng bip vuong tong hop 16 kHz, hang doi nhac chay trong task rieng
// ---------------------------------------------------------------------------
enum Sfx { S_TAP, S_EAT, S_DIE, S_HI, S_LINE, S_LOCK, S_BRICK, S_PADDLE, S_LIFE, S_FLAP, S_LEVEL, S_ROT };
struct Note { uint16_t f, ms; };
static QueueHandle_t s_q = nullptr;
static volatile bool s_snd_stop = false, s_snd_done = true;
static bool s_snd_on = true, s_snd_ok = false;

static void snd_task(void*) {
    int16_t buf[256];
    Note n; float ph = 0;
    while (!s_snd_stop) {
        if (xQueueReceive(s_q, &n, 0) == pdTRUE) {
            int total = (int)n.ms * 16, done = 0;
            float step = (float)n.f / 16000.0f;
            while (done < total && !s_snd_stop) {
                int k = min(256, total - done);
                for (int i = 0; i < k; i++) {
                    float env = 1.0f - 0.6f * (float)(done + i) / (float)total;
                    ph += step; if (ph >= 1.0f) ph -= 1.0f;
                    buf[i] = (int16_t)((ph < 0.5f ? 1 : -1) * 5000 * env);
                }
                AudioMgr::outWriteMono16(buf, k);
                done += k;
            }
        } else {
            memset(buf, 0, sizeof(buf));
            AudioMgr::outWriteMono16(buf, 256);          // im lang (cung la nhip cho vong lap)
        }
    }
    AudioMgr::outClose();
    s_snd_done = true;
    vTaskDelete(NULL);
}
static void snd_push(const Note* a, int n, bool urgent) {
    if (!s_snd_ok || !s_snd_on || !s_q) return;
    if (urgent) xQueueReset(s_q);
    else if (uxQueueMessagesWaiting(s_q) > 3) return;      // bo bot tieng nho khi dang don
    for (int i = 0; i < n; i++) xQueueSend(s_q, &a[i], 0);
}
static void sfx(int id) {
    static const Note TAP[] = {{880, 22}}, ROT[] = {{1100, 25}}, EAT[] = {{660, 40}, {990, 60}},
        DIE[] = {{440, 90}, {330, 90}, {220, 170}}, HI[] = {{523, 90}, {659, 90}, {784, 90}, {1047, 220}},
        LINE[] = {{784, 50}, {988, 50}, {1175, 100}}, LOCK[] = {{180, 40}}, BRICK[] = {{1200, 25}},
        PADDLE[] = {{500, 30}}, LIFE[] = {{300, 120}}, FLAP[] = {{600, 18}, {900, 24}},
        LEVEL[] = {{659, 70}, {784, 70}, {988, 70}, {1319, 150}};
#define P(a, u) snd_push(a, sizeof(a) / sizeof(a[0]), u)
    switch (id) {
        case S_TAP: P(TAP, false); break;   case S_ROT: P(ROT, false); break;   case S_EAT: P(EAT, false); break;
        case S_DIE: P(DIE, true); break;    case S_HI: P(HI, true); break;      case S_LINE: P(LINE, false); break;
        case S_LOCK: P(LOCK, false); break; case S_BRICK: P(BRICK, false); break; case S_PADDLE: P(PADDLE, false); break;
        case S_LIFE: P(LIFE, true); break;  case S_FLAP: P(FLAP, false); break; case S_LEVEL: P(LEVEL, true); break;
    }
#undef P
}
static void snd_start() {
    s_snd_ok = false;
    { Preferences p; p.begin("games", true); s_snd_on = p.getBool("snd", true); p.end(); }
    AudioMgr::ampOff();
    if (!AudioMgr::outOpen(16000)) return;
    s_q = xQueueCreate(16, sizeof(Note));
    if (!s_q) { AudioMgr::outClose(); return; }
    s_snd_stop = false; s_snd_done = false;
    if (xTaskCreatePinnedToCore(snd_task, "gsnd", 4096, NULL, 1, NULL, 0) != pdPASS) { s_snd_done = true; AudioMgr::outClose(); vQueueDelete(s_q); s_q = nullptr; return; }
    s_snd_ok = true;
    delay(40);
    AudioMgr::ampOn();
}
static void snd_stop() {
    if (!s_snd_ok) return;
    s_snd_ok = false;
    s_snd_stop = true;
    uint32_t t0 = millis();
    while (!s_snd_done && millis() - t0 < 1500) delay(5);
    AudioMgr::ampOff();
    if (s_q) { vQueueDelete(s_q); s_q = nullptr; }
}
static void snd_toggle() {
    s_snd_on = !s_snd_on;
    Preferences p; p.begin("games", false); p.putBool("snd", s_snd_on); p.end();
    if (s_snd_on) sfx(S_TAP);
}

// Bo dau tieng Viet (UTF-8 -> ASCII) cho chu ve bang LovyanGFX (font co san chi co ASCII)
static void fold_ascii(const char* in, char* out, size_t n) {
    static const char L1[] = "AAAAAA?CEEEEIIII?NOOOOO??UUUUY??aaaaaa?ceeeeiiii?nooooo??uuuuy?y";   // U+00C0..U+00FF
    static const char EA[] = "AaAaAaAaAaAaAaAaAaAaAaAaEeEeEeEeEeEeEeEeIiIiOoOoOoOoOoOoOoOoOoOoOoOoUuUuUuUuUuUuUuYyYyYyYy";   // U+1EA0..U+1EF9
    size_t o = 0;
    for (const unsigned char* p = (const unsigned char*)in; *p && o + 1 < n; ) {
        uint32_t cp = *p; int len = 1;
        if (cp >= 0xF0) { cp &= 0x07; len = 4; } else if (cp >= 0xE0) { cp &= 0x0F; len = 3; } else if (cp >= 0xC0) { cp &= 0x1F; len = 2; }
        for (int i = 1; i < len && p[i]; i++) cp = (cp << 6) | (p[i] & 0x3F);
        p += len;
        char c = '?';
        if (cp < 0x80) c = (char)cp;
        else if (cp >= 0xC0 && cp <= 0xFF) c = L1[cp - 0xC0];
        else if (cp >= 0x1EA0 && cp <= 0x1EF9) c = EA[cp - 0x1EA0];
        else switch (cp) {
            case 0x102: c = 'A'; break;
            case 0x103: c = 'a'; break;
            case 0x110: c = 'D'; break;
            case 0x111: c = 'd'; break;
            case 0x128: c = 'I'; break;
            case 0x129: c = 'i'; break;
            case 0x168: c = 'U'; break;
            case 0x169: c = 'u'; break;
            case 0x1A0: c = 'O'; break;
            case 0x1A1: c = 'o'; break;
            case 0x1AF: c = 'U'; break;
            case 0x1B0: c = 'u'; break;
            case 0x2013: case 0x2014: c = '-'; break;
            case 0x2018: case 0x2019: c = '\''; break;
            case 0x201C: case 0x201D: c = '"'; break;
            default: c = '?';
        }
        out[o++] = c;
    }
    out[o] = 0;
}

struct Game {
    Spr* s = nullptr;
    int  W = 320, H = 240;                 // kich thuoc sprite (ngang 320x240, doc 240x320)
    int  score = 0, best = 0, id = 0;
    bool dead = false, beaten = false;
    uint32_t toast = 0;
    virtual ~Game() {}
    virtual void reset() = 0;
    virtual void update(const In& in, uint32_t dt) = 0;
    virtual void draw() = 0;
    void die() { if (!dead) { dead = true; sfx(S_DIE); if (score > best) { best = score; hs_put(id, best); } } }
    void ctext(const char* t0, int y, uint16_t col, float sz = 1.0f) {
        char t[96]; fold_ascii(t0, t, sizeof(t));
        s->setTextSize(sz); s->setTextColor(col);
        s->setCursor((W - s->textWidth(t)) / 2, y); s->print(t);
    }
    void overlay(const char* a, const char* b) {
        const int ox = (W - 200) / 2, oy = H > 240 ? (H - 64) / 2 - 10 : 84;
        s->fillRoundRect(ox, oy, 200, 64, 8, C(0, 0, 0));
        s->drawRoundRect(ox, oy, 200, 64, 8, C(255, 255, 255));
        ctext(a, oy + 10, C(255, 230, 120), 1.5f);
        ctext(b, oy + 38, C(200, 210, 225), 1.0f);
    }
};

// ============================================================================
//  1) RAN SAN MOI - vuot de doi huong. Luoi 26x18, o 12 px.
// ============================================================================
struct Snake : Game {
    static const int COLS = 26, ROWS = 18, CS = 12, OX = 4, OY = 24, MAXL = COLS * ROWS;
    uint8_t bx[MAXL], by[MAXL];
    int len = 0, dir = 0, ndir = 0, fx = 0, fy = 0, tx0 = 0, ty0 = 0;
    uint32_t acc = 0;
    bool started = false;

    void place_food() {
        for (int tries = 0; tries < 200; tries++) {
            fx = random(COLS); fy = random(ROWS);
            bool ok = true;
            for (int i = 0; i < len; i++) if (bx[i] == fx && by[i] == fy) { ok = false; break; }
            if (ok) return;
        }
    }
    void reset() override {
        len = 3; for (int i = 0; i < 3; i++) { bx[i] = 8 - i; by[i] = 9; }
        dir = ndir = 0; score = 0; dead = false; started = false; acc = 0;
        place_food();
    }
    void step() {
        dir = ndir;
        static const int DX[4] = {1, 0, -1, 0}, DY[4] = {0, 1, 0, -1};
        int nx = bx[0] + DX[dir], ny = by[0] + DY[dir];
        bool eat = (nx == fx && ny == fy);
        if (nx < 0 || ny < 0 || nx >= COLS || ny >= ROWS) { die(); return; }
        for (int i = 0; i < len - (eat ? 0 : 1); i++) if (bx[i] == nx && by[i] == ny) { die(); return; }
        if (eat && len < MAXL) len++;
        for (int i = len - 1; i > 0; i--) { bx[i] = bx[i - 1]; by[i] = by[i - 1]; }
        bx[0] = nx; by[0] = ny;
        if (eat) { score += 10; place_food(); sfx(S_EAT); }
    }
    void update(const In& in, uint32_t dt) override {
        if (dead) { if (in.pressed && !in.hud) reset(); return; }
        if (in.pressed && !in.hud) { tx0 = in.sx; ty0 = in.sy; }
        if (in.down && !in.hud) {
            int dx = in.x - tx0, dy = in.y - ty0;
            if (abs(dx) > 14 || abs(dy) > 14) {
                int nd = abs(dx) > abs(dy) ? (dx > 0 ? 0 : 2) : (dy > 0 ? 1 : 3);
                if (nd != (dir + 2) % 4 && nd != ndir) { ndir = nd; sfx(S_TAP); }
                tx0 = in.x; ty0 = in.y; started = true;
            }
        }
        if (!started) return;
        int iv = 175 - min(score, 600) / 10 * 1; if (iv < 80) iv = 80;
        acc += dt;
        while (acc >= (uint32_t)iv && !dead) { acc -= iv; step(); }
    }
    void draw() override {
        s->fillRect(0, 20, 320, 220, C(22, 70, 40));
        for (int r = 0; r < ROWS; r++) for (int c = (r & 1); c < COLS; c += 2) s->fillRect(OX + c * CS, OY + r * CS, CS, CS, C(28, 82, 48));
        blit(s, OX + fx * CS, OY + fy * CS, SPR_APPLE, 6, 6, C(240, 60, 50), 2);
        s->fillRect(OX + fx * CS + 6, OY + fy * CS, 2, 2, C(80, 200, 70));
        for (int i = len - 1; i >= 0; i--) {
            int k = i == 0 ? 0 : 1;
            uint16_t col = i == 0 ? C(255, 214, 80) : (i & 1 ? C(80, 210, 110) : C(60, 180, 95));
            blit(s, OX + bx[i] * CS, OY + by[i] * CS, k ? SPR_BODY : SPR_HEAD, 6, 6, col, 2);
        }
        if (!started && !dead) overlay("Ran san moi", "Vuot de bat dau");
        if (dead) { char b[40]; snprintf(b, sizeof(b), "Diem %d  Cao nhat %d", score, best); overlay("Het game", b); }
    }
};

// ============================================================================
//  2) XEP HINH - 7 khoi luu bang 7 mask 16-bit (4x4), xoay bang thuat toan
// ============================================================================
struct Tetris : Game {
    static const int COLS = 10, ROWS = 20;
    static const int B_L = 0, B_R = 1, B_ROT = 2, B_DN = 3;
    int CS = 10, FX = 110, FY = 30; int R[4][4]; bool land = true;
    uint8_t board[ROWS][COLS];
    uint16_t cur = 0; int cid = 0, px = 3, py = 0, nid = 0, lines = 0, level = 1;
    uint32_t acc = 0, rep = 0;
    bool started = false, sd_block = false;      // sd_block: sau khi khoi khoa, phai tha nut Xuong roi bam lai moi roi nhanh tiep
    void layout() {                                   // ngang 320x240 / doc 240x320
        land = W > H;
        if (land) {
            CS = 10; FX = 110; FY = 30;
            const int bx[4] = {6, 56, 216, 266};
            for (int k = 0; k < 4; k++) { R[k][0] = bx[k]; R[k][1] = 160; R[k][2] = 46; R[k][3] = 64; }
        } else {
            CS = 12; FX = (W - COLS * CS) / 2; FY = 26;
            const int bw = W / 4;
            for (int k = 0; k < 4; k++) { R[k][0] = k * bw + 3; R[k][1] = H - 52; R[k][2] = bw - 6; R[k][3] = 48; }
        }
    }
    static uint16_t base(int id) {
        static const uint16_t M[7] = {0x0F00, 0x6600, 0x4E00, 0x6C00, 0xC600, 0x8E00, 0x2E00};   // I O T S Z J L
        return M[id];
    }
    static uint16_t rotcw(uint16_t m) {
        uint16_t r = 0;
        for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++)
            if (m & (0x8000 >> ((3 - x) * 4 + y))) r |= (0x8000 >> (y * 4 + x));
        return r;
    }
    bool fits(uint16_t m, int x, int y) {
        for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++)
            if (m & (0x8000 >> (j * 4 + i))) {
                int bx = x + i, by = y + j;
                if (bx < 0 || bx >= COLS || by >= ROWS) return false;
                if (by >= 0 && board[by][bx]) return false;
            }
        return true;
    }
    void spawn() {
        cid = nid; nid = random(7);
        cur = base(cid); px = 3; py = (cid == 0) ? -1 : 0;
        if (!fits(cur, px, py)) die();
    }
    void reset() override {
        layout();
        memset(board, 0, sizeof(board)); score = 0; lines = 0; level = 1; dead = false; acc = 0; started = false;
        nid = random(7); spawn();
    }
    void lock() {
        for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++)
            if (cur & (0x8000 >> (j * 4 + i))) { int bx = px + i, by = py + j; if (by >= 0 && by < ROWS && bx >= 0 && bx < COLS) board[by][bx] = cid + 1; }
        int cleared = 0;
        for (int y = ROWS - 1; y >= 0; y--) {
            bool full = true; for (int x = 0; x < COLS; x++) if (!board[y][x]) { full = false; break; }
            if (full) { cleared++; for (int k = y; k > 0; k--) memcpy(board[k], board[k - 1], COLS); memset(board[0], 0, COLS); y++; }
        }
        if (cleared) { static const int PT[5] = {0, 100, 300, 500, 800}; score += PT[cleared] * level; lines += cleared; level = 1 + lines / 10; sfx(S_LINE); } else sfx(S_LOCK);
        sd_block = true;                              // giu tay tren nut Xuong thi khoi ke tiep KHONG bi roi nhanh theo
        spawn();
    }
    bool move(int dx, int dy) { if (fits(cur, px + dx, py + dy)) { px += dx; py += dy; return true; } return false; }
    void rotate() {
        if (cid == 1) return;
        uint16_t r = rotcw(cur);
        static const int K[5] = {0, -1, 1, -2, 2};
        for (int k = 0; k < 5; k++) if (fits(r, px + K[k], py)) { cur = r; px += K[k]; return; }
    }
    bool btn(int b, int x, int y) { return inR(x, y, R[b][0], R[b][1], R[b][2], R[b][3]); }
    void update(const In& in, uint32_t dt) override {
        if (dead) { if (in.pressed && !in.hud) reset(); return; }
        uint32_t now = millis();
        bool softdrop = false;
        if (in.pressed && !in.hud) {
            started = true;
            if (btn(B_L, in.x, in.y)) { if (move(-1, 0)) sfx(S_TAP); rep = now + 220; }
            else if (btn(B_R, in.x, in.y)) { if (move(1, 0)) sfx(S_TAP); rep = now + 220; }
            else if (btn(B_ROT, in.x, in.y)) { rotate(); sfx(S_ROT); }
        }
        if (in.down && !in.hud) {
            if (now > rep && btn(B_L, in.x, in.y)) { if (move(-1, 0)) sfx(S_TAP); rep = now + 90; }
            else if (now > rep && btn(B_R, in.x, in.y)) { if (move(1, 0)) sfx(S_TAP); rep = now + 90; }
            if (btn(B_DN, in.x, in.y)) softdrop = true;
        }
        if (!softdrop) sd_block = false;
        if (!started) return;
        int iv = 700 - level * 55; if (iv < 100) iv = 100;
        acc += dt;
        for (;;) {
            int st = (softdrop && !sd_block) ? (iv < 90 ? iv : 90) : iv;   // roi nhanh vua phai (truoc day 45 ms)
            if (dead || acc < (uint32_t)st) break;
            acc -= st;
            if (!move(0, 1)) lock(); else if (softdrop && !sd_block) score += 1;
        }
    }
    void cell(int x, int y, int c, int sz) {
        static const uint16_t PAL[7] = {C(0, 220, 230), C(250, 210, 40), C(170, 80, 220), C(70, 200, 80), C(235, 70, 70), C(60, 100, 235), C(250, 150, 40)};
        uint16_t col = PAL[(c - 1) % 7];
        s->fillRect(x, y, sz, sz, col);
        s->drawFastHLine(x, y, sz, C(255, 255, 255)); s->drawFastVLine(x, y, sz, C(255, 255, 255));   // mep sang kieu NES
        s->drawFastHLine(x, y + sz - 1, sz, C(0, 0, 0)); s->drawFastVLine(x + sz - 1, y, sz, C(0, 0, 0));
    }
    void drawbtn(int b, const char* t) {
        s->fillRoundRect(R[b][0], R[b][1], R[b][2], R[b][3], 10, C(44, 52, 70));
        s->drawRoundRect(R[b][0], R[b][1], R[b][2], R[b][3], 10, C(110, 125, 160));
        s->setTextSize(land ? 1.5f : 1.3f); s->setTextColor(C(255, 255, 255));
        s->setCursor(R[b][0] + (R[b][2] - s->textWidth(t)) / 2, R[b][1] + R[b][3] / 2 - s->fontHeight() / 2); s->print(t);
    }
    void draw() override {
        s->fillRect(0, 20, W, H - 20, C(14, 16, 26));
        s->fillRect(FX - 2, FY - 2, COLS * CS + 4, ROWS * CS + 4, C(90, 100, 130));
        s->fillRect(FX, FY, COLS * CS, ROWS * CS, C(8, 10, 16));
        for (int y = 0; y < ROWS; y++) for (int x = 0; x < COLS; x++) if (board[y][x]) cell(FX + x * CS, FY + y * CS, board[y][x], CS);
        if (!dead) for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++)
            if (cur & (0x8000 >> (j * 4 + i))) { int y = py + j; if (y >= 0) cell(FX + (px + i) * CS, FY + y * CS, cid + 1, CS); }
        s->setTextSize(1.0f); s->setTextColor(C(160, 175, 200));
        uint16_t nm = base(nid);
        if (land) {
            s->setCursor(224, 32); s->print("Tiep theo");
            for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) if (nm & (0x8000 >> (j * 4 + i))) cell(234 + i * 10, 50 + j * 10, nid + 1, 10);
            s->setCursor(224, 100); s->printf("Diem %d", score);
            s->setCursor(224, 116); s->printf("Dong %d", lines);
            s->setCursor(224, 132); s->printf("Cap  %d", level);
            s->setCursor(8, 32);  s->print("Cao nhat"); s->setCursor(8, 48); s->printf("%d", best);
        } else {
            const int rx = FX + COLS * CS + 8;
            s->setCursor(2, 30);  s->print("Ky luc"); s->setCursor(2, 46); s->printf("%d", best);
            s->setCursor(2, 90);  s->print("Diem");   s->setCursor(2, 106); s->printf("%d", score);
            s->setCursor(rx, 30); s->print("Tiep");
            for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) if (nm & (0x8000 >> (j * 4 + i))) cell(rx + i * 9, 48 + j * 9, nid + 1, 9);
            s->setCursor(rx, 100); s->print("Dong"); s->setCursor(rx, 116); s->printf("%d", lines);
            s->setCursor(rx, 150); s->print("Cap");  s->setCursor(rx, 166); s->printf("%d", level);
        }
        drawbtn(B_L, "<"); drawbtn(B_R, ">"); drawbtn(B_ROT, "Xoay"); drawbtn(B_DN, "Xuong");
        if (!started && !dead) overlay("Xep hinh", "Cham nut de bat dau");
        if (dead) { char b[40]; snprintf(b, sizeof(b), "Diem %d  Cao nhat %d", score, best); overlay("Het game", b); }
    }
};

// ============================================================================
struct Flappy : Game {
    static const int N = 3, PW = 40;
    int GAP = 80, SP = 150, GY = 216, BXP = 80;
    float by = 110, vy = 0, px[N]; int gapy[N]; bool passed[N];
    float scroll = 0, cloud = 0; bool started = false;
    int next_gap(int prev) { int hi = GY - GAP - 20; return constrain(prev + (int)random(-65, 66), 45, hi); }   // khe ke tiep lech vua phai so voi khe truoc
    void reset() override {
        GY = H - 24; GAP = (H > 240) ? 92 : 80; SP = (W > 300) ? 150 : 135; BXP = W / 4;
        by = GY / 2; vy = 0; score = 0; dead = false; started = false; scroll = 0;
        for (int i = 0; i < N; i++) { px[i] = W + 20 + i * SP; gapy[i] = (i == 0) ? (45 + (GY - GAP - 20 - 45) / 2) : next_gap(gapy[i - 1]); passed[i] = false; }
    }
    void update(const In& in, uint32_t dt) override {
        float d = dt / 1000.0f;
        cloud += 12 * d; scroll += (dead ? 0 : 100) * d;
        if (dead) { if (in.pressed && !in.hud) reset(); return; }
        if (in.pressed && !in.hud) { started = true; vy = -185; sfx(S_FLAP); }
        if (!started) { by = GY / 2 + 6 * sinf(millis() / 220.0f); return; }
        vy += 800 * d; if (vy > 360) vy = 360;
        by += vy * d;
        for (int i = 0; i < N; i++) {
            px[i] -= 100 * d;
            if (px[i] < -PW) { px[i] += N * SP; gapy[i] = next_gap(gapy[(i + N - 1) % N]); passed[i] = false; }
            if (!passed[i] && px[i] + PW < BXP) { passed[i] = true; score++; sfx(S_EAT); }
            if (BXP + 11 > px[i] && BXP - 11 < px[i] + PW && (by - 10 < gapy[i] || by + 10 > gapy[i] + GAP)) die();
        }
        if (by + 11 > GY || by < 22) die();
    }
    void draw() override {
        s->fillRect(0, 20, W, GY - 20, C(112, 200, 235));
        const int CW = W + 70;
        for (int i = 0; i < 3; i++) {                                    // may troi (tro nhin xa)
            int x = (int)(i * 130 - fmodf(cloud, (float)CW)); if (x < -60) x += CW;
            int cy = 60 + i * (H > 240 ? 50 : 28);
            s->fillRoundRect(x, cy, 56, 16, 8, C(255, 255, 255)); s->fillRoundRect(x + 12, cy - 8, 30, 16, 8, C(255, 255, 255));
        }
        for (int i = 0; i < N; i++) {                                    // ong
            int x = (int)px[i];
            s->fillRect(x, 20, PW, gapy[i], C(90, 200, 70)); s->fillRect(x - 3, gapy[i] - 12, PW + 6, 12, C(70, 170, 55));
            s->fillRect(x, gapy[i] + GAP, PW, GY - gapy[i] - GAP, C(90, 200, 70)); s->fillRect(x - 3, gapy[i] + GAP, PW + 6, 12, C(70, 170, 55));
            s->drawFastVLine(x + 4, 20, gapy[i] - 12, C(150, 235, 120)); s->drawFastVLine(x + 4, gapy[i] + GAP + 12, GY - gapy[i] - GAP - 12, C(150, 235, 120));
        }
        s->fillRect(0, GY, W, H - GY, C(222, 200, 130));                 // dat: gach 8px cuon ngang
        int off = (int)fmodf(scroll, 16);
        for (int x = -off; x < W; x += 16) s->fillRect(x, GY, 8, 6, C(120, 190, 60));
        s->drawFastHLine(0, GY + 6, W, C(90, 150, 40));
        int bxp = BXP - 12, byp = (int)by - 12;                          // chim: sprite 8x8 phong 3 lan
        blit(s, bxp, byp, SPR_BIRD, 8, 8, C(250, 210, 50), 3);
        s->fillRect(bxp + 14, byp + 6, 6, 6, C(255, 255, 255)); s->fillRect(bxp + 17, byp + 8, 3, 3, C(0, 0, 0));
        s->fillRect(bxp + 20, byp + 12, 7, 4, C(250, 110, 40));
        int wy = (vy < 0) ? 14 : 8; s->fillRoundRect(bxp + 2, byp + wy, 11, 6, 3, C(240, 170, 30));
        if (started) { char b[8]; snprintf(b, sizeof(b), "%d", score); ctext(b, 30, C(255, 255, 255), 2.5f); }
        if (!started && !dead) overlay("Chim bay", "Cham de vo canh");
        if (dead) { char b[40]; snprintf(b, sizeof(b), "Diem %d  Cao nhat %d", score, best); overlay("Het game", b); }
    }
};

// ============================================================================
struct Breakout : Game {
    static const int MAXC = 10, MAXR = 8, BH = 10, BX0 = 4, BY0 = 32, PH = 8;
    int COLS = 10, ROWS = 6, BW = 29, PY = 222;
    uint8_t bricks[MAXR][MAXC];
    float bx = 160, by = 210, vx = 0, vy = 0, pad = 160; int pw = 56, lives = 3, level = 1, left = 0; bool launched = false;
    void layout() {
        COLS = (W >= 300) ? 10 : 7; ROWS = (H > 240) ? 8 : 6;
        BW = (W - 2 * BX0 - (COLS - 1) * 2) / COLS; PY = H - 18;
    }
    void build() {
        left = 0;
        for (int r = 0; r < MAXR; r++) for (int c = 0; c < MAXC; c++) bricks[r][c] = 0;
        for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) {
            bool on = true;
            if (level % 3 == 2) on = ((r + c) & 1) == 0;            // man 2: ban co
            else if (level % 3 == 0) on = (c > 0 && c < COLS - 1) || r < 2;   // man 3: khung
            bricks[r][c] = on ? 1 : 0; left += on;
        }
    }
    void serve() { launched = false; vx = vy = 0; bx = pad; by = PY - 6; }
    void reset() override { layout(); score = 0; lives = 3; level = 1; dead = false; pw = (W >= 300) ? 56 : 50; pad = W / 2.0f; build(); serve(); }
    void update(const In& in, uint32_t dt) override {
        float d = dt / 1000.0f;
        if (dead) { if (in.pressed && !in.hud) reset(); return; }
        if (in.down && !in.hud) pad = constrain((float)in.x, pw / 2.0f, W - pw / 2.0f);
        if (!launched) {
            bx = pad;
            if (in.pressed && !in.hud) { launched = true; sfx(S_TAP); float sp = 170 + level * 15; vx = sp * 0.35f; vy = -sp * 0.94f; }
            return;
        }
        float sp = sqrtf(vx * vx + vy * vy);
        bx += vx * d;
        if (bx < 4) { bx = 4; vx = fabsf(vx); } else if (bx > W - 4) { bx = W - 4; vx = -fabsf(vx); }
        // gach: tach truc x roi truc y
        int c = (int)((bx - BX0) / (BW + 2)), r = (int)((by - BY0) / (BH + 2));
        if (r >= 0 && r < ROWS && c >= 0 && c < COLS && bricks[r][c]) { bricks[r][c] = 0; left--; score += 10 * (ROWS - r); vx = -vx; sfx(S_BRICK); }
        by += vy * d;
        if (by < 24) { by = 24; vy = fabsf(vy); }
        r = (int)((by - BY0) / (BH + 2)); c = (int)((bx - BX0) / (BW + 2));
        if (r >= 0 && r < ROWS && c >= 0 && c < COLS && bricks[r][c]) { bricks[r][c] = 0; left--; score += 10 * (ROWS - r); vy = -vy; sfx(S_BRICK); }
        // thanh do: goc bat phu thuoc vi tri trung
        if (vy > 0 && by + 4 >= PY && by - 4 <= PY + PH && bx > pad - pw / 2 - 4 && bx < pad + pw / 2 + 4) {
            float t = (bx - pad) / (pw / 2.0f); t = constrain(t, -1.0f, 1.0f);
            if (sp < 160) sp = 160;
            vx = sp * 0.85f * t; vy = -sqrtf(fmaxf(sp * sp - vx * vx, 1.0f)); by = PY - 5; sfx(S_PADDLE);
        }
        if (by > H + 4) { lives--; if (lives <= 0) die(); else { serve(); sfx(S_LIFE); } }
        if (left <= 0) { level++; score += 100; if (pw > 36) pw -= 4; build(); serve(); sfx(S_LEVEL); }
    }
    void draw() override {
        s->fillRect(0, 20, W, H - 20, C(12, 14, 28));
        static const uint16_t RC[6] = {C(235, 70, 70), C(245, 140, 50), C(245, 215, 60), C(90, 200, 90), C(70, 160, 235), C(160, 100, 235)};
        for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) if (bricks[r][c]) {
            int x = BX0 + c * (BW + 2), y = BY0 + r * (BH + 2);
            s->fillRoundRect(x, y, BW, BH, 2, RC[r % 6]); s->drawFastHLine(x + 2, y + 1, BW - 4, C(255, 255, 255));
        }
        s->fillRoundRect((int)pad - pw / 2, PY, pw, PH, 4, C(220, 228, 245));
        s->fillCircle((int)bx, (int)by, 4, C(255, 255, 255));
        s->setTextSize(1.0f); s->setTextColor(C(170, 180, 200));
        char hb[32]; snprintf(hb, sizeof(hb), "Mang %d  Man %d", lives, level);
        s->setCursor(W - 5 - s->textWidth(hb), 5); s->print(hb);
        if (!launched && !dead) overlay(level == 1 && score == 0 ? "Pha gach" : "San sang", "Keo de di chuyen, cham de tha bong");
        if (dead) { char b[40]; snprintf(b, sizeof(b), "Diem %d  Cao nhat %d", score, best); overlay("Het game", b); }
    }
};

// ============================================================================
//  CAC TRO CHOI DOC (sprite 240x320): 2048, Nhay cao, Dua xe, Ban may bay
// ============================================================================
static const int NGAMES = 8, FIRST_PORTRAIT = 5;     // tro 1..4 (Xep hinh, Chim bay, Pha gach, 2048) choi duoc ca ngang va doc
static inline bool flex_game(int id) { return id >= 1 && id <= 4; }

// ---- 5) 2048 - vuot de tron cac o ----
struct G2048 : Game {
    int g[4][4];
    bool started = false, won = false, merged = false;
    void spawn() {
        int cells[16], n = 0;
        for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) if (!g[r][c]) cells[n++] = r * 4 + c;
        if (!n) return;
        int k = cells[random(n)];
        g[k / 4][k % 4] = (random(10) == 0) ? 4 : 2;
    }
    void reset() override { memset(g, 0, sizeof(g)); score = 0; dead = false; started = false; won = false; spawn(); spawn(); }
    static void at(int dir, int i, int k, int& r, int& c) {
        switch (dir) { case 0: r = i; c = k; break; case 1: r = i; c = 3 - k; break; case 2: r = k; c = i; break; default: r = 3 - k; c = i; break; }
    }
    bool slide(int dir) {
        bool moved = false;
        for (int i = 0; i < 4; i++) {
            int v[4], n = 0;
            for (int k = 0; k < 4; k++) { int r, c; at(dir, i, k, r, c); if (g[r][c]) v[n++] = g[r][c]; }
            int o[4] = {0, 0, 0, 0}, m = 0;
            for (int k = 0; k < n; k++) {
                if (k + 1 < n && v[k] == v[k + 1]) { o[m++] = v[k] * 2; score += v[k] * 2; merged = true; if (v[k] * 2 == 2048) won = true; k++; }
                else o[m++] = v[k];
            }
            for (int k = 0; k < 4; k++) { int r, c; at(dir, i, k, r, c); if (g[r][c] != o[k]) moved = true; g[r][c] = o[k]; }
        }
        return moved;
    }
    bool can_move() {
        for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) {
            if (!g[r][c]) return true;
            if (c < 3 && g[r][c] == g[r][c + 1]) return true;
            if (r < 3 && g[r][c] == g[r + 1][c]) return true;
        }
        return false;
    }
    void update(const In& in, uint32_t) override {
        if (dead) { if (in.pressed && !in.hud) reset(); return; }
        if (in.released && !in.hud) {
            int dx = in.x - in.sx, dy = in.y - in.sy;
            if (abs(dx) >= 22 || abs(dy) >= 22) {
                int dir = abs(dx) > abs(dy) ? (dx > 0 ? 1 : 0) : (dy > 0 ? 3 : 2);
                merged = false;
                if (slide(dir)) {
                    started = true; spawn(); sfx(merged ? S_EAT : S_TAP);
                    if (won) { won = false; toast = millis() + 2200; sfx(S_HI); }
                    if (!can_move()) die();
                }
            }
        }
    }
    void draw() override {
        static const uint16_t PAL[12] = {C(205, 193, 180), C(238, 228, 218), C(237, 224, 200), C(242, 177, 121), C(245, 149, 99), C(246, 124, 95),
                                         C(246, 94, 59), C(237, 207, 114), C(237, 204, 97), C(237, 200, 80), C(237, 197, 63), C(237, 194, 46)};
        const bool land = W > H;
        const int step = land ? 46 : 53, cs = land ? 42 : 48, pd = land ? 4 : 5, BS = 4 * step + (land ? 4 : 8);
        const int OX = land ? 14 : (W - BS) / 2, OY = land ? 20 + (H - 20 - BS) / 2 : 70;
        s->fillRect(0, 20, W, H - 20, C(30, 32, 44));
        char b[32]; snprintf(b, sizeof(b), "Cao nhat %d", best > score ? best : score);
        if (land) {
            const int px0 = OX + BS + 14;
            s->setTextSize(1.0f); s->setTextColor(C(170, 180, 200));
            s->setCursor(px0, 40); s->print("Cao nhat"); s->setCursor(px0, 58); s->printf("%d", best > score ? best : score);
            s->setCursor(px0, 100); s->print("Diem"); s->setCursor(px0, 118); s->printf("%d", score);
            s->setTextColor(C(140, 150, 175)); s->setCursor(px0, 170); s->print("Vuot de"); s->setCursor(px0, 186); s->print("doi cac o");
        } else ctext(b, 36, C(170, 180, 200), 1.0f);
        s->fillRoundRect(OX, OY, BS, BS, 8, C(90, 80, 110));
        for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) {
            int x = OX + pd + c * step, y = OY + pd + r * step, v = g[r][c];
            int lg = 0; for (int t = v; t > 1; t >>= 1) lg++;
            s->fillRoundRect(x, y, cs, cs, 5, v ? PAL[min(lg, 11)] : C(60, 56, 82));
            if (v) {
                char t[8]; snprintf(t, sizeof(t), "%d", v);
                float sz = land ? (v < 100 ? 1.7f : v < 1000 ? 1.4f : 1.0f) : (v < 100 ? 2.0f : v < 1000 ? 1.6f : 1.2f);
                s->setTextSize(sz); s->setTextColor(v <= 4 ? C(110, 100, 90) : C(255, 255, 255));
                s->setCursor(x + (cs - s->textWidth(t)) / 2, y + (cs - s->fontHeight()) / 2); s->print(t);
            }
        }
        if (!land) ctext("Vuot de doi cac o", 300, C(140, 150, 175), 1.0f);
        if (!started && !dead) overlay("2048", "Vuot de choi");
        if (dead) { char t[40]; snprintf(t, sizeof(t), "Diem %d  Cao nhat %d", score, best); overlay("Het game", t); }
    }
};

// ---- 6) NHAY CAO - keo ngon tay trai/phai, tu nhay len cac bac ----
struct Jumper : Game {
    static const int N = 9, PWD = 44, PHT = 8;
    float x = 0, y = 0, vy = 0, height = 0, plx[N], ply[N];
    bool started = false;
    float top() { float t = ply[0]; for (int i = 1; i < N; i++) if (ply[i] < t) t = ply[i]; return t; }
    void reset() override {
        score = 0; dead = false; started = false; height = 0;
        ply[0] = H - 40; plx[0] = W / 2 - PWD / 2;
        for (int i = 1; i < N; i++) { ply[i] = ply[i - 1] - random(45, 76); plx[i] = random(0, W - PWD); }
        x = W / 2; y = ply[0] - 12; vy = -520;
    }
    void update(const In& in, uint32_t dt) override {
        float d = dt / 1000.0f;
        if (dead) { if (in.pressed && !in.hud) reset(); return; }
        if (!started) { if (in.pressed && !in.hud) started = true; return; }
        if (in.down && !in.hud) { float f = 30 * d; if (f > 1) f = 1; x += ((float)in.x - x) * f; }
        float py = y;
        vy += 1000 * d; y += vy * d;
        if (vy > 0) for (int i = 0; i < N; i++)
            if (x + 10 > plx[i] && x - 10 < plx[i] + PWD && y + 12 >= ply[i] && py + 12 <= ply[i] + 3) { vy = -520; y = ply[i] - 12; sfx(S_TAP); break; }
        const float lim = H * 0.4f;
        if (y < lim) {
            float dy = lim - y; y = lim; height += dy;
            for (int i = 0; i < N; i++) ply[i] += dy;
            score = (int)(height / 10);
        }
        for (int i = 0; i < N; i++) if (ply[i] > H + 10) {
            int extra = min(score / 20, 30);
            ply[i] = top() - random(45, 76 + extra); plx[i] = random(0, W - PWD);
        }
        if (y > H + 14) die();
    }
    void draw() override {
        for (int i = 0; i < 6; i++) s->fillRect(0, 20 + i * ((H - 20) / 6 + 1), W, (H - 20) / 6 + 1, C(96 + i * 6, 176 + i * 4, 232));
        for (int i = 0; i < N; i++) {
            int px = (int)plx[i], py = (int)ply[i];
            if (py < 20 || py > H) continue;
            s->fillRoundRect(px, py, PWD, PHT, 3, C(90, 200, 70)); s->drawFastHLine(px + 3, py + 1, PWD - 6, C(160, 240, 130));
        }
        int bx = (int)x - 12, by = (int)y - 12;
        blit(s, bx, by, SPR_BIRD, 8, 8, C(250, 210, 50), 3);
        s->fillRect(bx + 14, by + 6, 6, 6, C(255, 255, 255)); s->fillRect(bx + 17, by + 8, 3, 3, C(0, 0, 0));
        s->fillRect(bx + 20, by + 12, 7, 4, C(250, 110, 40));
        if (!started && !dead) overlay("Nhay cao", "Cham de bat dau, keo trai/phai");
        if (dead) { char t[40]; snprintf(t, sizeof(t), "Diem %d  Cao nhat %d", score, best); overlay("Het game", t); }
    }
};

// ---- 7) DUA XE - keo ngon tay de lai xe, tranh xe phia truoc ----
struct Racer : Game {
    static const int N = 5, CW = 26, CH = 44, RX = 20, RW = 200;
    float px = 0, ox[N], oy[N], scroll = 0, spawnT = 0, dist = 0;
    bool oa[N], started = false;
    int ocol[N];
    void reset() override {
        px = W / 2; scroll = 0; dist = 0; spawnT = 0.7f; score = 0; dead = false; started = false;
        for (int i = 0; i < N; i++) { oa[i] = false; ocol[i] = 0; ox[i] = oy[i] = 0; }
    }
    void update(const In& in, uint32_t dt) override {
        float d = dt / 1000.0f;
        if (dead) { if (in.pressed && !in.hud) reset(); return; }
        if (!started) { if (in.pressed && !in.hud) started = true; return; }
        if (in.down && !in.hud) { float f = 32 * d; if (f > 1) f = 1; px += ((float)in.x - px) * f; }
        px = constrain(px, (float)(RX + CW / 2 + 2), (float)(RX + RW - CW / 2 - 2));
        float spd = 150 + min(score, 400) * 0.6f;
        scroll += spd * d; dist += spd * d; score = (int)(dist / 40);
        spawnT -= d;
        if (spawnT <= 0) {
            for (int i = 0; i < N; i++) if (!oa[i]) {
                oa[i] = true; ox[i] = RX + 25 + random(4) * 50; oy[i] = -CH; ocol[i] = random(4);
                spawnT = (CH * 3.3f) / spd + random(0, 250) / 1000.0f; break;
            }
            if (spawnT <= 0) spawnT = 0.3f;
        }
        const float py = H - 70;
        for (int i = 0; i < N; i++) if (oa[i]) {
            oy[i] += (spd * 0.75f) * d;                   // xe phia truoc chay cham hon -> de ra xe nguoi choi dang vuot
            if (oy[i] > H + CH) { oa[i] = false; continue; }
            if (fabsf(px - ox[i]) < CW - 4 && fabsf(py - oy[i]) < CH - 6) { die(); return; }
        }
    }
    void car(int x, int y, uint16_t col) {
        s->fillRoundRect(x - 13, y - 22, 26, 44, 6, col);
        s->fillRect(x - 9, y - 10, 18, 10, C(150, 200, 230));
        s->fillRect(x - 9, y + 8, 18, 5, C(40, 50, 70));
        s->fillRect(x - 15, y - 16, 3, 10, C(20, 20, 20)); s->fillRect(x + 12, y - 16, 3, 10, C(20, 20, 20));
        s->fillRect(x - 15, y + 8, 3, 10, C(20, 20, 20)); s->fillRect(x + 12, y + 8, 3, 10, C(20, 20, 20));
    }
    void draw() override {
        s->fillRect(0, 20, W, H - 20, C(36, 110, 48));
        s->fillRect(RX, 20, RW, H - 20, C(58, 60, 68));
        s->fillRect(RX - 3, 20, 3, H - 20, C(235, 235, 235)); s->fillRect(RX + RW, 20, 3, H - 20, C(235, 235, 235));
        int off = (int)fmodf(scroll, 40);
        for (int l = 1; l < 4; l++) for (int yy = 20 - 40 + off; yy < H; yy += 40) s->fillRect(RX + l * 50 - 1, yy, 3, 20, C(235, 235, 235));
        for (int yy = 20 - 60 + (int)fmodf(scroll * 0.9f, 60); yy < H; yy += 60) { s->fillRect(6, yy, 8, 8, C(24, 80, 34)); s->fillRect(226, yy + 20, 8, 8, C(24, 80, 34)); }
        static const uint16_t CC[4] = {C(235, 70, 70), C(240, 170, 40), C(170, 90, 230), C(70, 190, 120)};
        for (int i = 0; i < N; i++) if (oa[i]) car((int)ox[i], (int)oy[i], CC[ocol[i]]);
        car((int)px, H - 70, C(60, 130, 240));
        if (!started && !dead) overlay("Dua xe", "Cham de bat dau, keo trai/phai");
        if (dead) { char t[40]; snprintf(t, sizeof(t), "Diem %d  Cao nhat %d", score, best); overlay("Het game", t); }
    }
};

// ---- 8) BAN MAY BAY - keo ngon tay de di chuyen, tu dong ban ----
struct Shooter : Game {
    static const int NE = 8, NB = 10;
    float px = 0, ex[NE], ey[NE], evy[NE], bx[NB], by[NB], fireT = 0, spawnT = 0, star = 0;
    int ehp[NE], lives = 3;
    bool ea[NE], ba[NB], started = false;
    void reset() override {
        px = W / 2; lives = 3; score = 0; dead = false; started = false; fireT = 0; spawnT = 0.6f;
        for (int i = 0; i < NE; i++) { ea[i] = false; ehp[i] = 1; ex[i] = ey[i] = evy[i] = 0; }
        for (int i = 0; i < NB; i++) { ba[i] = false; bx[i] = by[i] = 0; }
    }
    void hurt() { lives--; if (lives <= 0) die(); else sfx(S_LIFE); }
    void update(const In& in, uint32_t dt) override {
        float d = dt / 1000.0f;
        if (dead) { if (in.pressed && !in.hud) reset(); return; }
        if (!started) { if (in.pressed && !in.hud) started = true; return; }
        star += 60 * d;
        if (in.down && !in.hud) { float f = 34 * d; if (f > 1) f = 1; px += ((float)in.x - px) * f; }
        px = constrain(px, 18.0f, (float)(W - 18));
        const float sy = H - 50;
        fireT -= d;
        if (fireT <= 0) {
            for (int i = 0; i < NB; i++) if (!ba[i]) { ba[i] = true; bx[i] = px; by[i] = sy - 22; fireT = 0.22f; break; }
            if (fireT <= 0) fireT = 0.05f;
        }
        for (int i = 0; i < NB; i++) if (ba[i]) { by[i] -= 440 * d; if (by[i] < 22) ba[i] = false; }
        spawnT -= d;
        if (spawnT <= 0) {
            for (int i = 0; i < NE; i++) if (!ea[i]) {
                ea[i] = true; ex[i] = random(16, W - 16); ey[i] = 20;
                evy[i] = 60 + random(0, 50) + min(score, 500) / 8.0f;
                ehp[i] = (score > 150 && random(4) == 0) ? 2 : 1;
                break;
            }
            float iv = 1.1f - score / 600.0f; if (iv < 0.42f) iv = 0.42f;
            spawnT = iv;
        }
        for (int i = 0; i < NE; i++) if (ea[i]) {
            ey[i] += evy[i] * d;
            for (int j = 0; j < NB; j++) if (ba[j] && fabsf(bx[j] - ex[i]) < 14 && fabsf(by[j] - ey[i]) < 14) {
                ba[j] = false; ehp[i]--;
                if (ehp[i] <= 0) { ea[i] = false; score += 10; sfx(S_BRICK); }
                break;
            }
            if (!ea[i]) continue;
            if (ey[i] > H - 14) { ea[i] = false; hurt(); if (dead) return; continue; }
            if (fabsf(ex[i] - px) < 18 && fabsf(ey[i] - sy) < 20) { ea[i] = false; hurt(); if (dead) return; }
        }
    }
    void draw() override {
        s->fillRect(0, 20, W, H - 20, C(6, 8, 22));
        for (int i = 0; i < 24; i++) {
            int x = (i * 53) % W, y = 20 + (int)(fmodf(i * 37.0f + star * (0.5f + (i % 3) * 0.4f), H - 20));
            s->fillRect(x, y, 2, 2, C(150 + (i % 3) * 40, 160 + (i % 3) * 30, 220));
        }
        for (int i = 0; i < NB; i++) if (ba[i]) s->fillRect((int)bx[i] - 1, (int)by[i] - 6, 3, 11, C(255, 230, 90));
        for (int i = 0; i < NE; i++) if (ea[i]) {
            int x = (int)ex[i], y = (int)ey[i];
            uint16_t col = ehp[i] > 1 ? C(250, 150, 40) : C(220, 70, 110);
            s->fillTriangle(x - 13, y - 11, x + 13, y - 11, x, y + 13, col);
            s->fillRect(x - 4, y - 8, 8, 5, C(255, 255, 255));
        }
        const int sy = H - 50, x = (int)px;
        s->fillTriangle(x, sy - 22, x - 17, sy + 12, x + 17, sy + 12, C(90, 200, 250));
        s->fillTriangle(x, sy - 8, x - 6, sy + 12, x + 6, sy + 12, C(230, 245, 255));
        s->fillRect(x - 4, sy + 13, 8, 5 + (int)(millis() / 60 % 3), C(250, 150, 40));
        s->setTextSize(1.0f); s->setTextColor(C(255, 255, 255));
        s->setCursor(W - 64, 24); s->printf("Mang %d", lives);
        if (!started && !dead) overlay("Ban may bay", "Cham de bat dau, keo trai/phai");
        if (dead) { char t[40]; snprintf(t, sizeof(t), "Diem %d  Cao nhat %d", score, best); overlay("Het game", t); }
    }
};

// ============================================================================
//  Vong lap choi (chan cho den khi bam Back)
// ============================================================================
static void run_game(int id) {
    const bool portrait = flex_game(id) ? !(display_rotation() & 1) : id >= FIRST_PORTRAIT;
    const int SW = portrait ? 240 : 320, SH = portrait ? 320 : 240;
    Spr* spr = new Spr(&lcd);
    spr->setPsram(true); spr->setColorDepth(16);
    if (!spr->createSprite(SW, SH)) { delete spr; return; }
    Game* g = nullptr;
    switch (id) {
        case 0: g = new Snake(); break;   case 1: g = new Tetris(); break;   case 2: g = new Flappy(); break;   case 3: g = new Breakout(); break;
        case 4: g = new G2048(); break;   case 5: g = new Jumper(); break;   case 6: g = new Racer(); break;    default: g = new Shooter(); break;
    }
    snd_start();
    g->s = spr; g->W = SW; g->H = SH; g->id = id; g->best = hs_get(id); g->reset();
    spr->setFont(&lgfx::fonts::Font2);

    const int SNDX = SW - 58, PX0 = SNDX - 50;                   // vung nut Am thanh / Tam dung tren thanh tren
    In in; bool was = false, exit_req = false, paused = false;
    bool pend_press = false, pend_rel = false; int psx = 0, psy = 0, cx = 0, cy = 0;
    auto poll = [&]() {                                          // doc cam ung, giu lai su kien bam/nha giua 2 khung
        int16_t tx = 0, ty = 0; bool tp = false;
        if (!touch.read(&tx, &ty, &tp)) return;
        if (tp && !was) { pend_press = true; psx = tx; psy = ty; }
        if (tp) { cx = tx; cy = ty; }
        if (!tp && was) pend_rel = true;
        was = tp;
    };
    const uint32_t armed = millis() + 450;                       // bo qua cu cham vua chon tro
    uint32_t last = millis();
    while (!exit_req) {
        uint32_t t0 = millis();
        uint32_t dt = t0 - last; last = t0; if (dt > 60) dt = 60;
        poll();                                                  // + doc them trong luc cho khung sau: vuot nhanh khong con bi roi
        in.pressed = in.released = false;
        if (pend_press) { in.pressed = millis() > armed; in.sx = psx; in.sy = psy; in.hud = (psy < 22); }
        in.x = cx; in.y = cy;
        if (pend_rel) in.released = true;
        in.down = (was || pend_press) && millis() > armed;       // cu vuot ngan (bam + nha trong 1 khung) van tinh la dang cham 1 khung
        pend_press = pend_rel = false;
        if (in.released && in.hud) {
            if (in.x < 56) exit_req = true;
            else if (in.x >= SNDX) snd_toggle();
            else if (in.x >= PX0) paused = !paused;
        }
        if (paused) { if (in.pressed && !in.hud) paused = false; }       // cham vao man choi de tiep tuc
        else g->update(in, dt);
        if (g->score == 0) g->beaten = false;
        else if (!g->beaten && !g->dead && g->best > 0 && g->score > g->best) { g->beaten = true; g->toast = millis() + 2200; sfx(S_HI); }
        // ---- ve ----
        spr->fillRect(0, 0, SW, 20, C(10, 12, 18));
        spr->fillRoundRect(4, 2, 48, 16, 6, C(60, 66, 84));
        spr->setTextSize(1.0f); spr->setTextColor(C(255, 255, 255));
        spr->setCursor(10, 3); spr->print("< Back");
        char b[40];
        if (portrait) snprintf(b, sizeof(b), "Diem %d", g->score); else snprintf(b, sizeof(b), "%s  Diem %d", NAMES[id], g->score);
        spr->setTextColor(C(240, 220, 120)); spr->setCursor(portrait ? 58 : 70, 3); spr->print(b);
        spr->fillRoundRect(PX0 + 2, 2, 44, 16, 6, paused ? C(200, 150, 20) : C(60, 66, 84));
        if (paused) spr->fillTriangle(PX0 + 19, 4, PX0 + 19, 16, PX0 + 29, 10, C(255, 255, 255));
        else { spr->fillRect(PX0 + 18, 5, 4, 10, C(255, 255, 255)); spr->fillRect(PX0 + 26, 5, 4, 10, C(255, 255, 255)); }
        spr->fillRoundRect(SNDX + 6, 2, 48, 16, 6, s_snd_ok && s_snd_on ? C(40, 120, 70) : C(90, 60, 60));
        spr->setTextColor(C(255, 255, 255)); spr->setCursor(SNDX + 12, 3); spr->print(!s_snd_ok ? "Cam" : s_snd_on ? "Am: Bat" : "Am: Tat");
        g->draw();
        if (paused) g->overlay("Tam dung", "Cham man hinh de tiep tuc");
        else if (millis() < g->toast) {
            const int tx0 = (SW - 180) / 2;
            spr->fillRoundRect(tx0, 24, 180, 24, 8, C(200, 150, 20)); spr->drawRoundRect(tx0, 24, 180, 24, 8, C(255, 240, 160));
            spr->setTextSize(1.0f); spr->setTextColor(C(255, 255, 255)); spr->setCursor(tx0 + (180 - spr->textWidth("Ky luc moi!")) / 2, 28); spr->print("Ky luc moi!");
        }
        spr->pushSprite(0, 0);
        for (;;) { poll(); int w = 28 - (int)(millis() - t0); if (w <= 0) break; delay(w < 4 ? w : 4); }   // cho khung ke, van doc cam ung moi ~4 ms
        delay(1);
    }
    snd_stop();
    delete g;
    spr->deleteSprite(); delete spr;
}

}  // namespace

// ============================================================================
//  Menu (LVGL)
// ============================================================================
void GamesApp::onCreate() {}
void GamesApp::onDestroy() {}

void GamesApp::on_tile(lv_event_t* e) { gamesApp.start_id_ = (int)(intptr_t)lv_event_get_user_data(e); }

void GamesApp::refresh_best() {
    for (int i = 0; i < NGAMES; i++) if (best_lbl_[i]) lv_label_set_text_fmt(best_lbl_[i], "Cao nhat: %d", hs_get(i));
}

void GamesApp::onEnter() {
    start_id_ = -1;
    screen_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(screen_, lv_color_hex(0xE6EDF3), 0);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(screen_);
    wallpaper_create(screen_, wp_);                       // anh nen Home phia sau

    lv_obj_t* panel = lv_obj_create(screen_);              // nen mo giong ngan keo Home
    lv_obj_set_size(panel, screen_w() - 8, screen_h() - 64); lv_obj_set_pos(panel, 4, 60);
    lv_obj_set_style_bg_color(panel, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_50, 0);
    lv_obj_set_style_border_width(panel, 0, 0);
    lv_obj_set_style_radius(panel, 14, 0);
    lv_obj_set_style_pad_all(panel, 0, 0);
    lv_obj_add_flag(panel, LV_OBJ_FLAG_SCROLLABLE);               // 8 tro: cuon doc trong khung
    lv_obj_set_scroll_dir(panel, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_pad_bottom(panel, 8, 0);

    lv_obj_t* btn = lv_btn_create(screen_);
    lv_obj_set_size(btn, 64, 28); lv_obj_set_pos(btn, 4, 28);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x000000), 0); lv_obj_set_style_bg_opa(btn, LV_OPA_40, 0);
    lv_obj_set_style_radius(btn, 14, 0); lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_t* bl = lv_label_create(btn);
    lv_label_set_text(bl, LV_SYMBOL_LEFT " Back");
    lv_obj_set_style_text_color(bl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(bl);
    lv_obj_add_event_cb(btn, [](lv_event_t*) { closeApp(); }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* title = lv_label_create(screen_);
    lv_label_set_text(title, "Giải trí");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_color(title, lv_color_hex(0x000000), 0); lv_obj_set_style_bg_opa(title, LV_OPA_40, 0);
    lv_obj_set_style_radius(title, 10, 0); lv_obj_set_style_pad_hor(title, 12, 0); lv_obj_set_style_pad_ver(title, 3, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 28);

    static const uint32_t COL[NGAMES] = {0x238636, 0x8957E5, 0x1F6FEB, 0xDA3633, 0xD29922, 0x0E8A8A, 0x6E7681, 0xBC4C9B};
    static const char* SYM[NGAMES] = {LV_SYMBOL_SHUFFLE, LV_SYMBOL_LIST, LV_SYMBOL_UP, LV_SYMBOL_STOP, LV_SYMBOL_PLUS, LV_SYMBOL_UPLOAD, LV_SYMBOL_GPS, LV_SYMBOL_EJECT};
    for (int i = 0; i < NGAMES; i++) {
        int c = i % 2, r = i / 2;
        lv_obj_t* t = lv_btn_create(panel);
        const int tw = (screen_w() - 24) / 2;                        // 2 cot theo chieu rong man hinh (ngang 148, doc 108)
        lv_obj_set_size(t, tw, 74);
        lv_obj_set_pos(t, 4 + c * (tw + 8), 4 + r * 82);
        lv_obj_set_style_bg_opa(t, LV_OPA_80, 0);
        lv_obj_set_style_radius(t, 12, 0);
        lv_obj_set_style_bg_color(t, lv_color_hex(COL[i]), 0);
        lv_obj_set_style_shadow_width(t, 0, 0);
        lv_obj_t* ic = lv_label_create(t);
        lv_label_set_text(ic, SYM[i]);
        lv_obj_set_style_text_font(ic, &vi_font_16, 0);
        lv_obj_align(ic, LV_ALIGN_TOP_MID, 0, 4);
        lv_obj_t* nm = lv_label_create(t);
        lv_label_set_text(nm, NAMES_VI[i]);
        lv_obj_set_style_text_font(nm, &vi_font_14, 0);
        lv_obj_align(nm, LV_ALIGN_CENTER, 0, 8);
        best_lbl_[i] = lv_label_create(t);
        lv_obj_set_style_text_font(best_lbl_[i], &vi_font_12, 0);
        lv_obj_set_style_text_opa(best_lbl_[i], LV_OPA_80, 0);
        lv_obj_align(best_lbl_[i], LV_ALIGN_BOTTOM_MID, 0, -3);
        if (i >= FIRST_PORTRAIT) {                                      // nhan "Doc": tro nay choi o man hinh doc
            lv_obj_t* tag = lv_label_create(t);
            lv_label_set_text(tag, "Dọc");
            lv_obj_set_style_text_font(tag, &vi_font_10, 0);
            lv_obj_set_style_text_opa(tag, LV_OPA_70, 0);
            lv_obj_align(tag, LV_ALIGN_TOP_RIGHT, 0, -2);
        }
        lv_obj_add_event_cb(t, on_tile, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    refresh_best();
}

void GamesApp::onExit() {
    start_id_ = -1;
    for (int i = 0; i < NGAMES; i++) best_lbl_[i] = nullptr;
    if (screen_) { lv_obj_del(screen_); screen_ = nullptr; }
    wallpaper_free(wp_);
}

void GamesApp::onUpdate() {
    if (start_id_ < 0) return;
    int id = start_id_; start_id_ = -1;
    const int prev_rot = display_rotation();                            // game ve truc tiep len man hinh -> ep dung huong trong luc choi, xong tra lai huong cu
    const bool want_portrait = id >= FIRST_PORTRAIT;                    // tro doc -> man hinh doc, tro ngang -> man hinh ngang
    const int need_rot = flex_game(id) ? prev_rot : (want_portrait ? ((prev_rot & 1) ? 0 : prev_rot) : ((prev_rot & 1) ? prev_rot : 1));   // Xep hinh/Chim bay/Pha gach/2048: giu nguyen huong dang dung
    if (need_rot != prev_rot) display_set_rotation(need_rot);
    run_game(id);                                                       // choi xong / Back -> ve menu
    if (need_rot != prev_rot) display_set_rotation(prev_rot);
    if (screen_) { refresh_best(); lv_obj_invalidate(screen_); lv_obj_invalidate(lv_layer_top()); lv_refr_now(NULL); }
}
