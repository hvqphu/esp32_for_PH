#include <Arduino.h>
#include <LittleFS.h>
#include "config.h"
#include "display.h"
#include "touch.h"
#include "audio_manager.h"
#include "wifi_manager.h"
#include "app_manager.h"
#include "status_bar.h"
#include "web_server.h"

#include "home.h"
#include "calculator.h"
#include "timer.h"
#include "settings.h"
#include "photo.h"
#include "music.h"
#include "visualizer.h"
#include "recorder.h"
#include "gps.h"
#include "timesrc.h"
#include "weather.h"
#include "compass.h"
#include "aichat.h"
#include "video.h"
#include "media.h"
#include "games.h"
#include "upload.h"
#include "autorotate.h"
#include "audiofx_app.h"
#include "radio.h"
#include "mapapp.h"
#include "ir_app.h"
#include "wifi_tools.h"
#include "bms_jk.h"
#include "vi_font.h"
#ifndef LV_THEME_DEFAULT_DARK
#define LV_THEME_DEFAULT_DARK 1
#endif
#include "boot_screen.h"
#include "audiofx.h"
#include "applog.h"
#include "ai_mode.h"
#include "screen_sleep.h"
#include "power.h"

extern HomeApp        homeApp;
extern CalculatorApp  calculatorApp;
extern TimerApp       timerApp;
extern SettingsApp    settingsApp;
extern PhotoApp       photoApp;
extern MusicApp       musicApp;
extern VisualizerApp  visualizerApp;
extern RecorderApp    recorderApp;
extern GpsApp         gpsApp;
extern WeatherApp     weatherApp;
extern CompassApp     compassApp;
extern AiChatApp      aichatApp;
extern VideoApp       videoApp;
extern MediaApp       mediaApp;
extern GamesApp       gamesApp;
extern UploadApp      uploadApp;
extern AudioFxApp     audioFxApp;
extern RadioApp       radioApp;
extern MapApp         mapApp;
extern IrApp          irApp;
extern CamScanApp     camScanApp;
extern WallApp        wallApp;
extern BmsApp         bmsApp;

SystemSettings g_settings;

static lv_disp_draw_buf_t draw_buf;
static lv_color_t* buf1 = nullptr;      // cap phat trong PSRAM (tiet kiem ~25 KB RAM trong)
static lv_disp_drv_t disp_drv;
static lv_indev_drv_t indev_drv;

static void disp_flush(lv_disp_drv_t *disp, const lv_area_t *area, lv_color_t *color_p) {
    uint32_t w = area->x2 - area->x1 + 1;
    uint32_t h = area->y2 - area->y1 + 1;
    lcd.startWrite();
    lcd.setAddrWindow(area->x1, area->y1, w, h);
    lcd.writePixels((lgfx::rgb565_t*)&color_p->full, w * h);
    lcd.endWrite();
    lv_disp_flush_ready(disp);
}

static void lvgl_tick_cb(void*) { lv_tick_inc(2); }

static lv_disp_t* s_disp = nullptr;
void lvgl_set_resolution(int w, int h) {        // goi khi doi huong ngang <-> doc (bo dem ve du cho ca hai: 320 x so dong)
    disp_drv.hor_res = w;
    disp_drv.ver_res = h;
    if (s_disp) lv_disp_drv_update(s_disp, &disp_drv);
}

