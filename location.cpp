#include "location.h"
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <math.h>
#include <time.h>
#include <string.h>
#include "config.h"
#include "tls_psram.h"
#include "wifi_manager.h"

struct Place { const char* name; float lat, lon; };
static const Place PLACES[] = {
    {"Hà Nội", 21.0285f, 105.8542f}, {"Hồ Chí Minh", 10.8231f, 106.6297f}, {"Đà Nẵng", 16.0544f, 108.2022f}, {"Huế", 16.4637f, 107.5909f},
    {"Cần Thơ", 10.0452f, 105.7469f}, {"Hải Phòng", 20.8449f, 106.6881f}, {"Nha Trang", 12.2388f, 109.1967f}, {"Đà Lạt", 11.9404f, 108.4583f},
    {"Vinh", 18.6796f, 105.6813f}, {"Thanh Hóa", 19.8067f, 105.7852f}, {"Quy Nhơn", 13.7765f, 109.2237f}, {"Buôn Ma Thuột", 12.6667f, 108.0500f},
    {"Pleiku", 13.9833f, 108.0000f}, {"Vũng Tàu", 10.3460f, 107.0843f}, {"Biên Hòa", 10.9447f, 106.8243f}, {"Thủ Dầu Một", 10.9804f, 106.6519f},
    {"Long Xuyên", 10.3759f, 105.4185f}, {"Rạch Giá", 10.0125f, 105.0809f}, {"Cà Mau", 9.1769f, 105.1524f}, {"Mỹ Tho", 10.3600f, 106.3600f},
    {"Đồng Hới", 17.4690f, 106.6222f}, {"Đông Hà", 16.8163f, 107.1003f}, {"Tam Kỳ", 15.5736f, 108.4740f}, {"Quảng Ngãi", 15.1214f, 108.8044f},
    {"Tuy Hòa", 13.0955f, 109.3209f}, {"Phan Thiết", 10.9289f, 108.1021f}, {"Phan Rang", 11.5639f, 108.9886f}, {"Kon Tum", 14.3545f, 108.0076f},
    {"Hạ Long", 20.9712f, 107.0448f}, {"Bắc Giang", 21.2731f, 106.1946f}, {"Bắc Ninh", 21.1861f, 106.0763f}, {"Thái Nguyên", 21.5928f, 105.8442f},
    {"Việt Trì", 21.3227f, 105.4019f}, {"Lào Cai", 22.4856f, 103.9707f}, {"Điện Biên Phủ", 21.3860f, 103.0230f}, {"Sơn La", 21.3256f, 103.9188f},
    {"Lạng Sơn", 21.8537f, 106.7615f}, {"Cao Bằng", 22.6657f, 106.2522f}, {"Hà Giang", 22.8233f, 104.9836f}, {"Tuyên Quang", 21.8236f, 105.2140f},
    {"Nam Định", 20.4388f, 106.1621f}, {"Thái Bình", 20.4463f, 106.3366f}, {"Ninh Bình", 20.2506f, 105.9745f}, {"Hải Dương", 20.9373f, 106.3146f},
    {"Hưng Yên", 20.6464f, 106.0511f}, {"Hà Tĩnh", 18.3559f, 105.8877f}, {"Tây Ninh", 11.3100f, 106.0983f}, {"Vĩnh Long", 10.2537f, 105.9722f},
    {"Trà Vinh", 9.9347f, 106.3453f}, {"Sóc Trăng", 9.6037f, 105.9800f}, {"Bạc Liêu", 9.2941f, 105.7278f}, {"Cao Lãnh", 10.4600f, 105.6330f},
    {"Bến Tre", 10.2433f, 106.3756f}, {"Hòa Bình", 20.8133f, 105.3383f}, {"Yên Bái", 21.7229f, 104.9113f}, {"Lai Châu", 22.3864f, 103.4703f},
};

static double hav_km(double la1, double lo1, double la2, double lo2) {
    double p1 = la1 * M_PI / 180, p2 = la2 * M_PI / 180, dp = p2 - p1, dl = (lo2 - lo1) * M_PI / 180;
    double a = sin(dp / 2) * sin(dp / 2) + cos(p1) * cos(p2) * sin(dl / 2) * sin(dl / 2);
    return 6371.0 * 2 * atan2(sqrt(a), sqrt(1 - a));
}
// Ten hien thi: thanh pho gan nhat trong 60 km; neu khong co thi dung ten tu IP (neu co) hoac toa do
static void make_name(float lat, float lon, const char* fallback, char* out, size_t n) {
    int best = -1; double bd = 1e9;
    for (size_t i = 0; i < sizeof(PLACES) / sizeof(PLACES[0]); i++) {
        double d = hav_km(lat, lon, PLACES[i].lat, PLACES[i].lon);
        if (d < bd) { bd = d; best = (int)i; }
    }
    if (best >= 0 && bd <= 60.0) { strncpy(out, PLACES[best].name, n - 1); out[n - 1] = 0; return; }
    if (fallback && fallback[0]) { strncpy(out, fallback, n - 1); out[n - 1] = 0; return; }
    snprintf(out, n, "%.2f, %.2f", lat, lon);
}
static void default_loc(LocInfo* o) {                  // theo thanh pho da chon truoc day (neu co), mac dinh Ha Noi
    const char* c = g_settings.city;
    float la = 21.0285f, lo = 105.8542f;
    if (!strcmp(c, "Ho Chi Minh")) { la = 10.8231f; lo = 106.6297f; }
    else if (!strcmp(c, "Da Nang")) { la = 16.0544f; lo = 108.2022f; }
    else if (!strcmp(c, "Hue")) { la = 16.4637f; lo = 107.5909f; }
    else if (!strcmp(c, "Can Tho")) { la = 10.0452f; lo = 105.7469f; }
    o->lat = la; o->lon = lo; o->src = 'C'; make_name(la, lo, nullptr, o->name, sizeof(o->name));
}
static bool time_ok(time_t* t) { *t = time(nullptr); return *t > 1700000000; }

