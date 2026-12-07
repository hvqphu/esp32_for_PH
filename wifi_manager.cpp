#include "wifi_manager.h"
#include "applog.h"
#include <Preferences.h>
#include <cstring>
#include <time.h>
#include "web_server.h"
#include <esp_wifi.h>
#include "config.h"

WifiMgr::WifiProfile WifiMgr::_profiles[WifiMgr::MAX_PROFILES];
int WifiMgr::_profile_count = 0;
int WifiMgr::_scan_count = 0;
bool WifiMgr::_is_ap_mode = false;
static Preferences _prefs;
static uint32_t _wifi_attempt_started = 0, _wifi_next_attempt = 0;
static uint8_t _wifi_profile_index = 0, _wifi_failures = 0;
static bool _wifi_suspended = false;
static bool _direct_ap = false;
static bool _wifi_attempting = false, _wifi_ap_started = false, _ntp_started = false;
// Ket noi nhanh: nho mang vua ket noi (chi so profile + kenh + BSSID) -> lan sau vao thang, khong quet, khong doi
static int8_t   _last_idx = -1;  static uint8_t _last_bssid[6]; static int _last_ch = 0;
static bool     _fast_done = false, _scanning = false;
static uint16_t _tried_mask = 0;
static uint32_t _scan_t = 0, _attempt_timeout = 9000;

static void _save_profiles_to_nvs() {
    _last_idx = -1;                                   // thu tu profile co the da doi
    _prefs.begin("wifimgr", false);
    _prefs.putInt("li", -1);
    _prefs.putInt("count", WifiMgr::getProfileCount());
    for (int i = 0; i < WifiMgr::getProfileCount(); i++) {
        WifiMgr::WifiProfile p;
        if (!WifiMgr::getProfile(i, &p)) continue;
        char key[16]; snprintf(key, sizeof(key), "s%d", i); _prefs.putString(key, p.ssid);
        snprintf(key, sizeof(key), "p%d", i); _prefs.putString(key, p.pass);
    }
    _prefs.end();
}

void WifiMgr::init() {
    WiFi.persistent(false);
    WiFi.setAutoReconnect(true);
    WiFi.setSleep(WIFI_PS_MIN_MODEM);   // luon ket noi, tiet kiem dien (len PS NONE khi tai len)
    loadProfiles();
    _prefs.begin("wifimgr", true);
    _last_idx = (int8_t)_prefs.getInt("li", -1); _last_ch = _prefs.getInt("lc", 0);
    if (_prefs.getBytesLength("lb") != 6 || _prefs.getBytes("lb", _last_bssid, 6) != 6) _last_idx = -1;
    _prefs.end();
    if (_last_idx >= _profile_count) _last_idx = -1;
    _fast_done = false; _scanning = false; _tried_mask = 0;
    _wifi_attempting = false; _wifi_failures = 0; _wifi_profile_index = 0;
    _wifi_next_attempt = millis() + 200;
    _is_ap_mode = false;
    WiFi.mode(WIFI_STA);
}

