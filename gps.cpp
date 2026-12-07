#include "location.h"
#include "display.h"
#include "gps.h"
#include "gpslog.h"
#include "timesrc.h"
#include "applog.h"
#include "pins.h"
#include "config.h"
#include "wifi_manager.h"
#include "mpu9250.h"
#include <Arduino.h>
#include <Preferences.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "vi_font.h"

GpsApp gpsApp;

// ---------- Nguon mem: ngu / danh thuc ----------
static void ubx_send(uint8_t cls, uint8_t id, const uint8_t* pl, uint16_t len) {
    uint8_t hdr[6] = {0xB5, 0x62, cls, id, (uint8_t)(len & 0xFF), (uint8_t)(len >> 8)};
    uint8_t a = 0, b = 0;
    for (int i = 2; i < 6; i++) { a += hdr[i]; b += a; }
    for (uint16_t i = 0; i < len; i++) { a += pl[i]; b += a; }
    Serial2.write(hdr, 6);
    if (len) Serial2.write(pl, len);
    Serial2.write(a); Serial2.write(b);
}
static void nmea_send(const char* body) {
    uint8_t cs = 0;
    for (const char* p = body; *p; p++) cs ^= (uint8_t)*p;
    char out[48];
    snprintf(out, sizeof(out), "$%s*%02X\r\n", body, cs);
    Serial2.write((const uint8_t*)out, strlen(out));
}

