#include "compass.h"
#include "applog.h"
#include "mpu9250.h"
#include "config.h"
#include "pins.h"
#include "baro.h"
#include "display.h"
#include "timesrc.h"
#include <Arduino.h>
#include <cstdio>
#include <math.h>
#include "vi_font.h"

CompassApp compassApp;

#define C_BG     0x0B0F14
#define C_RED    0xFF3B1F   // vong + kim + duong X (theo ban phac)
#define C_CORAL  0xFF5A64   // chu
#define C_GREEN  0xD4FF7A   // duong Y
#define C_BLUE   0x6CB8FF   // duong Z
#define C_LBL_Y  0x7EE787
#define C_LBL_Z  0x6CB8FF
#define C_DIM    0x8B949E

// Bo cuc 320x240 (thanh trang thai cao 26 px): cot trai 3 bieu do (Gia toc / Con quay / Tu truong), cot phai la ban + thong so
static int R_D = 80, R_X = 222, R_Y = 52;       // doi theo huong man hinh trong create_ui()
static int CX = R_D / 2, CY = R_D / 2;

void CompassApp::onCreate()  {}
void CompassApp::onDestroy() {}

void CompassApp::onExit() {
    if (screen_) { lv_obj_del(screen_); screen_ = nullptr; }
    for (int i = 0; i < 3; i++) { chart_[i] = nullptr; hdr_[i] = nullptr; for (int k = 0; k < 3; k++) ser_[i][k] = nullptr; }
    for (int i = 0; i < 6; i++) info_[i] = nullptr;
    ring_ = shaft_ = head_ = deg_lbl_ = nullptr;
}