// Wi-Fi nen: thu ket noi khong chan giao dien, tu retry va giu AP cau hinh neu can.
void WifiMgr::loop() {
    if (_wifi_suspended || _direct_ap) return;
    static uint32_t last_ntp_check = 0, last_cfg = 0;
    uint32_t now = millis();
    // Dang phat AP cau hinh: ket noi lai WiFi nha thua ra (quet/ket noi STA lam AP chap chon, dien thoai de mat "smart display")
    auto backoff = [&](uint32_t ms) { _wifi_next_attempt = now + (_wifi_ap_started ? 45000UL : ms); };
    if (WiFi.status() == WL_CONNECTED) {
        _wifi_attempting = false; _wifi_failures = 0; _is_ap_mode = false;
        { static bool logged = false; if (!logged) { logged = true; applog_set("wifi", true, "ok %s", WiFi.SSID().c_str()); } }
        if (_tried_mask || _fast_done || _scanning) {          // vua ket noi xong -> nho mang nay cho lan sau
            int idx = findProfile(WiFi.SSID().c_str());
            if (idx >= 0) {
                uint8_t* b = WiFi.BSSID(); int ch = WiFi.channel();
                if (b && (idx != _last_idx || ch != _last_ch || memcmp(b, _last_bssid, 6) != 0)) {
                    _last_idx = idx; _last_ch = ch; memcpy(_last_bssid, b, 6);
                    _prefs.begin("wifimgr", false);
                    _prefs.putInt("li", idx); _prefs.putInt("lc", ch); _prefs.putBytes("lb", b, 6);
                    _prefs.end();
                }
            }
            _tried_mask = 0; _fast_done = false; _scanning = false;
        }
        if (_wifi_ap_started) {
            WiFi.softAPdisconnect(true); _wifi_ap_started = false; WiFi.mode(WIFI_STA);
        }
        web_server_init();      // idempotent: web chay ca khi o che do STA (truoc day chi chay o AP)
        if (last_ntp_check == 0 || now - last_ntp_check >= 3000) {
            last_ntp_check = now;
            bool synced = time(nullptr) > 1700000000;
            if (!_ntp_started || (!synced && now - last_cfg > 30000UL) ||
                (synced && now - last_cfg > 6UL * 3600UL * 1000UL)) {
                configTime(7 * 3600, 0, "pool.ntp.org", "time.nist.gov", "time.google.com");
                _ntp_started = true; last_cfg = now;
            }
        }
        return;
    }
    if (_profile_count == 0) {
        if (!_wifi_ap_started) startAP();
        return;
    }
    if (!g_settings.wifi_enabled) return;
    if (_wifi_attempting) {
        uint32_t el = now - _wifi_attempt_started;
        wl_status_t ws = WiFi.status();
        bool early = el > 2500 && (ws == WL_NO_SSID_AVAIL || ws == WL_CONNECT_FAILED);   // khong thay mang / sai mat khau -> bo som
        if (!early && el < _attempt_timeout) return;
        WiFi.disconnect(false, false);
        _wifi_attempting = false; _wifi_failures++;
        applog_set("wifi", false, "không kết nối được (lần %u)", (unsigned)_wifi_failures);
        backoff(300);
    }
    if ((int32_t)(now - _wifi_next_attempt) < 0) return;
    if (_wifi_ap_started && WiFi.softAPgetStationNum() > 0) { _wifi_next_attempt = now + 15000; return; }   // co nguoi dang noi vao AP: khong quet
    if (_wifi_failures >= 3 && !_wifi_ap_started) {
        WiFi.mode(WIFI_AP_STA);
        WiFi.softAP("smart display", apPass());
        _wifi_ap_started = true; _is_ap_mode = true; web_server_init();
    } else if (!_wifi_ap_started) WiFi.mode(WIFI_STA);

    // 1) Duong nhanh: vao thang mang vua dung (kenh + BSSID da nho) - thuong < 2 s
    if (!_fast_done && _last_idx >= 0 && _last_idx < _profile_count) {
        _fast_done = true;
        WifiProfile& p = _profiles[_last_idx];
        WiFi.begin(p.ssid, p.pass, _last_ch, _last_bssid);
        _wifi_attempt_started = now; _wifi_attempting = true; _attempt_timeout = 5000;
        Serial.printf("WiFi: ket noi nhanh %s (kenh %d)\n", p.ssid, _last_ch);
        return;
    }
    // 2) Quet 1 lan (khong chan) roi chi thu cac mang da luu ma THAY duoc, manh nhat truoc
    if (!_scanning) { WiFi.scanDelete(); WiFi.scanNetworks(true, false, false, 200); _scanning = true; _scan_t = now; return; }
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) { if (now - _scan_t > 7000UL) { _scanning = false; _wifi_failures++; } return; }
    _scanning = false;
    if (n < 0) { _wifi_failures++; backoff(1000); return; }
    int best = -1, best_rssi = -1000;
    for (int i = 0; i < _profile_count; i++) {
        if (_tried_mask & (1u << i)) continue;
        for (int j = 0; j < n; j++)
            if (WiFi.SSID(j) == String(_profiles[i].ssid) && WiFi.RSSI(j) > best_rssi) { best = i; best_rssi = WiFi.RSSI(j); }
    }
    WiFi.scanDelete();
    if (best < 0) {                                       // khong thay mang da luu nao (hoac da thu het)
        _tried_mask = 0; _wifi_failures++; backoff(2000);
        applog_set("wifi", false, "không thấy mạng đã lưu");
        return;
    }
    _tried_mask |= (1u << best); _wifi_profile_index = best;
    WifiProfile& profile = _profiles[best];
    WiFi.begin(profile.ssid, profile.pass);
    _wifi_attempt_started = now; _wifi_attempting = true; _attempt_timeout = 9000;
    Serial.printf("WiFi: thu ket noi %s (%d dBm)\n", profile.ssid, best_rssi);
}

