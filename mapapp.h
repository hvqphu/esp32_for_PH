#pragma once
#include <lvgl.h>
#include "app_manager.h"

// App Ban do: ban do truc tuyen qua WiFi (o ban do JPEG 256x256 cua Esri, luu dem trong PSRAM - KHONG can the nho).
// Keo de di chuyen, cham 2 lan de phong to, nut +/-, doi Duong/Ve tinh, danh sach thanh pho, cham vi tri GPS, thuoc ty le.
class MapApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "Ban do"; }
    const char* getIcon() override { return LV_SYMBOL_IMAGE; }
};

extern MapApp mapApp;