void CompassApp::onEnter() {
    mpu_ok_ = mpu.begin();
    baro_ok_ = Baro::begin();
    cal_end_ms_ = 0; p_hpa_ = 0;
    if (!mpu_ok_) Serial.println("Compass: MPU9250 not found");
    applog_set("mpu", mpu_ok_, mpu_ok_ ? (mpu.hasMag() ? "ok (có la bàn)" : "ok (không có từ trường)") : "không tìm thấy");
    applog_set("bmp280", baro_ok_, baro_ok_ ? "ok" : "không tìm thấy");
    hx_ = 0; hy_ = 1;
    gps_start_ms_ = millis();
    gps_fallback_done_ = false;
    // GPS chi de lay do cao: dung UART neu GPS dang bat
    if (g_settings.gps_enabled && !Serial2) Serial2.begin(115200, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
    mag_ = mpu_ok_ && mpu.hasMag();
    create_ui();
}

static lv_obj_t* make_text(lv_obj_t* p, const char* t, const lv_font_t* f, uint32_t col) {
    lv_obj_t* l = lv_label_create(p);
    lv_label_set_text(l, t);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    return l;
}

void CompassApp::create_ui() {
    screen_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(C_BG), 0);
    lv_obj_set_style_text_color(screen_, lv_color_hex(0xF0F6FC), 0);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(screen_);

    const bool P = screen_h() > screen_w();          // man hinh doc 240x320: 3 bieu do xep doc, la ban + thong so o duoi
    if (P) { R_D = 72; R_X = 8; R_Y = 222; } else { R_D = 80; R_X = 222; R_Y = 52; }
    CX = R_D / 2; CY = R_D / 2;
    // Back + Calib (goc tren trai, tren cac bieu do)
    lv_obj_t* back = lv_btn_create(screen_);
    lv_obj_set_size(back, 60, 24);
    lv_obj_set_pos(back, 6, 28);
    lv_obj_set_style_radius(back, 12, 0);
    lv_obj_set_style_bg_color(back, lv_color_hex(0x161B22), 0);
    lv_obj_set_style_border_width(back, 1, 0);
    lv_obj_set_style_border_color(back, lv_color_hex(0x30363D), 0);
    lv_obj_set_style_shadow_width(back, 0, 0);
    lv_obj_t* bl = make_text(back, LV_SYMBOL_LEFT " Back", &vi_font_12, 0xF0F6FC);
    lv_obj_center(bl);
    lv_obj_add_event_cb(back, [](lv_event_t*) { lv_async_call([](void*) { closeApp(); }, NULL); }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* cal = lv_btn_create(screen_);
    lv_obj_set_size(cal, 60, 24);
    lv_obj_set_pos(cal, 72, 28);
    lv_obj_set_style_radius(cal, 12, 0);
    lv_obj_set_style_bg_color(cal, lv_color_hex(0x1F6FEB), 0);
    lv_obj_set_style_shadow_width(cal, 0, 0);
    lv_obj_t* cl = make_text(cal, "Calib", &vi_font_12, 0xFFFFFF);
    lv_obj_center(cl);
    lv_obj_add_event_cb(cal, on_calibrate, LV_EVENT_CLICKED, this);
    if (!mag_) lv_obj_add_flag(cal, LV_OBJ_FLAG_HIDDEN);          // khong co cam bien tu -> khong can hieu chuan
    lv_obj_t* ttl = make_text(screen_, "MPU", &vi_font_16, 0xF0F6FC);
    lv_obj_set_pos(ttl, P ? 150 : 148, 31);

    // Bieu do: moi o gom dong tieu de + so lieu, duoi la do thi 3 duong X (do) / Y (xanh la) / Z (xanh duong)
    const uint32_t cols[3] = {C_RED, C_GREEN, C_BLUE};
    const char* titles[3] = {"Gia tốc g", "Con quay /s", mag_ ? "Từ trường uT" : "Nghiêng (P/R)"};
    const int rng[3] = {200, 250, mag_ ? 100 : 90};              // gia toc nhan 100 de ra so nguyen
    const int py[3] = {54, 110, 166}, PH = 54, PW = P ? 232 : 208;
    for (int i = 0; i < 3; i++) {
        lv_obj_t* box = lv_obj_create(screen_);
        lv_obj_set_size(box, PW, PH);
        lv_obj_set_pos(box, P ? 4 : 4, py[i]);
        lv_obj_set_style_bg_color(box, lv_color_hex(0x121820), 0);
        lv_obj_set_style_border_width(box, 1, 0);
        lv_obj_set_style_border_color(box, lv_color_hex(0x222B36), 0);
        lv_obj_set_style_radius(box, 8, 0);
        lv_obj_set_style_pad_all(box, 0, 0);
        lv_obj_clear_flag(box, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
        lv_obj_t* t = make_text(box, titles[i], &vi_font_12, C_CORAL);
        lv_obj_set_pos(t, 6, 2);
        hdr_[i] = make_text(box, "", &vi_font_12, C_DIM);
        lv_obj_set_width(hdr_[i], 124);
        lv_obj_set_style_text_align(hdr_[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_pos(hdr_[i], PW - 130, 2);
        chart_[i] = lv_chart_create(box);
        lv_obj_set_size(chart_[i], PW - 8, PH - 22);
        lv_obj_set_pos(chart_[i], 3, 19);
        lv_chart_set_type(chart_[i], LV_CHART_TYPE_LINE);
        lv_chart_set_point_count(chart_[i], 60);
        lv_chart_set_range(chart_[i], LV_CHART_AXIS_PRIMARY_Y, -rng[i], rng[i]);
        lv_chart_set_div_line_count(chart_[i], 0, 0);
        lv_obj_set_style_bg_opa(chart_[i], LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(chart_[i], 0, 0);
        lv_obj_set_style_pad_all(chart_[i], 0, 0);
        lv_obj_set_style_size(chart_[i], 0, LV_PART_INDICATOR);
        lv_obj_set_style_line_width(chart_[i], 2, LV_PART_ITEMS);
        lv_obj_set_style_line_rounded(chart_[i], true, LV_PART_ITEMS);
        lv_obj_clear_flag(chart_[i], LV_OBJ_FLAG_CLICKABLE);
        for (int k = 0; k < ((i == 2 && !mag_) ? 2 : 3); k++) {
            ser_[i][k] = lv_chart_add_series(chart_[i], lv_color_hex(cols[k]), LV_CHART_AXIS_PRIMARY_Y);
            lv_chart_set_all_value(chart_[i], ser_[i][k], 0);
        }
    }

    // La ban: vong tron + N / S + kim + so do
    ring_ = lv_obj_create(screen_);
    lv_obj_set_size(ring_, R_D, R_D);
    lv_obj_set_pos(ring_, R_X, R_Y);
    lv_obj_set_style_radius(ring_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(ring_, 3, 0);
    lv_obj_set_style_border_color(ring_, lv_color_hex(C_RED), 0);
    lv_obj_set_style_bg_opa(ring_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(ring_, 0, 0);
    lv_obj_clear_flag(ring_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* nl = make_text(ring_, "N", &vi_font_12, C_CORAL);
    lv_obj_align(nl, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_t* sl = make_text(ring_, "S", &vi_font_12, C_CORAL);
    lv_obj_align(sl, LV_ALIGN_BOTTOM_MID, 0, 0);

    shaft_ = lv_line_create(screen_);
    lv_obj_set_size(shaft_, R_D, R_D);
    lv_obj_set_pos(shaft_, R_X, R_Y);
    lv_obj_set_style_line_width(shaft_, 3, 0);
    lv_obj_set_style_line_color(shaft_, lv_color_hex(C_RED), 0);
    lv_obj_set_style_line_rounded(shaft_, true, 0);
    head_ = lv_line_create(screen_);
    lv_obj_set_size(head_, R_D, R_D);
    lv_obj_set_pos(head_, R_X, R_Y);
    lv_obj_set_style_line_width(head_, 3, 0);
    lv_obj_set_style_line_color(head_, lv_color_hex(C_RED), 0);
    lv_obj_set_style_line_rounded(head_, true, 0);

    deg_lbl_ = make_text(screen_, "--", &vi_font_16, C_CORAL);
    lv_obj_set_width(deg_lbl_, 96);
    lv_obj_set_style_text_align(deg_lbl_, LV_TEXT_ALIGN_CENTER, 0);
    if (P) lv_obj_set_pos(deg_lbl_, R_X - 8, R_Y + R_D + 2); else lv_obj_set_pos(deg_lbl_, R_X - 8, R_Y + R_D + 1);

    // Thong so con lai: nghieng, nhiet do MPU / BMP, ap suat, do cao, |a|
    const char* init[6] = {"Nghiêng --", "T mpu --", "T bmp --", "Áp suất --", "Độ cao --", "|a| --"};
    for (int i = 0; i < 6; i++) {
        info_[i] = make_text(screen_, init[i], &vi_font_12, C_CORAL);
        lv_obj_set_width(info_[i], P ? 138 : 104);
        if (P) lv_obj_set_pos(info_[i], 98, 226 + i * 15);
        else   lv_obj_set_pos(info_[i], R_X - 8, R_Y + R_D + 22 + i * 13);
    }

    update_needle(0);
}

void CompassApp::update_needle(float heading) {
    // Kim chi huong BAC: quay nguoc voi huong dang quay cua thiet bi
    float a = -heading * (float)M_PI / 180.0f;
    float s = sinf(a), c = cosf(a);
    static lv_point_t sp[2], hp[3];
    const float L_HEAD = 28, L_TAIL = 18, H_LEN = 9, H_W = 0.5f;
    sp[0].x = CX - (int)(L_TAIL * s);            sp[0].y = CY + (int)(L_TAIL * c);
    sp[1].x = CX + (int)(L_HEAD * s);            sp[1].y = CY - (int)(L_HEAD * c);
    // dau mui ten: hai canh tu dinh
    float ba = a + (float)M_PI;                  // huong ve phia duoi tu dinh
    float s1 = sinf(ba - H_W), c1 = cosf(ba - H_W), s2 = sinf(ba + H_W), c2 = cosf(ba + H_W);
    hp[0].x = sp[1].x + (int)(H_LEN * s1); hp[0].y = sp[1].y - (int)(H_LEN * c1);
    hp[1] = sp[1];
    hp[2].x = sp[1].x + (int)(H_LEN * s2); hp[2].y = sp[1].y - (int)(H_LEN * c2);
    lv_line_set_points(shaft_, sp, 2);
    lv_line_set_points(head_, hp, 3);
}

void CompassApp::onUpdate() {
    if (!screen_) return;

    // doc GPS (de lay huong khi khong co la ban tu, va do cao du phong)
    while (Serial2.available()) gps_.encode((char)Serial2.read());
    timesrc_from_gps(gps_);          // khong co WiFi: lay gio tu GPS (tu han che tan suat)
    if (g_settings.gps_enabled && !gps_fallback_done_ && millis() - gps_start_ms_ > 4000 && gps_.charsProcessed() < 20) {
        gps_fallback_done_ = true;
        Serial2.begin(9600, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);   // thu toc do khac
    }

    static uint32_t last = 0;
    if (millis() - last < 60) return;
    last = millis();

    char b[48];
    static char prev_deg[24], prev_info[6][32], prev_hdr[3][40];
    auto set_if = [](lv_obj_t* o, char* prev, size_t n, const char* t) { if (strncmp(prev, t, n) != 0) { strncpy(prev, t, n - 1); prev[n - 1] = 0; lv_label_set_text(o, t); } };

    MpuData d; bool have = mpu_ok_ && mpu.read(&d);
    if (have && cal_end_ms_) mpu.calFeed(d);      // dang hieu chuan: nap mau tho

    if (have) {
        const float v[3][3] = {{d.accel_x * 100, d.accel_y * 100, d.accel_z * 100}, {d.gyro_x, d.gyro_y, d.gyro_z},
                               {mag_ ? d.mag_x : d.pitch, mag_ ? d.mag_y : d.roll, d.mag_z}};
        for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) if (ser_[i][k]) lv_chart_set_next_value(chart_[i], ser_[i][k], (lv_coord_t)v[i][k]);
        snprintf(b, sizeof(b), "%.2f %.2f %.2f", d.accel_x, d.accel_y, d.accel_z); set_if(hdr_[0], prev_hdr[0], sizeof(prev_hdr[0]), b);
        snprintf(b, sizeof(b), "%.0f %.0f %.0f", d.gyro_x, d.gyro_y, d.gyro_z);   set_if(hdr_[1], prev_hdr[1], sizeof(prev_hdr[1]), b);
        if (mag_) snprintf(b, sizeof(b), "%.0f %.0f %.0f", d.mag_x, d.mag_y, d.mag_z); else snprintf(b, sizeof(b), "%.0f %.0f", d.pitch, d.roll);
        set_if(hdr_[2], prev_hdr[2], sizeof(prev_hdr[2]), b);
        float g = sqrtf(d.accel_x * d.accel_x + d.accel_y * d.accel_y + d.accel_z * d.accel_z);
        snprintf(b, sizeof(b), "Nghiêng %.0f/%.0f", d.pitch, d.roll); set_if(info_[0], prev_info[0], sizeof(prev_info[0]), b);
        snprintf(b, sizeof(b), "T mpu %.1fC", d.temperature);         set_if(info_[1], prev_info[1], sizeof(prev_info[1]), b);
        snprintf(b, sizeof(b), "|a| %.2f g", g);                      set_if(info_[5], prev_info[5], sizeof(prev_info[5]), b);
    } else {
        set_if(info_[0], prev_info[0], sizeof(prev_info[0]), "Nghiêng --");
        set_if(info_[1], prev_info[1], sizeof(prev_info[1]), "T mpu --");
        set_if(info_[5], prev_info[5], sizeof(prev_info[5]), "|a| --");
    }

    // ---- Huong ----
    float hs = 0; bool got = false; const char* tag = "";
    if (cal_end_ms_) {
        int32_t left = (int32_t)(cal_end_ms_ - millis());
        if (left <= 0) {
            cal_end_ms_ = 0;
            set_if(deg_lbl_, prev_deg, sizeof(prev_deg), mpu.calFinish() ? "Đã lưu" : "Xoay thêm");
        } else { snprintf(b, sizeof(b), "Xoay 8: %ds", (int)((left + 999) / 1000)); set_if(deg_lbl_, prev_deg, sizeof(prev_deg), b); }
    } else if (have && mpu.hasMag()) {
        float r = mpu.headingFrom(d) * (float)M_PI / 180.0f;
        hx_ += (sinf(r) - hx_) * 0.2f;           // loc nhieu (trung binh vector)
        hy_ += (cosf(r) - hy_) * 0.2f;
        hs = atan2f(hx_, hy_) * 180.0f / (float)M_PI; got = true;
    } else if (gps_.course.isValid() && gps_.course.age() < 3000 && gps_.speed.isValid() && gps_.speed.kmph() > 2.0) {
        hs = gps_.course.deg(); tag = " GPS"; got = true;    // khong co la ban tu: dung huong di chuyen cua GPS
    }
    if (got) {
        if (hs < 0) hs += 360.0f;
        update_needle(hs);
        snprintf(b, sizeof(b), "%d" "\xC2\xB0%s", (int)(hs + 0.5f) % 360, tag);
        set_if(deg_lbl_, prev_deg, sizeof(prev_deg), b);
    } else if (!cal_end_ms_) {
        set_if(deg_lbl_, prev_deg, sizeof(prev_deg), !have ? "No MPU" : (mpu.hasMag() ? "--" : "GPS --"));
    }

    // ---- Ap suat / Do cao / nhiet do: BMP280 neu co, khong thi GPS ----
    static uint32_t last_baro = 0;
    static float t_bmp = 0;
    if (baro_ok_ && millis() - last_baro > 500) {
        last_baro = millis();
        float p, t;
        if (Baro::read(&p, &t)) {
            t_bmp = t;
            p_hpa_ = p_hpa_ ? p_hpa_ + (p - p_hpa_) * 0.3f : p;
            float a = Baro::altitude(p_hpa_, g_settings.sea_level_pressure_hpa);
            alt_m_ = (alt_m_ == 0) ? a : alt_m_ + (a - alt_m_) * 0.3f;
        }
    }
    if (baro_ok_ && p_hpa_ > 0) {
        snprintf(b, sizeof(b), "T bmp %.1fC", t_bmp);        set_if(info_[2], prev_info[2], sizeof(prev_info[2]), b);
        snprintf(b, sizeof(b), "%.1f hPa", p_hpa_);          set_if(info_[3], prev_info[3], sizeof(prev_info[3]), b);
        snprintf(b, sizeof(b), "Độ cao %.0f m", alt_m_);     set_if(info_[4], prev_info[4], sizeof(prev_info[4]), b);
    } else {
        set_if(info_[2], prev_info[2], sizeof(prev_info[2]), "T bmp --");
        float slp = g_settings.sea_level_pressure_hpa;
        if (slp > 800 && fabsf(slp - 1013.25f) > 0.01f) { snprintf(b, sizeof(b), "%.1f hPa", slp); set_if(info_[3], prev_info[3], sizeof(prev_info[3]), b); }
        else set_if(info_[3], prev_info[3], sizeof(prev_info[3]), "Áp suất --");
        if (gps_.altitude.isValid() && gps_.altitude.age() < 5000) { snprintf(b, sizeof(b), "Độ cao %.0f m", gps_.altitude.meters()); set_if(info_[4], prev_info[4], sizeof(prev_info[4]), b); }
        else set_if(info_[4], prev_info[4], sizeof(prev_info[4]), "Độ cao --");
    }
}

void CompassApp::on_calibrate(lv_event_t* e) {
    CompassApp* self = (CompassApp*)lv_event_get_user_data(e);
    if (!self || !self->mpu_ok_ || !mpu.hasMag()) return;
    mpu.calStart();
    self->cal_end_ms_ = millis() + 15000;     // 15 giay, khong chan giao dien
}
