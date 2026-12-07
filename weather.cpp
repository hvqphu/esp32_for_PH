#include "display.h"
#include "weather.h"
#include "location.h"
#include "tls_psram.h"
#include "applog.h"
#include "config.h"
#include "wifi_manager.h"
#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <time.h>
#include <cstdio>
#include <cstring>
#include <math.h>
#include "vi_font.h"

WeatherApp weatherApp;

// ============================================================
// Đồng bộ giữa task fetch (core 0) và LVGL (core 1)
// ============================================================
static portMUX_TYPE g_wd_mux = portMUX_INITIALIZER_UNLOCKED;

static lv_obj_t* screen_       = nullptr;
static lv_obj_t* city_label_   = nullptr;
static lv_obj_t* weather_info_ = nullptr;
static lv_obj_t* clock_lbl_    = nullptr;
static lv_obj_t* date_lbl_[3]  = {nullptr};
static lv_obj_t* temp_lbl_     = nullptr;
static lv_obj_t* icon_main_    = nullptr;
static lv_obj_t* card_[4]      = {nullptr};
static lv_obj_t* card_day_[4]  = {nullptr};
static lv_obj_t* card_icon_[4] = {nullptr};
static lv_obj_t* card_temp_[4] = {nullptr};
static int       last_key_     = -1;

static uint32_t last_fetch_ms = 0;
#define WEATHER_REFRESH_MS  (15UL * 60UL * 1000UL)

// ============================================================
// Bảng thành phố
// ============================================================

// ============================================================
// Âm lịch
// ============================================================
static int jd_from_date(int dd, int mm, int yy) {
    int a = (14 - mm) / 12, y = yy + 4800 - a, m = mm + 12 * a - 3;
    int jd = dd + (153 * m + 2) / 5 + 365 * y + y / 4 - y / 100 + y / 400 - 32045;
    if (jd < 2299161) jd = dd + (153 * m + 2) / 5 + 365 * y + y / 4 - 32083;
    return jd;
}
static double new_moon(int k) {
    double T = k / 1236.85, T2 = T * T, T3 = T2 * T, dr = M_PI / 180;
    double Jd1 = 2415020.75933 + 29.53058868 * k + 0.0001178 * T2 - 0.000000155 * T3;
    Jd1 += 0.00033 * sin((166.56 + 132.87 * T - 0.009173 * T2) * dr);
    double M = 359.2242 + 29.10535608 * k - 0.0000333 * T2 - 0.00000347 * T3;
    double Mpr = 306.0253 + 385.81691806 * k + 0.0107306 * T2 + 0.00001236 * T3;
    double F = 21.2964 + 390.67050646 * k - 0.0016528 * T2 - 0.00000239 * T3;
    double C1 = (0.1734 - 0.000393 * T) * sin(M * dr) + 0.0021 * sin(2 * dr * M);
    C1 -= 0.4068 * sin(Mpr * dr) + 0.0161 * sin(dr * 2 * Mpr);
    C1 -= 0.0004 * sin(dr * 3 * Mpr);
    C1 += 0.0104 * sin(dr * 2 * F) - 0.0051 * sin(dr * (M + Mpr));
    C1 -= 0.0074 * sin(dr * (M - Mpr)) + 0.0004 * sin(dr * (2 * F + M));
    C1 -= 0.0004 * sin(dr * (2 * F - M)) - 0.0006 * sin(dr * (2 * F + Mpr));
    C1 += 0.0010 * sin(dr * (2 * F - Mpr)) + 0.0005 * sin(dr * (2 * Mpr + M));
    double dt = (T < -11) ? 0.001 + 0.000839 * T + 0.0002261 * T2 - 0.00000845 * T3 - 0.000000081 * T * T3
                          : -0.000278 + 0.000265 * T + 0.000262 * T2;
    return Jd1 + C1 - dt;
}
static int new_moon_day(int k, double tz) { return (int)(new_moon(k) + 0.5 + tz / 24); }
static int sun_longitude(int jdn, double tz) {
    double T = (jdn - 2451545.5 - tz / 24) / 36525, T2 = T * T, dr = M_PI / 180;
    double M = 357.52910 + 35999.05030 * T - 0.0001559 * T2 - 0.00000048 * T * T2;
    double L0 = 280.46645 + 36000.76983 * T + 0.0003032 * T2;
    double DL = (1.914600 - 0.004817 * T - 0.000014 * T2) * sin(dr * M);
    DL += (0.019993 - 0.000101 * T) * sin(dr * 2 * M) + 0.000290 * sin(dr * 3 * M);
    double L = (L0 + DL) * dr;
    L -= M_PI * 2 * (int)(L / (M_PI * 2));
    return (int)(L / M_PI * 6);
}
static int lunar_month11(int yy, double tz) {
    int off = jd_from_date(31, 12, yy) - 2415021;
    int k = (int)(off / 29.530588853);
    int nm = new_moon_day(k, tz);
    if (sun_longitude(nm, tz) >= 9) nm = new_moon_day(k - 1, tz);
    return nm;
}
static int leap_month_offset(int a11, double tz) {
    int k = (int)((a11 - 2415021.076998695) / 29.530588853 + 0.5);
    int last, i = 1, arc = sun_longitude(new_moon_day(k + i, tz), tz);
    do { last = arc; i++; arc = sun_longitude(new_moon_day(k + i, tz), tz); } while (arc != last && i < 14);
    return i - 1;
}
static void solar_to_lunar(int dd, int mm, int yy, int* ld, int* lm, int* ly) {
    const double tz = 7.0;
    int dayNumber = jd_from_date(dd, mm, yy);
    int k = (int)((dayNumber - 2415021.076998695) / 29.530588853);
    int monthStart = new_moon_day(k + 1, tz);
    if (monthStart > dayNumber) monthStart = new_moon_day(k, tz);
    int a11 = lunar_month11(yy, tz), b11 = a11;
    if (a11 >= monthStart) a11 = lunar_month11(yy - 1, tz);
    else b11 = lunar_month11(yy + 1, tz);
    *ld = dayNumber - monthStart + 1;
    int diff = (monthStart - a11) / 29;
    int m = diff + 11;
    if (b11 - a11 > 365) {
        int leap = leap_month_offset(a11, tz);
        if (diff >= leap) m = diff + 10;
    }
    if (m > 12) m -= 12;
    *lm = m;
    *ly = (m >= 11 && mm <= 2) ? yy - 1 : yy;
}

