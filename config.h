#pragma once
#include "pins.h"
#include "app_manager.h"

#define LVGL_BUFFER_ROWS 40
#define MAX_MEDIA_FILES 100
#define HOME_BG_PATH "/home_bg.jpg"      // anh nen Home: JPEG <=320x240 (web da doi dinh dang/xoay)

struct XiaoZhiConfig {
    char server_url[128];
    char token[64];
    char mcp_endpoint[128];
    uint16_t port;
    char websocket_path[64];
};

struct SystemSettings {
    bool wifi_enabled;
    bool bluetooth_enabled;
    bool gps_enabled;
    char wifi_ssid[32];
    char wifi_pass[64];
    uint8_t brightness;
    uint8_t volume;
    uint8_t mic_gain;
    uint16_t slideshow_delay_ms;
    uint8_t  rot_mode;           // xoay man hinh: 0 tu dong (MPU), 1 tu dong dao chieu, 2 ngang, 3 ngang lat 180, 4 doc (rot 0), 5 doc (rot 2)
    uint8_t  touch_inset;        // vien cam ung bi hop che (px, 0-24): vung cham duoc co the keo gian ra sat mep
    uint16_t sleep_s;            // tu tat man hinh sau N giay khong cham (0 = khong bao gio)
    char city[32];
    char country[8];
    char web_pass[24];           // mat khau trang web (Basic auth, user "admin"); rong = khong khoa
    bool wifi_connected;
    int wifi_rssi;
    float sea_level_pressure_hpa;
    XiaoZhiConfig xiaozhi;
};

extern SystemSettings g_settings;

void config_save_to_nvs();
void config_load_from_nvs();
void config_factory_reset_keep_xiaozhi();
extern volatile bool g_home_bg_dirty;   // web vua doi anh nen -> Home ve lai
bool   home_bg_exists();
void   home_bg_remove();
bool   home_bg_save_from_file(const char* src_path);
size_t home_bg_size();