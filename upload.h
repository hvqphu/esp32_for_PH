#pragma once
#include "app_manager.h"
#include <Arduino.h>
#include "home.h"

// App "Tai len": chi khi vao app nay thi web tai len moi mo. WiFi chay toc do toi da (khong ngu modem, cong suat 19.5 dBm),
// ghi the SD theo khoi 64 KB (dem PSRAM), tep dang tai do ma mat ket noi thi bi xoa (tep/phan video da xong van con).
// Nut duoi cho chuyen giua WiFi router va WiFi truc tiep (ESP tu phat "smart display").
class UploadApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "Tai len"; }
    const char* getIcon() override { return LV_SYMBOL_UPLOAD; }
private:
    lv_obj_t* screen_ = nullptr;
    Wallpaper wp_;
    lv_obj_t *ip_ = nullptr, *info_ = nullptr, *bar_ = nullptr, *file_ = nullptr, *speed_ = nullptr, *btn_lbl_ = nullptr;
    bool toggle_ = false;
    uint32_t last_ui_ = 0;
    static void on_toggle(lv_event_t* e);
    void refresh();
};
extern UploadApp uploadApp;