// ============================================================
// Font đồng hồ
// ============================================================
#if defined(LV_FONT_MONTSERRAT_40) && LV_FONT_MONTSERRAT_40
  #define CLOCK_FONT lv_font_montserrat_40
#elif defined(LV_FONT_MONTSERRAT_36) && LV_FONT_MONTSERRAT_36
  #define CLOCK_FONT lv_font_montserrat_36
#elif defined(LV_FONT_MONTSERRAT_32) && LV_FONT_MONTSERRAT_32
  #define CLOCK_FONT lv_font_montserrat_32
#else
  #define CLOCK_FONT vi_font_24
#endif
#if defined(LV_FONT_MONTSERRAT_32) && LV_FONT_MONTSERRAT_32
  #define TEMP_FONT lv_font_montserrat_32
#else
  #define TEMP_FONT vi_font_24
#endif

static const char* WDAY_FULL[7]  = {"Chủ Nhật", "Thứ Hai", "Thứ Ba", "Thứ Tư", "Thứ Năm", "Thứ Sáu", "Thứ Bảy"};
static const char* WDAY_SHORT[7] = {"CN", "T2", "T3", "T4", "T5", "T6", "T7"};

// ============================================================
// Icon thời tiết
// ============================================================
static lv_obj_t* shape(lv_obj_t* p, int x, int y, int w, int h, int radius, uint32_t col) {
    lv_obj_t* o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(col), 0);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}