void loc_report_gps(double lat, double lon) {
    static uint32_t last_chk = 0, last_wr = 0; static double sl = 0, so = 0; static bool have = false;
    uint32_t now = millis();
    if (last_chk && now - last_chk < 60000) return;
    last_chk = now;
    bool moved = !have || hav_km(sl, so, lat, lon) > 1.0;
    if (!moved && last_wr && now - last_wr < 1800000UL) return;     // khong doi cho: chi cap nhat moc thoi gian moi 30 phut
    have = true; sl = lat; so = lon; last_wr = now;
    time_t t; uint32_t ts = time_ok(&t) ? (uint32_t)t : 0;
    Preferences p; p.begin("loc", false);
    p.putFloat("gl", (float)lat); p.putFloat("go", (float)lon); p.putUInt("gt", ts);
    p.end();
}

static bool ip_query(float* lat, float* lon, char* city, size_t n) {
    for (int k = 0; k < 2; k++) {
        if (!WifiMgr::isConnected()) return false;
        tls_psram_hook();
        HTTPClient http; WiFiClientSecure sec; sec.setInsecure();
        bool b;
        if (k == 0) b = http.begin("http://ip-api.com/json/?fields=status,city,lat,lon");
        else b = http.begin(sec, "https://ipwho.is/?fields=success,city,latitude,longitude");
        if (!b) continue;
        http.setTimeout(6000); http.setConnectTimeout(4000); http.setReuse(false);
        int code = http.GET();
        if (code == 200) {
            String pl = http.getString();
            JsonDocument d;
            if (!deserializeJson(d, pl)) {
                bool ok = (k == 0) ? (strcmp(d["status"] | "", "success") == 0) : (d["success"] | false);
                float la = (k == 0) ? (d["lat"] | 1000.0f) : (d["latitude"] | 1000.0f);
                float lo = (k == 0) ? (d["lon"] | 1000.0f) : (d["longitude"] | 1000.0f);
                if (ok && fabsf(la) <= 90 && fabsf(lo) <= 180) {
                    *lat = la; *lon = lo;
                    const char* c = d["city"] | ""; strncpy(city, c, n - 1); city[n - 1] = 0;
                    http.end(); return true;
                }
            }
        }
        http.end();
    }
    return false;
}

static void fill(LocInfo* o, float la, float lo, char src, const char* fb) {
    o->lat = la; o->lon = lo; o->src = src; make_name(la, lo, fb, o->name, sizeof(o->name));
}

static bool decide(LocInfo* o, bool net) {
    Preferences p; p.begin("loc", true);
    bool hasG = p.isKey("gl"); float gl = p.getFloat("gl", 0), go = p.getFloat("go", 0); uint32_t gt = p.getUInt("gt", 0);
    bool hasI = p.isKey("il"); float il = p.getFloat("il", 0), io = p.getFloat("io", 0); uint32_t it = p.getUInt("it", 0);
    String issid = p.getString("is", ""), icity = p.getString("ic", "");
    p.end();
    time_t now; bool tv = time_ok(&now);
    if (hasG && (gt == 0 || !tv || (uint32_t)now - gt < 86400UL)) { fill(o, gl, go, 'G', nullptr); return true; }       // GPS con moi
    String ssid = WifiMgr::isConnected() ? WiFi.SSID() : String("");
    bool ipFresh = hasI && (!net || (issid == ssid && (it == 0 || !tv || (uint32_t)now - it < 6 * 3600UL)));
    if (ipFresh) { fill(o, il, io, 'I', icity.c_str()); return true; }
    if (net && WifiMgr::isConnected()) {
        float la, lo; char city[32] = "";
        if (ip_query(&la, &lo, city, sizeof(city))) {
            Preferences w; w.begin("loc", false);
            w.putFloat("il", la); w.putFloat("io", lo); w.putUInt("it", tv ? (uint32_t)now : 0); w.putString("is", ssid); w.putString("ic", city);
            w.end();
            fill(o, la, lo, 'I', city); return true;
        }
        if (hasI) { fill(o, il, io, 'I', icity.c_str()); return true; }                                                    // IP cu con hon khong co
    }
    if (hasG) { fill(o, gl, go, 'G', nullptr); return true; }                                                              // GPS cu
    if (!net && hasI) { fill(o, il, io, 'I', icity.c_str()); return true; }
    default_loc(o); return false;
}
bool loc_resolve(LocInfo* out) { return decide(out, true); }
void loc_peek(LocInfo* out) { decide(out, false); }
