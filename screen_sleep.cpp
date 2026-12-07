#include "screen_sleep.h"
#include "config.h"
#include "display.h"
#include "touch.h"
#include "app_manager.h"

static bool     s_asleep = false;
static bool     s_wake_hold = false;     // vua danh thuc: bo qua cho toi khi nha tay
static uint32_t s_last_act = 0, s_last_loop = 0, s_last_tap = 0;
static bool     s_was_down = false;

bool screen_sleeping() { return s_asleep; }
void screen_sleep_activity() { s_last_act = millis(); }

void screen_sleep_now() {
    if (s_asleep) return;
    s_asleep = true; s_was_down = false; s_last_tap = 0;
    lcd.setBrightness(0);
}

void screen_sleep_wake() {
    s_last_act = millis();
    if (!s_asleep) return;
    s_asleep = false;
    s_wake_hold = true;                  // ngon tay dang cham de danh thuc khong duoc gui toi LVGL
    display_set_brightness(g_settings.brightness);
}

bool screen_sleep_swallow(bool pressed) {
    if (s_asleep) return true;
    if (s_wake_hold) { if (pressed) return true; s_wake_hold = false; }
    if (pressed) s_last_act = millis();
    return false;
}

void screen_sleep_loop() {
    uint32_t now = millis();
    if (now - s_last_loop > 1500) s_last_act = now;   // vua thoat app chay vong lap rieng (video, game...) -> tinh la co thao tac
    s_last_loop = now;

    if (s_asleep) {
        int16_t x, y; bool p = false;
        if (touch.read(&x, &y, &p)) {
            if (p && !s_was_down) {
                if (s_last_tap && now - s_last_tap < 500) { s_last_tap = 0; screen_sleep_wake(); s_was_down = p; return; }
                s_last_tap = now;
            }
            s_was_down = p;
        }
        return;
    }
    // Tu ngu bo qua GPS, Ban do, Nhay theo nhac, Thoi tiet, AI chat (cham 2 lan o Home van ngu duoc)
    AppId cur = AppManager::instance().getCurrentAppId();
    if (cur == APP_GPS || cur == APP_MAP || cur == APP_IR || cur == APP_CAMSCAN || cur == APP_WALL || cur == APP_VISUALIZER || cur == APP_WEATHER || cur == APP_AI_CHAT || cur == APP_UPLOAD) { s_last_act = now; return; }
    uint16_t sec = g_settings.sleep_s;
    if (sec && now - s_last_act > (uint32_t)sec * 1000u) screen_sleep_now();
}
