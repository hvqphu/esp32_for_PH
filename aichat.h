#ifndef AICHAT_H
#define AICHAT_H

#include <lvgl.h>
#include "app_manager.h"

// AI Chat (XiaoZhi). Buoc 1: che do AI (tat web/GPS...). Buoc 2: OTA/ma kich hoat qua HTTPS.
// Buoc 3: WebSocket + hello + chat bang CHU (gui "detect text", nhan cau tra loi hien tren man hinh).
class AiChatApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    virtual ~AiChatApp() {}

    const char* getName() override { return "AI Chat"; }
    const char* getIcon() override { return LV_SYMBOL_CALL; }

private:
    lv_obj_t* screen_ = nullptr;
    lv_obj_t* ram_lbl_ = nullptr;
    lv_obj_t* res_lbl_ = nullptr;
    lv_obj_t* btn_ota_ = nullptr;
    lv_obj_t* btn_chat_ = nullptr;
    bool gps_was_on_ = false;
    bool probe_pending_ = false;
    bool chat_pending_ = false;
    uint32_t free_before_ = 0, max_before_ = 0;
    uint32_t last_ms_ = 0;

    void create_ui();
    void shutdown_extras();
    void restore_extras();
    void refresh_ram();
    void do_probe();            // buoc 2: OTA
    void enter_ai_mode();       // khoi dong lai vao che do AI toi gian (ai_mode.cpp)
    void set_status(const char* s, uint32_t color);
    static void on_ota_click(lv_event_t* e);
    static void on_chat_click(lv_event_t* e);
};
extern AiChatApp aichatApp;
#endif
