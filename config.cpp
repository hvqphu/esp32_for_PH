#include "config.h"
#include <Preferences.h>
#include <cstring>
#include "wifi_manager.h"
#include <LittleFS.h>
#include "sd_card.h"

static Preferences prefs;

void config_save_to_nvs() {
    prefs.begin("syscfg", false);
    prefs.putBool("wifi_on2", g_settings.wifi_enabled);
    prefs.putBool("bt_en", g_settings.bluetooth_enabled);
    prefs.putBool("gps_en", g_settings.gps_enabled);
    prefs.putString("wifi_ssid", g_settings.wifi_ssid);
    prefs.putString("wifi_pass", g_settings.wifi_pass);
    prefs.putUChar("brightness", g_settings.brightness);
    prefs.putUChar("volume", g_settings.volume);
    prefs.putUChar("mic_gain", g_settings.mic_gain);
    prefs.putUShort("slideshow", g_settings.slideshow_delay_ms);
    prefs.putUShort("sleep_s", g_settings.sleep_s);
    prefs.putUChar("tinset", g_settings.touch_inset);
    prefs.putUChar("rotm", g_settings.rot_mode);
    prefs.putString("city", g_settings.city);
    prefs.putString("country", g_settings.country);
    prefs.putString("web_pass", g_settings.web_pass);
    prefs.putFloat("slp_hpa", g_settings.sea_level_pressure_hpa);
    prefs.putString("xz_url", g_settings.xiaozhi.server_url);
    prefs.putString("xz_token", g_settings.xiaozhi.token);
    prefs.putString("xz_mcp", g_settings.xiaozhi.mcp_endpoint);
    prefs.putUShort("xz_port", g_settings.xiaozhi.port);
    prefs.putString("xz_path", g_settings.xiaozhi.websocket_path);
    prefs.end();
}

void config_load_from_nvs() {
    prefs.begin("syscfg", true);
    g_settings.wifi_enabled = prefs.getBool("wifi_on2", true);
    g_settings.bluetooth_enabled = prefs.getBool("bt_en", false);
    g_settings.gps_enabled = prefs.getBool("gps_en", true);
    prefs.getString("wifi_ssid", g_settings.wifi_ssid, sizeof(g_settings.wifi_ssid));
    prefs.getString("wifi_pass", g_settings.wifi_pass, sizeof(g_settings.wifi_pass));
    g_settings.brightness = prefs.getUChar("brightness", 80);
    g_settings.volume = prefs.getUChar("volume", 70);
    g_settings.mic_gain = prefs.getUChar("mic_gain", 50);
    g_settings.slideshow_delay_ms = prefs.getUShort("slideshow", 3000);
    g_settings.sleep_s = prefs.getUShort("sleep_s", 60);
    prefs.getString("web_pass", g_settings.web_pass, sizeof(g_settings.web_pass));
    g_settings.rot_mode = prefs.getUChar("rotm", 0);
    if (g_settings.rot_mode > 5) g_settings.rot_mode = 0;
    g_settings.touch_inset = prefs.getUChar("tinset", 12);
    if (g_settings.touch_inset > 24) g_settings.touch_inset = 12;
    prefs.getString("city", g_settings.city, sizeof(g_settings.city));
    prefs.getString("country", g_settings.country, sizeof(g_settings.country));
    g_settings.sea_level_pressure_hpa = prefs.getFloat("slp_hpa", 1013.25f);
    prefs.getString("xz_url", g_settings.xiaozhi.server_url, sizeof(g_settings.xiaozhi.server_url));
    prefs.getString("xz_token", g_settings.xiaozhi.token, sizeof(g_settings.xiaozhi.token));
    prefs.getString("xz_mcp", g_settings.xiaozhi.mcp_endpoint, sizeof(g_settings.xiaozhi.mcp_endpoint));
    g_settings.xiaozhi.port = prefs.getUShort("xz_port", 8000);
    prefs.getString("xz_path", g_settings.xiaozhi.websocket_path, sizeof(g_settings.xiaozhi.websocket_path));
    prefs.end();
    // Lan khoi dong dau tien: chua co gia tri trong NVS -> dat mac dinh
    if (g_settings.city[0] == 0)    strncpy(g_settings.city, "Hanoi", sizeof(g_settings.city) - 1);
    if (g_settings.country[0] == 0) strncpy(g_settings.country, "VN", sizeof(g_settings.country) - 1);
    if (g_settings.xiaozhi.port == 0) g_settings.xiaozhi.port = 8000;
}

void config_factory_reset_keep_xiaozhi() {
    { Preferences g; g.begin("gps", false); g.clear(); g.end(); }   // xoa Total cua app GPS
    XiaoZhiConfig saved_xz;
    memcpy(&saved_xz, &g_settings.xiaozhi, sizeof(XiaoZhiConfig));
    g_settings.wifi_enabled = true;
    g_settings.bluetooth_enabled = false;
    g_settings.gps_enabled = true;
    memset(g_settings.wifi_ssid, 0, sizeof(g_settings.wifi_ssid));
    memset(g_settings.wifi_pass, 0, sizeof(g_settings.wifi_pass));
    g_settings.brightness = 80;
    g_settings.volume = 70;
    g_settings.mic_gain = 50;
    g_settings.slideshow_delay_ms = 3000;
    g_settings.sleep_s = 60;
    g_settings.touch_inset = 12;
    g_settings.rot_mode = 0;
    strncpy(g_settings.city, "Hanoi", sizeof(g_settings.city) - 1);
    strncpy(g_settings.country, "VN", sizeof(g_settings.country) - 1);
    memset(g_settings.web_pass, 0, sizeof(g_settings.web_pass));
    g_settings.wifi_connected = false;
    g_settings.wifi_rssi = 0;
    g_settings.sea_level_pressure_hpa = 1013.25f;
    memcpy(&g_settings.xiaozhi, &saved_xz, sizeof(XiaoZhiConfig));
    WifiMgr::clearAllProfiles();
    WifiMgr::resetApPass();
    home_bg_remove();
    config_save_to_nvs();
}

volatile bool g_home_bg_dirty = false;
bool home_bg_exists() { return LittleFS.exists(HOME_BG_PATH); }
size_t home_bg_size() {
    if (!LittleFS.exists(HOME_BG_PATH)) return 0;
    File f = LittleFS.open(HOME_BG_PATH, "r");
    if (!f) return 0;
    size_t sz = f.size();
    f.close();
    return sz;
}
void home_bg_remove() {
    if (LittleFS.exists(HOME_BG_PATH)) {
        LittleFS.remove(HOME_BG_PATH);
    }
}
bool home_bg_save_from_file(const char* src_path) {
    if (!src_path) return false;
    home_bg_remove();
    if (!sd_mount()) return false;
    File src = SD_MMC.open(src_path, FILE_READ);
    if (!src) return false;
    File dst = LittleFS.open(HOME_BG_PATH, FILE_WRITE);
    if (!dst) { src.close(); return false; }
    uint8_t buf[4096];
    size_t total = 0;
    while (src.available()) {
        size_t n = src.read(buf, sizeof(buf));
        if (n == 0) break;
        size_t w = dst.write(buf, n);
        if (w != n) { dst.close(); src.close(); home_bg_remove(); return false; }
        total += w;
    }
    dst.close(); src.close();
    return total > 0;
}