static void draw_cloud(lv_obj_t* p, int s, int ox, int oy, uint32_t col) {
    shape(p, ox + s * 10 / 100, oy + s * 42 / 100, s * 34 / 100, s * 34 / 100, LV_RADIUS_CIRCLE, col);
    shape(p, ox + s * 30 / 100, oy + s * 22 / 100, s * 42 / 100, s * 42 / 100, LV_RADIUS_CIRCLE, col);
    shape(p, ox + s * 56 / 100, oy + s * 40 / 100, s * 34 / 100, s * 34 / 100, LV_RADIUS_CIRCLE, col);
    shape(p, ox + s * 22 / 100, oy + s * 50 / 100, s * 56 / 100, s * 26 / 100, 0, col);
}
static void draw_icon(lv_obj_t* box, int s, int code) {
    if (!box) return;
    lv_obj_clean(box);
    const uint32_t CLOUD = 0xE6EDF3, SUN = 0xFFC83D, RAIN = 0x58A6FF;
    if (code == 0) {
        shape(box, s * 18 / 100, s * 18 / 100, s * 64 / 100, s * 64 / 100, LV_RADIUS_CIRCLE, SUN);
    } else if (code == 1 || code == 2) {
        shape(box, s * 48 / 100, s * 2 / 100, s * 48 / 100, s * 48 / 100, LV_RADIUS_CIRCLE, SUN);
        draw_cloud(box, s, -s * 4 / 100, s * 12 / 100, CLOUD);
    } else if (code == 3) {
        draw_cloud(box, s, 0, 0, 0xB6C2CF);
    } else if (code == 45 || code == 48) {
        for (int i = 0; i < 3; i++) shape(box, s * 10 / 100, s * (28 + i * 22) / 100, s * 80 / 100, s * 8 / 100, 2, 0xB6C2CF);
    } else if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) {
        draw_cloud(box, s, 0, -s * 8 / 100, CLOUD);
        for (int i = 0; i < 3; i++) shape(box, s * (24 + i * 20) / 100, s * 66 / 100, 2, s * 24 / 100, 1, RAIN);
    } else if ((code >= 71 && code <= 77) || code == 85 || code == 86) {
        draw_cloud(box, s, 0, -s * 8 / 100, CLOUD);
        for (int i = 0; i < 3; i++) shape(box, s * (24 + i * 20) / 100, s * 74 / 100, 4, 4, LV_RADIUS_CIRCLE, 0xFFFFFF);
    } else if (code >= 95) {
        draw_cloud(box, s, 0, -s * 8 / 100, 0xB6C2CF);
        lv_obj_t* b = lv_label_create(box);
        lv_label_set_text(b, LV_SYMBOL_CHARGE);
        lv_obj_set_style_text_color(b, lv_color_hex(SUN), 0);
        lv_obj_set_style_text_font(b, &vi_font_12, 0);
        lv_obj_set_pos(b, s * 38 / 100, s * 58 / 100);
    } else {
        draw_cloud(box, s, 0, 0, CLOUD);
    }
}
static lv_obj_t* make_icon_box(lv_obj_t* parent, int x, int y, int s) {
    lv_obj_t* b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, s, s);
    lv_obj_set_pos(b, x, y);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    return b;
}
static const char* wcode_desc(int w) {
    if (w == 0) return "Trời quang";
    if (w == 1) return "Ít mây";
    if (w == 2) return "Trời có mây";
    if (w == 3) return "Nhiều mây";
    if (w == 45 || w == 48) return "Sương mù";
    if (w >= 51 && w <= 57) return "Mưa phùn";
    if (w >= 61 && w <= 67) return "Mưa";
    if (w >= 71 && w <= 77) return "Tuyết";
    if (w >= 80 && w <= 82) return "Mưa rào";
    if (w >= 95) return "Giông bão";
    return "Không rõ";
}

// ============================================================
// Màu nền
// ============================================================
#define WEATHER_USE_GRADIENT 0
static uint32_t bg_for(int code, bool day) {
    if (code >= 95) return 0x1A1A24;
    if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) return day ? 0x3C4F63 : 0x26323F;
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return 0x6F8399;
    if (code == 45 || code == 48) return 0x7D8791;
    if (code == 3) return day ? 0x6B7C8C : 0x2E3744;
    if (code == 2) return day ? 0x4A7FB5 : 0x1B2A4A;
    return day ? 0x2F80ED : 0x0F1E45;
}
static void apply_bg(uint32_t base) {
    if (!screen_) return;
    lv_color_t top = lv_color_hex(base);
    lv_obj_set_style_bg_color(screen_, top, 0);
#if WEATHER_USE_GRADIENT
    lv_color_t bot = lv_color_mix(lv_color_black(), top, 90);
    lv_obj_set_style_bg_grad_color(screen_, bot, 0);
    lv_obj_set_style_bg_grad_dir(screen_, LV_GRAD_DIR_VER, 0);
#endif
    lv_color_t card = lv_color_mix(lv_color_white(), top, 60);
    for (int i = 0; i < 4; i++) if (card_[i]) lv_obj_set_style_bg_color(card_[i], card, 0);
}