void WifiMgr::connectTemp(const char* ssid, const char* pass) {
    if (!ssid || !ssid[0]) return;
    WiFi.disconnect(false, false);
    WiFi.mode(_wifi_ap_started ? WIFI_AP_STA : WIFI_STA);      // dang phat AP cau hinh thi giu AP de trang web khong bi cat dot ngot
    WiFi.begin(ssid, pass ? pass : "");
    _wifi_attempting = true; _wifi_attempt_started = millis(); _attempt_timeout = 12000; _tried_mask = 0; _fast_done = true;
    Serial.printf("WiFi: ket noi tam %s (khong luu)\n", ssid);
}
void WifiMgr::suspend() {
    if (_wifi_suspended) return;
    _wifi_suspended = true; _wifi_attempting = false;
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
    _wifi_ap_started = false; _is_ap_mode = false;
}
void WifiMgr::resume() {
    if (!_wifi_suspended) return;
    _wifi_suspended = false;
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(WIFI_PS_MIN_MODEM);
    _wifi_failures = 0; _wifi_profile_index = 0; _wifi_attempting = false;
    _wifi_next_attempt = millis() + 500;
}

void WifiMgr::setDirectAP(bool on) {
    if (on == _direct_ap) return;
    _direct_ap = on;
    if (on) {
        _wifi_attempting = false; _scanning = false;
        WiFi.disconnect(false, false);
        WiFi.mode(WIFI_AP);
        WiFi.softAP("smart display", apPass(), 6, 0, 4);
        esp_wifi_set_bandwidth(WIFI_IF_AP, WIFI_BW_HT40);   // kenh 40 MHz (dien thoai khong ho tro se tu ha ve 20 MHz)
        WiFi.setTxPower(WIFI_POWER_19_5dBm);
        _is_ap_mode = true; _wifi_ap_started = true;
    } else {
        WiFi.softAPdisconnect(true);
        _wifi_ap_started = false; _is_ap_mode = false;
        WiFi.mode(WIFI_STA);
        _wifi_failures = 0; _wifi_attempting = false; _fast_done = false; _scanning = false; _tried_mask = 0;
        _wifi_next_attempt = millis() + 300;                // vong lap tu ket noi lai WiFi nha
    }
}
bool WifiMgr::isDirectAP() { return _direct_ap; }

void WifiMgr::loadProfiles() {
    _prefs.begin("wifimgr", true);
    _profile_count = _prefs.getInt("count", 0);
    if (_profile_count < 0) _profile_count = 0;
    if (_profile_count > MAX_PROFILES) _profile_count = MAX_PROFILES;
    for (int i = 0; i < _profile_count; i++) {
        char key[16]; snprintf(key, sizeof(key), "s%d", i); String s = _prefs.getString(key, "");
        snprintf(key, sizeof(key), "p%d", i); String p = _prefs.getString(key, "");
        s.toCharArray(_profiles[i].ssid, sizeof(_profiles[i].ssid)); p.toCharArray(_profiles[i].pass, sizeof(_profiles[i].pass));
    }
    _prefs.end();
}

bool WifiMgr::connect(const char* ssid, const char* password, uint32_t timeout_ms) {
    if (!ssid) return false;
    WiFi.mode(WIFI_STA); WiFi.begin(ssid, password ? password : "");
    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - start) < timeout_ms) { delay(50); }
    return WiFi.status() == WL_CONNECTED;
}