void gps_sleep() {
    static const uint32_t BAUDS[] = { 115200, 9600, 38400 };
    for (size_t k = 0; k < 3; k++) {
        Serial2.end();
        Serial2.begin(BAUDS[k], SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
        const uint8_t stop[4]  = {0x00, 0x00, 0x08, 0x00};                          // u-blox: CFG-RST dung GNSS co dieu khien
        const uint8_t pmreq[8] = {0x00,0x00,0x00,0x00, 0x02,0x00,0x00,0x00};       // u-blox: RXM-PMREQ backup (vo han)
        ubx_send(0x06, 0x04, stop, sizeof(stop));
        ubx_send(0x02, 0x41, pmreq, sizeof(pmreq));
        nmea_send("PMTK161,0");                                                   // MediaTek: standby
        Serial2.flush();
        delay(60);
    }
    Serial2.end();
    Serial.println("GPS: da gui lenh ngu");
}

void gps_wake() {
    static const uint32_t BAUDS[] = { 9600, 115200, 38400 };
    for (size_t k = 0; k < 3; k++) {
        Serial2.end();
        Serial2.begin(BAUDS[k], SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
        for (int i = 0; i < 8; i++) Serial2.write((uint8_t)0xFF);                  // hoat dong tren UART danh thuc module
        Serial2.flush();
        delay(80);
        const uint8_t start[4] = {0x00, 0x00, 0x09, 0x00};                          // u-blox: CFG-RST khoi dong GNSS
        ubx_send(0x06, 0x04, start, sizeof(start));
        nmea_send("PMTK353,1,1,0,0,0");                                           // MediaTek: GPS+GLONASS (khi dang standby, ky tu tren dua len)
        Serial2.flush();
        delay(60);
    }
    Serial2.end();
}


#define HDOP_GOOD       2.5f
#define HDOP_BAD        4.0f
#define SATS_GOOD       6
#define SATS_BAD        4
#define GOOD_CONFIRM_MS    3000
#define BAD_CONFIRM_MS     2000

#define GPS_BAUD_FAST 115200

// ---------- Luu / doc baud lan truoc (NVS) ----------
static uint32_t gps_baud_saved() { Preferences p; p.begin("gps", true); uint32_t b = p.getUInt("baud", 0); p.end(); return b; }
static void gps_baud_save(uint32_t b) {
    if (gps_baud_saved() == b) return;
    Preferences p; p.begin("gps", false); p.putUInt("baud", b); p.end();
}

void GpsApp::send_nmea(const char* body) {
    uint8_t cs = 0;
    for (const char* p = body; *p; p++) cs ^= (uint8_t)*p;
    char out[64];
    snprintf(out, sizeof(out), "$%s*%02X\r\n", body, cs);
    Serial2.write((const uint8_t*)out, strlen(out));
}

// true neu nhan duoc ky tu '$' (bat dau cau NMEA) trong timeout
bool GpsApp::gps_has_data(uint32_t timeout_ms) {
    while (Serial2.available()) Serial2.read();
    uint32_t t0 = millis();
    while (millis() - t0 < timeout_ms) {
        while (Serial2.available()) if (Serial2.read() == '$') return true;
        delay(5);
    }
    return false;
}

static int s_rx_pin = GPS_RX_PIN, s_tx_pin = GPS_TX_PIN;   // co the bi hoan doi tu dong neu day bi dao

void GpsApp::negotiate_baud() {
    max_hz_ = RATE_MAX_HZ;
    uint32_t BAUDS[3] = { 9600, 115200, 38400 };
    { uint32_t sv = gps_baud_saved();                       // baud tim thay lan truoc thu truoc -> vao nhanh hon
      if (sv == 115200) { BAUDS[0] = 115200; BAUDS[1] = 9600; } else if (sv == 38400) { BAUDS[0] = 38400; BAUDS[1] = 9600; BAUDS[2] = 115200; } }
    uint32_t found = 0;

    // Quet toc do baud; neu khong thay, thu lai voi RX/TX dao nguoc (day noi nham)
    for (int pass = 0; pass < 2 && !found; pass++) {
        if (pass == 1) {
            s_rx_pin = GPS_TX_PIN; s_tx_pin = GPS_RX_PIN;
            Serial2.end();
            Serial2.begin(GPS_BAUD_DEFAULT, SERIAL_8N1, s_rx_pin, s_tx_pin);
            Serial.println("GPS: thu dao chan RX/TX...");
        }
        for (size_t k = 0; k < sizeof(BAUDS) / sizeof(BAUDS[0]) && !found; k++) {
            Serial2.updateBaudRate(BAUDS[k]);
            if (gps_has_data(1100)) found = BAUDS[k];
        }
    }
    found_ = (found != 0);
    if (!found) {
        s_rx_pin = GPS_RX_PIN; s_tx_pin = GPS_TX_PIN;
        Serial2.end();
        Serial2.begin(GPS_BAUD_DEFAULT, SERIAL_8N1, s_rx_pin, s_tx_pin);
        max_hz_ = 2;
        Serial.println("GPS: khong thay du lieu o 9600/115200/38400 (kiem tra nguon, GND va day TX/RX)");
        applog_set("gps", false, "không tìm thấy");
        return;
    }
    applog_set("gps", true, "ok %u baud", (unsigned)found);
    Serial.printf("GPS: tim thay du lieu %u baud, RX=IO%d TX=IO%d%s\n", (unsigned)found, s_rx_pin, s_tx_pin,
                  (s_rx_pin != GPS_RX_PIN) ? " (ĐÃ ĐẢO CHÂN)" : "");

    if (found == 9600) {
        // Thu nang len 115200 de chay duoc 5 Hz
        uint8_t prt[28] = {
            0xB5, 0x62, 0x06, 0x00, 0x14, 0x00,
            0x01, 0x00, 0x00, 0x00,
            0xD0, 0x08, 0x00, 0x00,
            0x00, 0xC2, 0x01, 0x00,
            0x03, 0x00, 0x03, 0x00,
            0x00, 0x00, 0x00, 0x00,
            0x00, 0x00
        };
        uint8_t a = 0, b = 0;
        for (int i = 2; i < 26; i++) { a += prt[i]; b += a; }
        prt[26] = a; prt[27] = b;
        Serial2.write(prt, sizeof(prt));
        send_nmea("PMTK251,115200");
        Serial2.flush();
        delay(150);
        Serial2.updateBaudRate(GPS_BAUD_FAST);
        if (gps_has_data(1500)) { Serial.println("GPS: nang len 115200 baud OK"); gps_baud_save(GPS_BAUD_FAST); return; }
        Serial2.updateBaudRate(GPS_BAUD_DEFAULT);
        gps_baud_save(GPS_BAUD_DEFAULT);
        max_hz_ = 2;
        Serial.println("GPS: giu 9600 baud, toi da 2 Hz");
        return;
    }
    gps_baud_save(found);
    if (found < 38400) max_hz_ = 2;
}

void GpsApp::onCreate()  {}
void GpsApp::onDestroy() {}

void GpsApp::onExit() {
    gpslog_stop(); gpslog_session(false);
    total_save(true);
    timesrc_resync_wifi();           // roi app GPS: neu co WiFi thi dong bo lai NTP (WiFi uu tien)
    // Giu module GNSS va UART chay nen o 1 Hz de warm-start.
    if (!off_ && g_settings.gps_enabled) {
        apply_gps_rate(RATE_MIN_HZ);
        while (Serial2.available()) Serial2.read();
    }
    off_ = false;
    if (screen_) { lv_obj_del(screen_); screen_ = nullptr; }
    info_ = nullptr;
    rate_label_ = nullptr;
    quality_label_ = nullptr;
    slp_label_ = nullptr;
    speed_lbl_ = status_lbl_ = lat_val_ = lon_val_ = dt_lbl_ = nullptr;
    seg_ready_ = false;
    for (int d = 0; d < 3; d++) for (int k = 0; k < 7; k++) seg_[d][k] = nullptr;
    total_lbl_ = trip_lbl_ = avg_lbl_ = max_lbl_ = alt_lbl_ = marker_ = nullptr;
    sky_plot_ = nullptr; for (int i = 0; i < 20; i++) sky_dot_[i] = nullptr; n_sat_ = n_tmp_ = 0;
}

void GpsApp::onEnter() {
    off_ = !g_settings.gps_enabled;
    if (off_) {
        // GPS tat: giu nguyen giao dien, chi bao trong o toc do
        create_ui();
        for (int d = 0; d < 3; d++) for (int k = 0; k < 7; k++) if (seg_[d][k]) lv_obj_add_flag(seg_[d][k], LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(speed_lbl_, LV_SYMBOL_GPS "  GPS đang tắt");
        lv_obj_clear_flag(speed_lbl_, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(status_lbl_, "Bật: Cài đặt > Không dây");
        return;
    }
    // Khong reset GNSS khi vao lai app; module van duoc giu hoat dong o nen.
    Serial2.begin(GPS_BAUD_DEFAULT, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
    gpslog_session(true);
    current_hz_ = RATE_MIN_HZ;               // bat dau 1 Hz
    last_rate_change_ms_ = millis();
    good_signal_ms_ = 0;
    bad_signal_ms_  = 0;
    last_hdop_ = 99.9f;
    last_sats_ = 0;
    last_slp_fetch_ms_ = 0;
    total_load();
    reset_stats();

    s_rx_pin = GPS_RX_PIN; s_tx_pin = GPS_TX_PIN;
    Serial2.begin(GPS_BAUD_DEFAULT, SERIAL_8N1, s_rx_pin, s_tx_pin);
    create_ui();
    lv_refr_now(NULL);                       // hien UI truoc khi do baud (~1-3 giay)

    found_ = false; rescans_ = 0;
    negotiate_baud();
    scan_ms_ = millis();
    apply_gps_rate(RATE_MIN_HZ);

    if (WifiMgr::isConnected()) fetch_sea_level_pressure();
}

void GpsApp::fetch_sea_level_pressure() {
    if (!WifiMgr::isConnected()) return;
    LocInfo L; loc_peek(&L);          // vi tri gan nhat (GPS/IP)
    float lat = L.lat, lon = L.lon;

    HTTPClient http;
    char url[256];
    snprintf(url, sizeof(url), "http://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f&current=pressure_msl&timezone=auto", lat, lon);

    http.begin(url);
    int code = http.GET();
    if (code == 200) {
        String payload = http.getString();
        JsonDocument doc;
        if (!deserializeJson(doc, payload)) {
            float slp = doc["current"]["pressure_msl"] | 0.0f;
            if (slp > 900.0f && slp < 1100.0f) {
                g_settings.sea_level_pressure_hpa = slp;
                config_save_to_nvs();
                Serial.printf("SLP updated online: %.2f hPa\n", slp);
            }
        }
    }
    http.end();
    last_slp_fetch_ms_ = millis();
}

float GpsApp::estimate_sea_level_pressure() {
    if (!gps_.altitude.isValid()) return g_settings.sea_level_pressure_hpa;
    return g_settings.sea_level_pressure_hpa;
}

void GpsApp::apply_gps_rate(int hz) {
    if (hz < RATE_MIN_HZ) hz = RATE_MIN_HZ;
    if (hz > max_hz_)     hz = max_hz_;
    { int f = gpslog_fixed_hz(); if (f && max_hz_ >= f) { hz = f; if (hz == current_hz_) return; } }   // dang ghi log: giu 3 Hz
    uint16_t meas_ms = (uint16_t)(1000 / hz);

    uint8_t ubx[] = { 0xB5,0x62,0x06,0x08,0x06,0x00,
                      (uint8_t)(meas_ms & 0xFF), (uint8_t)(meas_ms >> 8),
                      0x01,0x00, 0x01,0x00, 0,0 };
    uint8_t a = 0, b = 0;
    for (int i = 2; i < 12; i++) { a += ubx[i]; b += a; }
    ubx[12] = a; ubx[13] = b;
    Serial2.write(ubx, sizeof(ubx));

    char body[24];
    snprintf(body, sizeof(body), "PMTK220,%u", meas_ms);
    send_nmea(body);

    current_hz_ = hz;
    last_rate_change_ms_ = millis();
}

void GpsApp::evaluate_signal_quality() {
    if (!gps_.location.isValid() || !gps_.hdop.isValid()) {
        last_hdop_ = 99.9f;
        last_sats_ = 0;
        bad_signal_ms_ += 250;
        good_signal_ms_ = 0;
    } else {
        last_hdop_ = gps_.hdop.hdop();
        last_sats_ = gps_.satellites.isValid() ? (int)gps_.satellites.value() : 0;

        bool good = (last_hdop_ < HDOP_GOOD) && (last_sats_ >= SATS_GOOD);
        bool bad  = (last_hdop_ > HDOP_BAD)  || (last_sats_ < SATS_BAD);

        if (good) { good_signal_ms_ += 250; bad_signal_ms_  = 0; }
        else if (bad) { bad_signal_ms_  += 250; good_signal_ms_ = 0; }
        else {
            if (good_signal_ms_ > 0) good_signal_ms_ -= 100;
            if (bad_signal_ms_ > 0)  bad_signal_ms_  -= 100;
        }
    }

    if (bad_signal_ms_ >= BAD_CONFIRM_MS && current_hz_ > RATE_MIN_HZ) {
        apply_gps_rate(current_hz_ - 1);
        bad_signal_ms_ = 0;
        good_signal_ms_ = 0;
    }
    else if (good_signal_ms_ >= GOOD_CONFIRM_MS && current_hz_ < max_hz_) {
        apply_gps_rate(current_hz_ + 1);
        bad_signal_ms_ = 0;
        good_signal_ms_ = 0;
    }
}

void GpsApp::total_load() {
    Preferences p; p.begin("gps", true);
    total_m_ = p.getDouble("total", 0.0);
    p.end();
    if (!(total_m_ >= 0) || total_m_ > 1e9) total_m_ = 0;
    saved_total_m_ = total_m_;
}
void GpsApp::total_save(bool force) {
    if (total_m_ - saved_total_m_ < (force ? 0.5 : 200.0)) return;
    Preferences p; p.begin("gps", false);
    p.putDouble("total", total_m_);
    p.end();
    saved_total_m_ = total_m_;
    last_save_ms_ = millis();
}

void GpsApp::reset_stats() {
    trip_m_ = 0; max_kmh_ = 0; moving_ms_ = 0;
    have_last_ = false; last_stat_ms_ = millis();
}

// Cap nhat Total / AVG / MAX. Chi tinh khi co fix tot va dang di chuyen (loc troi GPS luc dung yen).
void GpsApp::update_stats() {
    const double MOVE_KMH = 5.0;   // duoi 5 km/h coi la nhieu GPS, khong tinh vao Total/AVG/MAX
    uint32_t now = millis();
    if (now - last_stat_ms_ < 200) return;
    uint32_t dt = now - last_stat_ms_;
    last_stat_ms_ = now;

    bool fix = gps_.location.isValid() && gps_.location.age() < 3000;
    bool good = fix && gps_.hdop.isValid() && gps_.hdop.hdop() < 5.0 &&
                gps_.satellites.isValid() && gps_.satellites.value() >= 4;
    if (!good) return;
    loc_report_gps(gps_.location.lat(), gps_.location.lng());   // luu vi tri cho thoi tiet

    double v = gps_.speed.isValid() ? gps_.speed.kmph() : 0.0;
    if (v >= MOVE_KMH) {
        moving_ms_ += dt;
        if (v > max_kmh_ && v < 400.0) max_kmh_ = v;
    }
    double lat = gps_.location.lat(), lon = gps_.location.lng();
    if (!have_last_) { last_lat_ = lat; last_lon_ = lon; have_last_ = true; return; }
    double d = TinyGPSPlus::distanceBetween(last_lat_, last_lon_, lat, lon);
    if (d >= 3.0) {                       // bo nhieu vi tri < 3 m
        if (v >= MOVE_KMH && d < 200.0) { total_m_ += d; trip_m_ += d; }   // bo nhay vot > 200 m
        last_lat_ = lat; last_lon_ = lon;
    }
}

// Ban do bau troi: moi cau GPGSV mang toi 4 ve tinh. Gom du cac cau (1..N) roi moi chep sang bang hien thi.
void GpsApp::update_sky() {
    if (!sky_plot_) return;
    if (gsv_msg_.isUpdated()) {
        int tot = atoi(gsv_tot_.value());
        int msg = atoi(gsv_msg_.value());
        if (msg == 1) n_tmp_ = 0;
        TinyGPSCustom* P[4] = {&g0p_, &g1p_, &g2p_, &g3p_};
        TinyGPSCustom* E[4] = {&g0e_, &g1e_, &g2e_, &g3e_};
        TinyGPSCustom* A[4] = {&g0a_, &g1a_, &g2a_, &g3a_};
        TinyGPSCustom* S[4] = {&g0s_, &g1s_, &g2s_, &g3s_};
        for (int i = 0; i < 4; i++) {
            const char* ps = P[i]->value();
            int prn = ps ? atoi(ps) : 0;
            if (prn <= 0 || n_tmp_ >= 24) continue;
            const char* es = E[i]->value(); const char* as = A[i]->value(); const char* ss = S[i]->value();
            tmp_[n_tmp_].prn = (uint8_t)prn;
            tmp_[n_tmp_].el = (es && *es) ? (int8_t)atoi(es) : -1;
            tmp_[n_tmp_].az = (as && *as) ? (int16_t)atoi(as) : 0;
            tmp_[n_tmp_].snr = (ss && *ss) ? (int8_t)atoi(ss) : -1;
            n_tmp_++;
        }
        if (msg >= tot && tot > 0) {
            memcpy(sat_, tmp_, sizeof(Sat) * n_tmp_);
            n_sat_ = n_tmp_;
            for (int i = 0; i < 20; i++) {
                lv_obj_t* d = sky_dot_[i];
                if (!d) continue;
                if (i >= n_sat_ || sat_[i].el < 0) { lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN); continue; }
                float r = (90 - sat_[i].el) / 90.0f * sky_r_;
                float az = sat_[i].az * 0.0174533f;
                int x = sky_r_ + (int)(r * sinf(az)) - 3, y = sky_r_ - (int)(r * cosf(az)) - 3;
                uint32_t col = sat_[i].snr >= 35 ? 0x3FB950 : sat_[i].snr >= 25 ? 0xE3B341 : sat_[i].snr > 0 ? 0xF0883E : 0x6E7681;
                lv_obj_set_pos(d, x, y);
                lv_obj_set_style_bg_color(d, lv_color_hex(col), 0);
                lv_obj_clear_flag(d, LV_OBJ_FLAG_HIDDEN);
            }
        }
    }
}

void GpsApp::update_display() {
    if (!speed_lbl_) return;
    char buf[48];
    bool fix = gps_.location.isValid() && gps_.location.age() < 3000;

    if (fix) {
        double v = gps_.speed.isValid() ? gps_.speed.kmph() : 0.0;
        if (v < 1.0) v = 0.0;
        snprintf(buf, sizeof(buf), "%d", (int)(v + 0.5));
    } else snprintf(buf, sizeof(buf), "--");
    set_speed_text(buf);

    if (fix) {
        double la = gps_.location.lat(), lo = gps_.location.lng();
        snprintf(buf, sizeof(buf), "%.5f%c", fabs(la), la >= 0 ? 'N' : 'S');
        lv_label_set_text(lat_val_, buf);
        snprintf(buf, sizeof(buf), "%.5f%c", fabs(lo), lo >= 0 ? 'E' : 'W');
        lv_label_set_text(lon_val_, buf);
    } else {
        lv_label_set_text(lat_val_, "-----");
        lv_label_set_text(lon_val_, "-----");
    }

    if (trip_m_ < 1000.0) snprintf(buf, sizeof(buf), "Trip:%dm", (int)trip_m_);
    else snprintf(buf, sizeof(buf), "Trip:%.2fkm", trip_m_ / 1000.0);
    lv_label_set_text(trip_lbl_, buf);
    if (total_m_ < 1000.0) snprintf(buf, sizeof(buf), "Total:%dm", (int)total_m_);
    else snprintf(buf, sizeof(buf), "Total:%.2fkm", total_m_ / 1000.0);
    lv_label_set_text(total_lbl_, buf);

    double avg = (moving_ms_ > 2000) ? (trip_m_ / 1000.0) / (moving_ms_ / 3600000.0) : 0.0;
    snprintf(buf, sizeof(buf), "AVG:%.1f", avg);
    lv_label_set_text(avg_lbl_, buf);
    snprintf(buf, sizeof(buf), "MAX Sp:%.1f", max_kmh_);
    lv_label_set_text(max_lbl_, buf);
    if (alt_lbl_) {
        if (fix && gps_.altitude.isValid()) snprintf(buf, sizeof(buf), "Độ cao:%dm", (int)(gps_.altitude.meters() + (gps_.altitude.meters() >= 0 ? 0.5 : -0.5)));
        else snprintf(buf, sizeof(buf), "Độ cao:---");
        lv_label_set_text(alt_lbl_, buf);
    }

    {
        // chan doan: so ve tinh dang thay (GGA), co NMEA hop le trong 3 s qua khong, so goi loi checksum
        static uint32_t s_pass = 0, s_pass_ms = 0;
        uint32_t now = millis();
        uint32_t pc = gps_.passedChecksum();
        if (pc != s_pass) { s_pass = pc; s_pass_ms = now; }
        bool nmea_ok = (now - s_pass_ms) < 3000;
        int sv = gps_.satellites.isValid() ? (int)gps_.satellites.value() : 0;
        if (fix) snprintf(buf, sizeof(buf), "%d Hz  %d sat%s", current_hz_, last_sats_, gpslog_active() ? "  LOG" : "");
        else snprintf(buf, sizeof(buf), "tìm sat s%d %s e%u", sv, nmea_ok ? "ok" : "MAT", (unsigned)gps_.failedChecksum());
    }
    lv_label_set_text(status_lbl_, buf);
}

void GpsApp::update_datetime() {
    if (!dt_lbl_) return;
    static uint32_t last = 0; static char prev[20] = "";
    uint32_t ms = millis();
    if (prev[0] && ms - last < 1000) return;
    last = ms;
    time_t t = time(nullptr); struct tm tmv;
    char b[20];
    if (t > 1700000000 && localtime_r(&t, &tmv))                         // TZ = ICT-7 (UTC+7) do timesrc dat
        snprintf(b, sizeof(b), "%02d/%02d/%02d %02d:%02d", tmv.tm_mday, tmv.tm_mon + 1, tmv.tm_year % 100, tmv.tm_hour, tmv.tm_min);
    else strcpy(b, "--/--/-- --:--");
    if (strcmp(b, prev) != 0) { strcpy(prev, b); lv_label_set_text(dt_lbl_, b); }
}

void GpsApp::onUpdate() {
    if (!screen_) return;
    update_datetime();                // hien ngay ca khi GPS dang tat
    if (off_) return;
    
    while (Serial2.available()) gps_.encode((char)Serial2.read());
    timesrc_from_gps(gps_);          // trong app GPS: uu tien gio GPS cho dong ho he thong
    uint32_t now = millis();

    // Chua tim thay GPS luc vao app: neu sau do nhan duoc cau NMEA hop le -> bao ok; neu van khong, quet lai (toi da 3 lan, cach 12 s)
    if (!found_) {
        if (gps_.passedChecksum() > 0) { found_ = true; applog_set("gps", true, "ok (tự phục hồi)"); }
        else if (rescans_ < 3 && now - scan_ms_ > 12000) {
            rescans_++;
            negotiate_baud();
            scan_ms_ = millis(); now = millis();
        }
    }

    static uint32_t last_eval = 0;
    if (now - last_eval >= 250) { last_eval = now; evaluate_signal_quality(); }

    if (now - last_slp_fetch_ms_ >= SLP_FETCH_INTERVAL_MS) {
        last_slp_fetch_ms_ = now;
        if (WifiMgr::isConnected()) fetch_sea_level_pressure();
        else {
            float estimated = estimate_sea_level_pressure();
            if (fabsf(estimated - g_settings.sea_level_pressure_hpa) > 0.5f) {
                g_settings.sea_level_pressure_hpa = estimated;
                config_save_to_nvs();
            }
        }
    }

    update_stats();
    if (!off_) gpslog_feed(gps_);
    if (millis() - last_save_ms_ > 60000) { last_save_ms_ = millis(); total_save(false); }   // luu Total dinh ky (>= 200 m moi: giam mon flash NVS)
    update_sky();
    if (now - last_update_ms_ >= 500) { last_update_ms_ = now; update_display(); }
}

// Chon font lon nhat dang bat trong lv_conf.h cho so toc do
#if defined(LV_FONT_MONTSERRAT_48) && LV_FONT_MONTSERRAT_48
  #define SPEED_FONT lv_font_montserrat_48
#elif defined(LV_FONT_MONTSERRAT_40) && LV_FONT_MONTSERRAT_40
  #define SPEED_FONT lv_font_montserrat_40
#elif defined(LV_FONT_MONTSERRAT_36) && LV_FONT_MONTSERRAT_36
  #define SPEED_FONT lv_font_montserrat_36
#elif defined(LV_FONT_MONTSERRAT_32) && LV_FONT_MONTSERRAT_32
  #define SPEED_FONT lv_font_montserrat_32
#else
  #define SPEED_FONT vi_font_24
#endif

static lv_obj_t* make_line(lv_obj_t* parent, int x, int y, int w, int h) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(0x30363D), 0);
    return o;
}

static lv_obj_t* make_text(lv_obj_t* parent, const char* txt, const lv_font_t* f, uint32_t color, int x, int y) {
    lv_obj_t* l = lv_label_create(parent);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_pos(l, x, y);
    return l;
}

// Bo cuc: [toc do lon | Lat/Lon + vong tron do nghieng] / [Total | AVG | MAX]
void GpsApp::set_speed_text(const char* t) {
    if (!seg_ready_) return;
    static const uint8_t MAP[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F}; // bit0=a ... bit6=g
    char s3[4] = {' ', ' ', ' ', 0};
    int n = strlen(t); if (n > 3) n = 3;
    for (int i = 0; i < n; i++) s3[3 - n + i] = t[i];
    for (int d = 0; d < 3; d++) {
        uint8_t m = 0; bool blank = false;
        char c = s3[d];
        if (c >= '0' && c <= '9') m = MAP[c - '0'];
        else if (c == '-') m = 0x40;
        else blank = true;
        for (int k = 0; k < 7; k++) {
            if (!seg_[d][k]) continue;
            lv_obj_set_style_bg_opa(seg_[d][k], blank ? LV_OPA_TRANSP : ((m >> k) & 1 ? LV_OPA_COVER : LV_OPA_10), 0);
        }
    }
}

void GpsApp::create_ui() {
    const bool P = screen_h() > screen_w();     // man hinh doc 240x320
    const int SW = screen_w();
    const int DIV_X = P ? SW : 238;            // duong chia doc (man doc: khong co)
    const int DIV_Y = P ? 188 : 195;           // duong chia ngang duoi
    const int DIV_Y2 = 105;                    // duong chia ngang ben phai (Lat/Lon | vong tron) - chi man ngang
    const uint32_t COL_ACCENT = 0x39D0E8, COL_DIM = 0x8B949E;

    screen_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(screen_, lv_color_hex(0xE6EDF3), 0);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(screen_);

    // Cac duong chia
    if (!P) {
        make_line(screen_, DIV_X, 28, 2, DIV_Y - 28);
        make_line(screen_, DIV_X, DIV_Y2, 320 - DIV_X, 2);
    }
    make_line(screen_, 0, DIV_Y, SW, 2);

    // Nut Back nho o goc trai
    lv_obj_t* btn = lv_btn_create(screen_);
    lv_obj_set_size(btn, 56, 26);
    lv_obj_set_pos(btn, 6, 32);
    lv_obj_t* lbl = lv_label_create(btn);
    lv_label_set_text(lbl, LV_SYMBOL_LEFT " Back");
    lv_obj_set_style_text_font(lbl, &vi_font_12, 0);
    lv_obj_center(lbl);
    lv_obj_add_event_cb(btn, [](lv_event_t*){ closeApp(); }, LV_EVENT_CLICKED, NULL);

    // Trang thai nho (tan so GPS / so ve tinh)
    status_lbl_ = lv_label_create(screen_);
    lv_label_set_text(status_lbl_, "1 Hz  tìm sat...");
    lv_obj_set_style_text_font(status_lbl_, &vi_font_10, 0);
    lv_obj_set_style_text_color(status_lbl_, lv_color_hex(COL_DIM), 0);
    lv_obj_set_width(status_lbl_, 120);
    lv_obj_set_style_text_align(status_lbl_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(status_lbl_, DIV_X - 126, 36);

    // Toc do lon o giua vung trai
    // Toc do: 3 chu so 7 doan tu ve (rat lon, khong phu thuoc font lv_conf)
    {
        const int W = P ? 56 : 60, H = P ? 96 : 100, T = P ? 11 : 12, GAP = 10;
        const int x0 = (DIV_X - (3 * W + 2 * GAP)) / 2, y0 = P ? 66 : 60;
        const int mid = (H - T) / 2;
        const int sx[7] = {T, W - T, W - T, T, 0, 0, T};
        const int sy[7] = {0, T, mid + T, H - T, mid + T, T, mid};
        const int sw[7] = {W - 2 * T, T, T, W - 2 * T, T, T, W - 2 * T};
        const int sh[7] = {T, mid - T, mid - T, T, mid - T, mid - T, T};
        for (int d = 0; d < 3; d++) for (int k = 0; k < 7; k++) {
            lv_obj_t* o = lv_obj_create(screen_);
            lv_obj_remove_style_all(o);
            lv_obj_set_size(o, sw[k], sh[k]);
            lv_obj_set_pos(o, x0 + d * (W + GAP) + sx[k], y0 + sy[k]);
            lv_obj_set_style_radius(o, 4, 0);
            lv_obj_set_style_bg_color(o, lv_color_hex(COL_ACCENT), 0);
            lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
            seg_[d][k] = o;
        }
        seg_ready_ = true;
    }
    // Nhan thong bao (hien khi GPS tat)
    speed_lbl_ = lv_label_create(screen_);
    lv_label_set_text(speed_lbl_, "");
    lv_obj_set_style_text_font(speed_lbl_, &vi_font_16, 0);
    lv_obj_set_style_text_color(speed_lbl_, lv_color_hex(COL_DIM), 0);
    lv_obj_set_width(speed_lbl_, DIV_X);
    lv_obj_set_style_text_align(speed_lbl_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(speed_lbl_, 0, 100);
    lv_obj_add_flag(speed_lbl_, LV_OBJ_FLAG_HIDDEN);

    make_text(screen_, "Km/h", &vi_font_16, COL_ACCENT, DIV_X - 62, DIV_Y - 26);
    dt_lbl_ = make_text(screen_, "--/--/-- --:--", &vi_font_12, COL_DIM, 6, DIV_Y - 22);     // ngay gio (UTC+7) trong khung toc do
    update_datetime();

    // Lat / Lon (goc phai tren)
    if (P) {      // man doc: Vi do | Kinh do canh nhau, ngay duoi duong chia
        make_text(screen_, "Vĩ độ:", &vi_font_12, COL_DIM, 104, DIV_Y + 6);
        lat_val_ = make_text(screen_, "-----", &vi_font_12, COL_ACCENT, 104, DIV_Y + 22);
        make_text(screen_, "Kinh độ:", &vi_font_12, COL_DIM, 172, DIV_Y + 6);
        lon_val_ = make_text(screen_, "-----", &vi_font_12, COL_ACCENT, 172, DIV_Y + 22);
    } else {
        make_text(screen_, "Vĩ độ:", &vi_font_12, COL_DIM, DIV_X + 6, 38);
        lat_val_ = make_text(screen_, "-----", &vi_font_12, COL_ACCENT, DIV_X + 6, 54);
        make_text(screen_, "Kinh độ:", &vi_font_12, COL_DIM, DIV_X + 6, 72);
        lon_val_ = make_text(screen_, "-----", &vi_font_12, COL_ACCENT, DIV_X + 6, 88);
    }

    // Ban do bau troi (sky plot): tam = thien dinh, mep = chan troi, tren = huong Bac.
    // Moi cham la 1 ve tinh GPS: xanh la = tin hieu tot (SNR >= 35), vang >= 25, cam yeu, xam = thay nhung chua bam.
    const int D = P ? 88 : 76;
    sky_r_ = D / 2 - 2;
    sky_plot_ = lv_obj_create(screen_);
    lv_obj_remove_style_all(sky_plot_);
    lv_obj_set_size(sky_plot_, D, D);
    if (P) lv_obj_set_pos(sky_plot_, SW - D - 6, 320 - D - 6);
    else   lv_obj_set_pos(sky_plot_, DIV_X + (320 - DIV_X - D) / 2, DIV_Y2 + 2 + (DIV_Y - DIV_Y2 - 2 - D) / 2);
    lv_obj_set_style_radius(sky_plot_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(sky_plot_, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(sky_plot_, lv_color_hex(0x161B22), 0);
    lv_obj_set_style_border_width(sky_plot_, 2, 0);
    lv_obj_set_style_border_color(sky_plot_, lv_color_hex(COL_ACCENT), 0);
    lv_obj_clear_flag(sky_plot_, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    // vong goc ngang 30 va 60 do + chu thap
    for (int k = 1; k <= 2; k++) {
        int rr = sky_r_ * k / 3;
        lv_obj_t* ring = lv_obj_create(sky_plot_);
        lv_obj_remove_style_all(ring);
        lv_obj_set_size(ring, rr * 2, rr * 2);
        lv_obj_set_pos(ring, sky_r_ - rr, sky_r_ - rr);
        lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(ring, 1, 0);
        lv_obj_set_style_border_color(ring, lv_color_hex(0x30363D), 0);
        lv_obj_clear_flag(ring, LV_OBJ_FLAG_CLICKABLE);
    }
    make_line(sky_plot_, sky_r_, 1, 1, sky_r_ * 2 - 2);
    make_line(sky_plot_, 1, sky_r_, sky_r_ * 2 - 2, 1);
    make_text(sky_plot_, "N", &vi_font_12, COL_DIM, sky_r_ - 4, -1);
    make_text(sky_plot_, "S", &vi_font_12, COL_DIM, sky_r_ - 3, sky_r_ * 2 - 14);
    make_text(sky_plot_, "W", &vi_font_12, COL_DIM, 0, sky_r_ - 7);
    make_text(sky_plot_, "E", &vi_font_12, COL_DIM, sky_r_ * 2 - 8, sky_r_ - 7);
    for (int i = 0; i < 20; i++) {
        lv_obj_t* d = lv_obj_create(sky_plot_);
        lv_obj_remove_style_all(d);
        lv_obj_set_size(d, 7, 7);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(d, lv_color_hex(0x6E7681), 0);
        lv_obj_clear_flag(d, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN);
        sky_dot_[i] = d;
    }

    // Dai duoi: moi o mot dong "Total:..", "AVG:..", "MAX Sp:..". Cham vao dai de dat lai.
    if (P) {       // man doc: 4 dong xep doc ben trai (Trip, Total, Max, AVG), vong tron ve tinh ben phai
        trip_lbl_  = make_text(screen_, "Trip:-----",   &vi_font_12, COL_ACCENT, 6, DIV_Y + 8);
        total_lbl_ = make_text(screen_, "Total:-----",  &vi_font_12, COL_ACCENT, 6, DIV_Y + 30);
        alt_lbl_   = make_text(screen_, "Độ cao:---",   &vi_font_12, COL_ACCENT, 6, DIV_Y + 52);
        max_lbl_   = make_text(screen_, "MAX Sp:----",  &vi_font_12, COL_ACCENT, 6, DIV_Y + 76);
        avg_lbl_   = make_text(screen_, "AVG:-----",    &vi_font_12, COL_ACCENT, 6, DIV_Y + 98);
        lv_obj_t* strip = lv_obj_create(screen_);
        lv_obj_remove_style_all(strip);
        lv_obj_set_size(strip, 100, 320 - DIV_Y);
        lv_obj_set_pos(strip, 0, DIV_Y);
        lv_obj_add_flag(strip, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(strip, [](lv_event_t*){ gpsApp.reset_stats(); }, LV_EVENT_CLICKED, NULL);
        return;
    }
    const int colw = 106;
    // Cot 1: Trip tren / Total duoi; cot 2: MAX Sp tren / AVG duoi; cot 3: Do cao
    trip_lbl_  = make_text(screen_, "Trip:-----",   &vi_font_12, COL_ACCENT, 4, DIV_Y + 6);
    total_lbl_ = make_text(screen_, "Total:-----",  &vi_font_12, COL_ACCENT, 4, DIV_Y + 24);
    max_lbl_   = make_text(screen_, "MAX Sp:----",  &vi_font_12, COL_ACCENT, 4 + colw, DIV_Y + 6);
    avg_lbl_   = make_text(screen_, "AVG:-----",    &vi_font_12, COL_ACCENT, 4 + colw, DIV_Y + 24);
    alt_lbl_   = make_text(screen_, "Độ cao:---",   &vi_font_12, COL_ACCENT, 4 + 2 * colw, DIV_Y + 15);
    lv_obj_t* strip = lv_obj_create(screen_);
    lv_obj_remove_style_all(strip);
    lv_obj_set_size(strip, 320, 240 - DIV_Y);
    lv_obj_set_pos(strip, 0, DIV_Y);
    lv_obj_add_flag(strip, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(strip, [](lv_event_t*){ gpsApp.reset_stats(); }, LV_EVENT_CLICKED, NULL);
}