// ============================================================
// Canh nen minh hoa (ve bang hinh co ban cua LVGL, ~30 doi tuong, do mo thap de chu van doc duoc)
// ============================================================
static lv_obj_t* scene_ = nullptr;
static int       scene_key_ = -1;
static lv_obj_t* sshape(int x, int y, int w, int h, int r, uint32_t col, lv_opa_t opa) {
    lv_obj_t* o = shape(scene_, x, y, w, h, r, col);
    lv_obj_set_style_bg_opa(o, opa, 0);
    return o;
}
static void scene_cloud(int ox, int oy, int s, uint32_t col, lv_opa_t opa) {
    sshape(ox + s * 10 / 100, oy + s * 42 / 100, s * 34 / 100, s * 34 / 100, LV_RADIUS_CIRCLE, col, opa);
    sshape(ox + s * 30 / 100, oy + s * 22 / 100, s * 42 / 100, s * 42 / 100, LV_RADIUS_CIRCLE, col, opa);
    sshape(ox + s * 56 / 100, oy + s * 40 / 100, s * 34 / 100, s * 34 / 100, LV_RADIUS_CIRCLE, col, opa);
    sshape(ox + s * 22 / 100, oy + s * 50 / 100, s * 56 / 100, s * 26 / 100, s * 12 / 100, col, opa);
}
static void scene_sun(int cx, int cy, int r) {
    sshape(cx - r * 2, cy - r * 2, r * 4, r * 4, LV_RADIUS_CIRCLE, 0xFFE08A, LV_OPA_10);     // quang
    sshape(cx - r * 3 / 2, cy - r * 3 / 2, r * 3, r * 3, LV_RADIUS_CIRCLE, 0xFFE08A, LV_OPA_20);
    sshape(cx - r, cy - r, r * 2, r * 2, LV_RADIUS_CIRCLE, 0xFFD54A, LV_OPA_80);
}
static void scene_moon(int cx, int cy, int r, uint32_t bg) {
    sshape(cx - r * 2, cy - r * 2, r * 4, r * 4, LV_RADIUS_CIRCLE, 0xFFF4C9, LV_OPA_10);
    sshape(cx - r, cy - r, r * 2, r * 2, LV_RADIUS_CIRCLE, 0xFFF4C9, LV_OPA_90);
    sshape(cx - r / 3, cy - r - r / 5, r * 2, r * 2, LV_RADIUS_CIRCLE, bg, LV_OPA_COVER);      // che 1 phan -> luoi liem
}
static void scene_stars() {
    static const int16_t P[14][2] = {{12,40},{40,30},{66,56},{96,28},{120,70},{150,36},{178,60},{206,26},{238,74},{20,100},{74,92},{132,112},{190,104},{250,120}};
    for (int i = 0; i < 14; i++) sshape(P[i][0] * 1 + 4, P[i][1] + 14, (i % 3 == 0) ? 3 : 2, (i % 3 == 0) ? 3 : 2, LV_RADIUS_CIRCLE, 0xFFFFFF, (lv_opa_t)(110 + (i % 4) * 30));
}
static void scene_rain(int n, uint32_t col) {
    static const int16_t X[18] = {6,28,50,72,94,116,138,160,182,204,226,248,270,292,16,60,150,250};
    static const int16_t Y[18] = {0,18,6,24,2,20,10,28,4,16,26,8,22,12,30,34,36,32};
    for (int i = 0; i < n && i < 18; i++) sshape(X[i] * 1 + 6 + (i % 2) * 4, 72 + Y[i] * 2 + (i % 3) * 6, 2, 14, 1, col, LV_OPA_60);
}
static void scene_snow(int n) {
    static const int16_t X[18] = {10,34,58,82,106,130,154,178,202,226,250,274,298,22,70,118,190,262};
    static const int16_t Y[18] = {0,24,10,30,4,26,14,34,6,20,32,12,28,18,40,44,38,42};
    for (int i = 0; i < n && i < 18; i++) sshape(X[i] * 1 + 4, 70 + Y[i] * 2 + (i % 3) * 5, (i % 2) ? 5 : 4, (i % 2) ? 5 : 4, LV_RADIUS_CIRCLE, 0xFFFFFF, LV_OPA_80);
}
static void build_scene(int code, bool day, uint32_t base) {
    if (!screen_) return;
    int key = code * 2 + (day ? 1 : 0);
    if (scene_ && key == scene_key_) return;
    scene_key_ = key;
    if (!scene_) {
        scene_ = lv_obj_create(screen_);
        lv_obj_remove_style_all(scene_);
        lv_obj_set_size(scene_, 320, 240);
        lv_obj_set_pos(scene_, screen_w() < screen_h() ? -70 : 0, 0);   // man doc 240 rong: dich canh ve sang trai de mat troi/may/mua nam trong man hinh
        lv_obj_clear_flag(scene_, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    } else lv_obj_clean(scene_);
    lv_obj_move_background(scene_);

    const bool rain = (code >= 51 && code <= 67) || (code >= 80 && code <= 82);
    const bool snow = (code >= 71 && code <= 77) || code == 85 || code == 86;
    const bool fog  = (code == 45 || code == 48);
    const bool thun = code >= 95;
    if (code == 0 || code == 1) {                                   // quang troi
        if (day) { scene_sun(296, 18, 30); scene_cloud(150, 118, 70, 0xFFFFFF, LV_OPA_30); scene_cloud(20, 136, 56, 0xFFFFFF, LV_OPA_20); }
        else     { scene_moon(292, 26, 22, base); scene_stars(); }
    } else if (code == 2) {                                         // co may
        if (day) scene_sun(290, 20, 26); else { scene_moon(292, 26, 18, base); scene_stars(); }
        scene_cloud(170, 104, 96, 0xFFFFFF, day ? LV_OPA_40 : LV_OPA_20);
        scene_cloud(16, 128, 70, 0xFFFFFF, day ? LV_OPA_30 : LV_OPA_20);
    } else if (fog) {                                               // suong mu
        for (int i = 0; i < 5; i++) sshape(i % 2 ? 40 : 0, 34 + i * 24, 280, 10, 5, 0xFFFFFF, LV_OPA_20 + (i % 2) * 10);
    } else if (thun) {                                              // giong bao
        scene_cloud(-6, -6, 150, 0x59606B, LV_OPA_70); scene_cloud(150, -10, 170, 0x4A505B, LV_OPA_70);
        scene_rain(12, 0x9CC8F5);
        static lv_point_t bolt[5] = {{14, 0}, {2, 22}, {12, 22}, {0, 50}, {24, 16}};
        lv_obj_t* l = lv_line_create(scene_);
        lv_line_set_points(l, bolt, 5);
        lv_obj_set_pos(l, 150, 62);
        lv_obj_set_style_line_width(l, 4, 0);
        lv_obj_set_style_line_color(l, lv_color_hex(0xFFE14A), 0);
        lv_obj_set_style_line_opa(l, LV_OPA_80, 0);
    } else if (rain) {                                              // mua
        scene_cloud(-8, -8, 150, 0x7D8794, LV_OPA_60); scene_cloud(140, -12, 180, 0x6C7683, LV_OPA_60);
        scene_rain(18, 0xBFE0FF);
    } else if (snow) {                                              // tuyet
        scene_cloud(-8, -8, 150, 0xDDE6EE, LV_OPA_50); scene_cloud(140, -12, 180, 0xCCD6E0, LV_OPA_50);
        scene_snow(18);
    } else {                                                        // nhieu may / khac
        scene_cloud(150, -4, 150, 0xFFFFFF, day ? LV_OPA_30 : LV_OPA_20);
        scene_cloud(-10, 20, 120, 0xFFFFFF, day ? LV_OPA_30 : LV_OPA_20);
        scene_cloud(40, 118, 110, 0xFFFFFF, day ? LV_OPA_20 : LV_OPA_10);
        scene_cloud(180, 112, 90, 0xFFFFFF, day ? LV_OPA_20 : LV_OPA_10);
    }
}

// ============================================================
// Đồng hồ / âm lịch
// ============================================================
static void update_clock(bool force) {
    if (!clock_lbl_) return;
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    if (t.tm_year <= 100) {
        if (force || last_key_ != -2) {
            lv_label_set_text(clock_lbl_, "--:--");
            lv_label_set_text(date_lbl_[0], "--");
            lv_label_set_text(date_lbl_[1], "--/--/----");
            lv_label_set_text(date_lbl_[2], "AL: --/--/----");
            last_key_ = -2;
        }
        return;
    }
    int key = t.tm_yday * 1440 + t.tm_hour * 60 + t.tm_min;
    if (!force && key == last_key_) return;
    last_key_ = key;
    char b[24];
    snprintf(b, sizeof(b), "%02d:%02d", t.tm_hour, t.tm_min);
    lv_label_set_text(clock_lbl_, b);
    lv_label_set_text(date_lbl_[0], WDAY_FULL[t.tm_wday % 7]);
    snprintf(b, sizeof(b), "%02d/%02d/%04d", t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);
    lv_label_set_text(date_lbl_[1], b);
    int ld = 0, lm = 0, ly = 0;
    solar_to_lunar(t.tm_mday, t.tm_mon + 1, t.tm_year + 1900, &ld, &lm, &ly);
    snprintf(b, sizeof(b), "AL: %02d/%02d/%04d", ld, lm, ly);
    lv_label_set_text(date_lbl_[2], b);
}

static void show_offline() {
    if (weather_info_) lv_label_set_text(weather_info_, "Không có\nkết nối internet");
    if (temp_lbl_) lv_label_set_text(temp_lbl_, "--°C");
    draw_icon(icon_main_, 38, 99);
    apply_bg(0x1B3A5C);
    for (int i = 0; i < 4; i++) {
        if (card_day_[i]) lv_label_set_text(card_day_[i], "--");
        if (card_temp_[i]) lv_label_set_text(card_temp_[i], "--°C");
        if (card_icon_[i]) lv_obj_clean(card_icon_[i]);
    }
}

// ============================================================
// Dữ liệu fetch
// ============================================================
struct WData {
    bool done = false;
    int  status = 0;
    float temp = 0, wind = 0;
    int hum = 0, wcode = 0, is_day = 1;
    int dcode[4] = {0}, mday[4] = {0}, wday[4] = {0};
    float dtemp[4] = {0};
    bool dvalid[4] = {false};
    char place[40] = "";
};

static WData          wd;
static WData          wd_pending;
static volatile bool  fetch_running = false;
static volatile bool  wd_ready      = false;
static TaskHandle_t   fetch_task_handle = nullptr;

// ============================================================
// Fetch task
// ============================================================
static void fetch_task(void*) {
    tls_psram_hook();                                 // https: mbedTLS dung PSRAM, khong ngon RAM trong
    LocInfo L; loc_resolve(&L);                       // GPS gan nhat -> IP -> mac dinh
    float lat = L.lat, lon = L.lon;
    Serial.printf("[Weather] vi tri %c: %.4f, %.4f (%s)\n", L.src, lat, lon, L.name);

    char url[400];
    snprintf(url, sizeof(url),
        "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
        "&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m,is_day"
        "&daily=weather_code,temperature_2m_max&forecast_days=5&timezone=auto", lat, lon);

    WData local;
    local.status = -2;
    strncpy(local.place, L.name, sizeof(local.place) - 1);

    // Thu toi da 3 lan (http thuong, khong TLS -> it ton RAM, on dinh hon)
    for (int attempt = 0; attempt < 3 && local.status != 200; attempt++) {
        if (attempt) vTaskDelay(pdMS_TO_TICKS(1200));
        if (!WifiMgr::isConnected()) { local.status = 0; break; }
        HTTPClient http;
        WiFiClientSecure sec;
        sec.setInsecure();
        const bool use_tls = (attempt != 1);   // lan 0,2: https; lan 1: http thuong
        String u = String(url);
        if (!use_tls) u.replace("https://", "http://");
        http.setTimeout(8000);
        http.setConnectTimeout(5000);
        http.setReuse(false);
        if (!(use_tls ? http.begin(sec, u) : http.begin(u))) { local.status = -2; continue; }
        http.addHeader("Accept", "application/json");
        int code = http.GET();
        Serial.printf("[Weather] try %d HTTP=%d heap=%u\n", attempt, code, (unsigned)ESP.getFreeHeap());
        local.status = code;      // >0: ma HTTP, <0: loi mang
        if (code == 200) {
            String payload = http.getString();
            JsonDocument doc;
            DeserializationError err = deserializeJson(doc, payload);
            if (err || payload.length() < 20) {
                Serial.printf("[Weather] parse err=%s len=%u\n", err.c_str(), (unsigned)payload.length());
                local.status = -100;   // loi JSON that su
            } else {
                local.temp   = doc["current"]["temperature_2m"]       | 0.0f;
                local.hum    = doc["current"]["relative_humidity_2m"] | 0;
                local.wcode  = doc["current"]["weather_code"]         | 0;
                local.wind   = doc["current"]["wind_speed_10m"]       | 0.0f;
                local.is_day = doc["current"]["is_day"]               | 1;
                for (int i = 0; i < 4; i++) {
                    int api_idx = i + 1;
                    const char* ds = doc["daily"]["time"][api_idx] | "";
                    local.dcode[i] = doc["daily"]["weather_code"][api_idx] | 0;
                    local.dtemp[i] = doc["daily"]["temperature_2m_max"][api_idx] | 0.0f;
                    int y = 0, m = 0, d = 0;
                    local.dvalid[i] = (sscanf(ds, "%d-%d-%d", &y, &m, &d) == 3);
                    if (local.dvalid[i]) {
                        struct tm tmv = {};
                        tmv.tm_year = y - 1900; tmv.tm_mon = m - 1;
                        tmv.tm_mday = d; tmv.tm_hour = 12;
                        mktime(&tmv);
                        local.mday[i] = d; local.wday[i] = tmv.tm_wday % 7;
                    }
                }
                local.status = 200;
            }
        }
        http.end();
        if (local.status == 200) applog_set("thời tiết", true, "ok");
        else applog_set("thời tiết", false, "lỗi %d (RAM %uKB)", local.status, (unsigned)(ESP.getMaxAllocHeap()/1024));
    }

    taskENTER_CRITICAL(&g_wd_mux);
    wd_pending = local;
    wd_ready   = true;
    taskEXIT_CRITICAL(&g_wd_mux);

    fetch_running     = false;
    fetch_task_handle = nullptr;
    vTaskDelete(NULL);
}

static void fetch_weather() {
    if (!weather_info_) return;
    if (!WifiMgr::isConnected()) { show_offline(); return; }

    static uint32_t stuck_since = 0;
    if (fetch_running) {
        if (stuck_since == 0) stuck_since = millis();
        if (millis() - stuck_since > 20000) {
            fetch_running = false;
            fetch_task_handle = nullptr;
            stuck_since = 0;
        } else {
            return;
        }
    }
    stuck_since = 0;

    lv_label_set_text(weather_info_, "Đang tải...");
    fetch_running = true;
    last_fetch_ms = millis();

    BaseType_t r = xTaskCreatePinnedToCore(
        fetch_task, "wfetch", 12288, NULL, 1, &fetch_task_handle, 0);
    if (r != pdPASS) {
        fetch_running = false;
        fetch_task_handle = nullptr;
        lv_label_set_text(weather_info_, "Lỗi bộ nhớ");
    }
}

static bool have_good = false;
static WData good_wd;
static void apply_weather() {
    if (!weather_info_) return;
    if (wd.status == 200) { good_wd = wd; have_good = true; }
    else if (have_good) { wd = good_wd; wd.status = 200; last_fetch_ms = millis() - WEATHER_REFRESH_MS + 30000; }  // giu du lieu cu, thu lai sau 30s
    if (wd.status != 200) {
        char buf[64];
        switch (wd.status) {
            case -100: snprintf(buf, sizeof(buf), "Lỗi dữ liệu\n(JSON)"); break;
            case -1: snprintf(buf, sizeof(buf), "Không có phản hồi\n(thử lại...)"); break;
            case -2: snprintf(buf, sizeof(buf), "Lỗi kết nối\n(begin)"); break;
            case 0:  snprintf(buf, sizeof(buf), "Không kết nối\n(WiFi?)"); break;
            default: snprintf(buf, sizeof(buf), "HTTP %d", wd.status); break;
        }
        lv_label_set_text(weather_info_, buf);
        last_fetch_ms = millis() - WEATHER_REFRESH_MS + 30000;
        return;
    }
    char buf[160];
    if (city_label_ && wd.place[0]) lv_label_set_text(city_label_, wd.place);
    snprintf(buf, sizeof(buf), "%s\nĐộ ẩm: %d%%\nGió: %d km/h",
             wcode_desc(wd.wcode), wd.hum, (int)(wd.wind + 0.5f));
    lv_label_set_text(weather_info_, buf);
    
    snprintf(buf, sizeof(buf), "%d°C", (int)(wd.temp + (wd.temp >= 0 ? 0.5f : -0.5f)));
    lv_label_set_text(temp_lbl_, buf);
    draw_icon(icon_main_, 38, wd.wcode);
    apply_bg(bg_for(wd.wcode, wd.is_day != 0));
    build_scene(wd.wcode, wd.is_day != 0, bg_for(wd.wcode, wd.is_day != 0));
    
    for (int i = 0; i < 4; i++) {
        if (wd.dvalid[i]) snprintf(buf, sizeof(buf), "%s %02d", WDAY_SHORT[wd.wday[i]], wd.mday[i]);
        else snprintf(buf, sizeof(buf), "--");
        lv_label_set_text(card_day_[i], buf);
        
        snprintf(buf, sizeof(buf), "%d°C", (int)(wd.dtemp[i] + (wd.dtemp[i] >= 0 ? 0.5f : -0.5f)));
        lv_label_set_text(card_temp_[i], buf);
        draw_icon(card_icon_[i], 24, wd.dcode[i]); 
    }
}

// ============================================================
// UI
// ============================================================
static lv_obj_t* make_lbl(lv_obj_t* p, const char* txt, const lv_font_t* f, uint32_t col, int x, int y) {
    lv_obj_t* l = lv_label_create(p);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    lv_obj_set_pos(l, x, y);
    // Ép khoảng cách dòng về 0
    lv_obj_set_style_text_line_space(l, 0, 0);
    return l;
}

static void back_btn_cb(lv_event_t*) {
    lv_async_call([](void*){ closeApp(); }, NULL);
}

static void create_ui() {
    screen_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(0x1B3A5C), 0);
    lv_obj_set_style_text_color(screen_, lv_color_hex(0xFFFFFF), 0);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(screen_);
    last_key_ = -1;

    lv_obj_t* btn = lv_btn_create(screen_);
    lv_obj_set_size(btn, 64, 24);
    lv_obj_set_pos(btn, 4, 26); 
    lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_t* bl = lv_label_create(btn);
    lv_label_set_text(bl, LV_SYMBOL_LEFT " Back");
    lv_obj_set_style_text_color(bl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(bl);
    lv_obj_add_event_cb(btn, back_btn_cb, LV_EVENT_CLICKED, NULL);

    const bool P = screen_h() > screen_w();          // man hinh doc 240x320
    // Đồng hồ và Nhiệt độ
    if (P) {
        clock_lbl_ = make_lbl(screen_, "--:--", &CLOCK_FONT, 0xFFFFFF, 10, 50);
        date_lbl_[0] = make_lbl(screen_, "--", &vi_font_14, 0xFFFFFF, 124, 52);
        date_lbl_[1] = make_lbl(screen_, "--/--/----", &vi_font_14, 0xFFFFFF, 124, 70);
        date_lbl_[2] = make_lbl(screen_, "AL: --/--/----", &vi_font_14, 0xFFFFFF, 124, 88);
        city_label_   = make_lbl(screen_, "...", &vi_font_24, 0xFFE9A8, 10, 118);
        icon_main_ = make_icon_box(screen_, 10, 152, 38);
        temp_lbl_  = make_lbl(screen_, "--°C", &TEMP_FONT, 0xFFFFFF, 56, 156);
        weather_info_ = make_lbl(screen_, "Đang tải...", &vi_font_14, 0xFFFFFF, 124, 120);
        lv_obj_set_width(weather_info_, 112);
        lv_obj_set_style_text_line_space(weather_info_, 2, 0);
    } else {
    clock_lbl_ = make_lbl(screen_, "--:--", &CLOCK_FONT, 0xFFFFFF, 12, 48);
    icon_main_ = make_icon_box(screen_, 172, 48, 38); // Icon nhích lên xíu cho đều
    temp_lbl_  = make_lbl(screen_, "--°C", &TEMP_FONT, 0xFFFFFF, 218, 52);

    // ĐẨY 2 Ô ĐỎ LÊN SÁT: Y = 88 (trước là 95)
    date_lbl_[0] = make_lbl(screen_, "--", &vi_font_14, 0xFFFFFF, 12, 88);
    date_lbl_[1] = make_lbl(screen_, "--/--/----", &vi_font_14, 0xFFFFFF, 12, 106); // 88 + 18
    date_lbl_[2] = make_lbl(screen_, "AL: --/--/----", &vi_font_14, 0xFFFFFF, 12, 124); // 106 + 18

    city_label_   = make_lbl(screen_, "...", &vi_font_14, 0xFFE9A8, 172, 88);
    weather_info_ = make_lbl(screen_, "Đang tải...", &vi_font_14, 0xFFFFFF, 172, 106);
    lv_obj_set_style_text_line_space(weather_info_, 0, 0); // Ép sát dòng
    }

    // 4 Ô DỰ BÁO: ngang Y = 158 (74x74); doc: 4 cot cao o duoi man hinh (54x136)
    const int CW = P ? 54 : 74, CH = P ? 136 : 74, CY = P ? 180 : 158, CSTEP = P ? 57 : 78;
    for (int i = 0; i < 4; i++) {
        int x = 6 + i * CSTEP;
        card_[i] = lv_obj_create(screen_);
        lv_obj_remove_style_all(card_[i]);
        lv_obj_set_size(card_[i], CW, CH);
        lv_obj_set_pos(card_[i], x, CY);
        lv_obj_set_style_radius(card_[i], 10, 0);
        lv_obj_set_style_bg_opa(card_[i], LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(card_[i], lv_color_hex(0x4F6C8F), 0);
        lv_obj_clear_flag(card_[i], LV_OBJ_FLAG_SCROLLABLE);

        card_day_[i] = lv_label_create(card_[i]);
        lv_label_set_text(card_day_[i], "--");
        lv_obj_set_style_text_font(card_day_[i], &vi_font_14, 0);
        lv_obj_align(card_day_[i], LV_ALIGN_TOP_MID, 0, P ? 10 : 5);

        card_icon_[i] = make_icon_box(card_[i], (CW - 24) / 2, P ? (CH - 24) / 2 : 26, 24);

        card_temp_[i] = lv_label_create(card_[i]);
        lv_label_set_text(card_temp_[i], "--°C");
        lv_obj_set_style_text_font(card_temp_[i], &vi_font_14, 0);
        lv_obj_align(card_temp_[i], LV_ALIGN_BOTTOM_MID, 0, P ? -10 : -5);
    }
    scene_ = nullptr; scene_key_ = -1;
    apply_bg(0x1B3A5C);
    build_scene(3, true, 0x1B3A5C);                  // luc chua co du lieu: troi nhieu may nhe
    update_clock(true);
}

// ============================================================
// App lifecycle
// ============================================================
void WeatherApp::onCreate()  {}
void WeatherApp::onDestroy() {}

void WeatherApp::onEnter() {
    create_ui();
    if (WifiMgr::isConnected()) fetch_weather();
    else show_offline();
}

void WeatherApp::onExit() {
    uint32_t t0 = millis();
    while (fetch_running && millis() - t0 < 12000) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    if (screen_) {
        lv_obj_del_async(screen_);
        screen_ = nullptr;
    }
    scene_ = nullptr; scene_key_ = -1;
    city_label_ = weather_info_ = clock_lbl_ = temp_lbl_ = icon_main_ = nullptr;
    for (int i = 0; i < 3; i++) date_lbl_[i] = nullptr;
    for (int i = 0; i < 4; i++) card_[i] = card_day_[i] = card_icon_[i] = card_temp_[i] = nullptr;
    last_key_ = -1;
}

void WeatherApp::onUpdate() {
    if (!screen_ || !weather_info_) return;
    update_clock(false);

    bool ready = false;
    taskENTER_CRITICAL(&g_wd_mux);
    if (wd_ready) {
        wd = wd_pending;
        wd_ready = false;
        ready = true;
    }
    taskEXIT_CRITICAL(&g_wd_mux);

    if (ready) apply_weather();

    if (millis() - last_fetch_ms > WEATHER_REFRESH_MS ||
        (last_fetch_ms == 0 && WifiMgr::isConnected())) {
        fetch_weather();
    }
}