bool WifiMgr::connectBest() {
    if (_profile_count <= 0) { startAP(); return false; }
    _wifi_profile_index = 0; _wifi_failures = 0; _wifi_attempting = false;
    _wifi_next_attempt = millis();
    if (!_wifi_ap_started) WiFi.mode(WIFI_STA);
    return isConnected();
}
void WifiMgr::disconnect() { WiFi.disconnect(false, false); _wifi_attempting = false; _wifi_next_attempt = millis() + 1000; }
static char s_appw[9] = {0};
const char* WifiMgr::apPass() {
    if (s_appw[0]) return s_appw;
    Preferences p; p.begin("wifi_ap", false);
    p.getString("pw", s_appw, sizeof(s_appw));          // getString tra do dai gom ca '\0' -> khong dung gia tri tra ve de kiem tra
    if (strlen(s_appw) != 8) {
        static const char cs[] = "abcdefghjkmnpqrstuvwxyz23456789";   // bo ky tu de nham (i l o 0 1)
        for (int i = 0; i < 8; i++) s_appw[i] = cs[esp_random() % (sizeof(cs) - 1)];
        s_appw[8] = 0; p.putString("pw", s_appw);
    }
    p.end();
    return s_appw;
}
void WifiMgr::resetApPass() { Preferences p; p.begin("wifi_ap", false); p.remove("pw"); p.end(); s_appw[0] = 0; apPass(); }   // chi goi khi khoi phuc goc
void WifiMgr::startAP() { _is_ap_mode = true; WiFi.mode(WIFI_AP_STA); WiFi.softAP("smart display", apPass()); _wifi_ap_started = true; web_server_init(); }
bool WifiMgr::isAPMode() { return _is_ap_mode; }
String WifiMgr::getAPIP() { return WiFi.softAPIP().toString(); }
bool WifiMgr::isConnected() { return WiFi.status() == WL_CONNECTED; }
IPAddress WifiMgr::localIP() { return WiFi.localIP(); }
String WifiMgr::getCurrentSsid() { return WiFi.SSID(); }
int32_t WifiMgr::getRssi() { return WiFi.RSSI(); }
void WifiMgr::scan() { WiFi.scanDelete(); WiFi.scanNetworks(true, false); _scan_count = 0; }
int WifiMgr::getScanCount() { int n = WiFi.scanComplete(); if (n >= 0) _scan_count = n; return _scan_count; }
bool WifiMgr::getScanResult(int index, ScanResult* out) {
    if (!out) return false;
    int n = WiFi.scanComplete(); if (n < 0) n = _scan_count;
    if (index < 0 || index >= n) return false;
    String s = WiFi.SSID(index); s.toCharArray(out->ssid, sizeof(out->ssid));
    out->rssi = WiFi.RSSI(index); out->encryptionType = (uint8_t)WiFi.encryptionType(index);
    out->encrypted = (out->encryptionType != WIFI_AUTH_OPEN); return true;
}
bool WifiMgr::isScanComplete() { return WiFi.scanComplete() >= 0; }
int WifiMgr::getProfileCount() { return _profile_count; }
bool WifiMgr::getProfile(int index, WifiProfile* out) {
    if (!out || index < 0 || index >= _profile_count) return false;
    *out = _profiles[index]; return true;
}
int WifiMgr::findProfile(const char* ssid) {
    if (!ssid) return -1;
    for (int i = 0; i < _profile_count; i++) if (strcmp(_profiles[i].ssid, ssid) == 0) return i;
    return -1;
}
bool WifiMgr::addOrUpdateProfile(const char* ssid, const char* pass) {
    if (!ssid || strlen(ssid) == 0) return false;
    int idx = findProfile(ssid);
    if (idx < 0) {
        if (_profile_count >= MAX_PROFILES) { for (int i = 1; i < _profile_count; i++) _profiles[i - 1] = _profiles[i]; _profile_count--; }
        idx = _profile_count++; strncpy(_profiles[idx].ssid, ssid, sizeof(_profiles[idx].ssid) - 1);
    }
    strncpy(_profiles[idx].pass, pass ? pass : "", sizeof(_profiles[idx].pass) - 1); _save_profiles_to_nvs(); return true;
}
bool WifiMgr::removeProfile(const char* ssid) {
    int idx = findProfile(ssid); if (idx < 0) return false;
    for (int i = idx + 1; i < _profile_count; i++) _profiles[i - 1] = _profiles[i];
    _profile_count--; _save_profiles_to_nvs(); return true;
}
void WifiMgr::clearAllProfiles() { _profile_count = 0; memset(_profiles, 0, sizeof(_profiles)); _save_profiles_to_nvs(); }