static lv_style_t s_vi_style;
static lv_theme_t s_vi_theme;
static void vi_theme_apply(lv_theme_t*, lv_obj_t* obj) {
    if (lv_obj_get_parent(obj) == NULL) lv_obj_add_style(obj, &s_vi_style, 0);   // man hinh (khong co cha)
}

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println("\n=== Smart Screen Boot === (ban 9.35 BMS-JK)");
    const bool bms_mode = bms_mode_requested();
    if (bms_mode) bms_early_ble();   // truoc moi thu khac: RAM trong con nguyen
    sensor_power(true);          // BAT NGUON CAM BIEN TRUOC TIEN (GPS/MPU/BMP, doi ~250 ms) roi moi khoi tao / kiem tra gi khac

    // CHE DO BMS: toi gian nhu che do AI (khong LVGL/WiFi/web/SD/cam bien), BLE da khoi tao o tren; giao dien ve bang LovyanGFX
    if (bms_mode) {
        config_load_from_nvs();
        display_init();
        display_set_rotation(2);                        // doc 240x320
        display_set_brightness(g_settings.brightness);
        touch.begin();
        bms_mode_run();                                 // khong tro ve
    }

    // CHE DO AI: khoi dong toi gian (khong LVGL/LittleFS/cam bien/web/GPS/SD) de nhuong RAM trong cho TLS + WebSocket
    if (ai_mode_requested()) {
        Serial.println("=== AI MODE ===");
        config_load_from_nvs();
        display_init();
        if (g_settings.rot_mode == 3) display_set_rotation(3);   // che do AI: chi ap dung huong ngang co dinh
        display_set_brightness(g_settings.brightness);
        touch.begin();
        ai_mode_run();           // WifiMgr::init() chay trong ai_main (sau khi xin stack)            // khong tro ve
    }

    config_load_from_nvs();
    timesrc_init();              // mui gio +7 truoc moi thu
    AudioFx::load();             // thong so Audio FX (EQ/nen/delay/reverb) tu NVS
    bool fs_ok = LittleFS.begin(true);
    if (!fs_ok) Serial.println("LittleFS mount failed");
    else applog_init();
    applog_set("flash", fs_ok, fs_ok ? "ok" : "loi LittleFS");
    display_init();
    display_set_brightness(g_settings.brightness);
    AudioMgr::init();

    bool touch_ok = touch.begin();
    if (!touch_ok) Serial.println("Touch init failed");
    applog_set("touch", touch_ok, touch_ok ? "ok" : "khong khoi tao duoc");
    WifiMgr::init();
    autorotate_init();           // khoi tao MPU doc huong + ap dung huong man hinh
    bootscreen_begin();          // man hinh chao: logo + chu (doi duoc tren web), hien khi cap dien / duoc danh thuc
    bootscreen_checks(touch_ok); // kiem tra toan bo he thong (ke ca cam bien), ghi vao log

    lv_init();
    {
        size_t bytes = sizeof(lv_color_t) * SCREEN_WIDTH * LVGL_BUFFER_ROWS;
        buf1 = (lv_color_t*)heap_caps_aligned_alloc(32, bytes, MALLOC_CAP_SPIRAM);
        bool in_psram = buf1 != nullptr;
        if (!buf1) buf1 = (lv_color_t*)heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        applog_set("lvgl", buf1 != nullptr, buf1 ? (in_psram ? "buffer ve trong PSRAM" : "buffer ve trong RAM trong") : "khong cap phat duoc buffer");
    }
    lv_disp_draw_buf_init(&draw_buf, buf1, NULL, SCREEN_WIDTH * LVGL_BUFFER_ROWS);

    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = screen_w();                     // theo huong dang dung (khong co dinh 320x240: che do khoa doc se bi lech)
    disp_drv.ver_res = screen_h();
    disp_drv.flush_cb = disp_flush;
    disp_drv.draw_buf = &draw_buf;
    s_disp = lv_disp_drv_register(&disp_drv);
    // Theme voi font tieng Viet co dau (nut, ban phim, hop thoai...); ky hieu LV_SYMBOL lay tu montserrat (fallback)
    {
        lv_theme_t* base = lv_theme_default_init(s_disp, lv_palette_main(LV_PALETTE_BLUE), lv_palette_main(LV_PALETTE_RED), LV_THEME_DEFAULT_DARK, &vi_font_14);
        // Theme boc ngoai: ep font co dau len MOI man hinh (ke ca lop tren cung / hop thoai), khong phu thuoc font cua theme mac dinh
        lv_style_init(&s_vi_style);
        lv_style_set_text_font(&s_vi_style, &vi_font_14);
        s_vi_theme = *base;
        lv_theme_set_parent(&s_vi_theme, base);
        lv_theme_set_apply_cb(&s_vi_theme, vi_theme_apply);
        lv_disp_set_theme(s_disp, &s_vi_theme);
        lv_obj_add_style(lv_layer_top(), &s_vi_style, 0);   // msgbox, dropdown... nam tren lop nay
        lv_obj_add_style(lv_layer_sys(), &s_vi_style, 0);
        lv_obj_add_style(lv_scr_act(), &s_vi_style, 0);
    }

    lv_indev_drv_init(&indev_drv);
    indev_drv.type = LV_INDEV_TYPE_POINTER;
    indev_drv.read_cb = TouchDriver::lvgl_read;
    lv_indev_drv_register(&indev_drv);

    const esp_timer_create_args_t tick_args = { .callback = &lvgl_tick_cb, .name = "lvgl_tick" };
    esp_timer_handle_t tick_timer;
    esp_timer_create(&tick_args, &tick_timer);
    esp_timer_start_periodic(tick_timer, 2000);

    AppManager::instance().registerApp(APP_HOME,        &homeApp);
    AppManager::instance().registerApp(APP_CALCULATOR,  &calculatorApp);
    AppManager::instance().registerApp(APP_TIMER,       &timerApp);
    AppManager::instance().registerApp(APP_SETTINGS,    &settingsApp);
    AppManager::instance().registerApp(APP_PHOTO,       &photoApp);
    AppManager::instance().registerApp(APP_MUSIC,       &musicApp);
    AppManager::instance().registerApp(APP_VISUALIZER,  &visualizerApp);
    AppManager::instance().registerApp(APP_RECORDER,    &recorderApp);
    AppManager::instance().registerApp(APP_GPS,         &gpsApp);
    AppManager::instance().registerApp(APP_WEATHER,     &weatherApp);
    AppManager::instance().registerApp(APP_COMPASS,     &compassApp);
    AppManager::instance().registerApp(APP_AI_CHAT,     &aichatApp);
    AppManager::instance().registerApp(APP_VIDEO,       &videoApp);
    AppManager::instance().registerApp(APP_MEDIA,       &mediaApp);
    AppManager::instance().registerApp(APP_GAMES,       &gamesApp);
    AppManager::instance().registerApp(APP_UPLOAD,      &uploadApp);
    AppManager::instance().registerApp(APP_AUDIOFX,     &audioFxApp);
    AppManager::instance().registerApp(APP_RADIO,       &radioApp);
    AppManager::instance().registerApp(APP_MAP,         &mapApp);
    AppManager::instance().registerApp(APP_IR,          &irApp);
    AppManager::instance().registerApp(APP_CAMSCAN,     &camScanApp);
    AppManager::instance().registerApp(APP_WALL,        &wallApp);
    AppManager::instance().registerApp(APP_BMS,         &bmsApp);

    homeApp.onCreate();
    calculatorApp.onCreate();
    timerApp.onCreate();
    settingsApp.onCreate();
    photoApp.onCreate();
    musicApp.onCreate();
    visualizerApp.onCreate();
    recorderApp.onCreate();
    gpsApp.onCreate();
    weatherApp.onCreate();
    compassApp.onCreate();
    aichatApp.onCreate();
    videoApp.onCreate();
    mediaApp.onCreate();
    radioApp.onCreate();
    mapApp.onCreate();

    if (!g_settings.gps_enabled) gps_sleep();   // GPS tat trong Cai dat -> cho module ngu ngay luc khoi dong
    applog_set("psram", ESP.getPsramSize() > 0, ESP.getPsramSize() > 0 ? "%u KB" : "khong co (chon OPI PSRAM)", (unsigned)(ESP.getPsramSize()/1024));
    status_bar_init();
    bootscreen_end();            // giu man hinh chao toi thieu ~2 s, toi da ~5 s tinh tu luc bat dau
    openApp(APP_HOME);
    Serial.println("=== Setup done ===");
}

void loop() {
    lv_timer_handler();
    AppManager::instance().update();
    status_bar_update();
    WifiMgr::loop();
    web_server_loop();
    timer_alarm_loop();
    screen_sleep_loop();
    autorotate_loop();
    timesrc_loop();              // khong co WiFi -> lay gio tu GPS
    applog_poll();
    delay(web_server_upload_mode() ? 1 : (screen_sleeping() ? 30 : 5));   // app Tai len: vong lap nhanh de web nhan du lieu nhieu hon
}