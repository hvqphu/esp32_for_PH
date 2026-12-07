#pragma once
#include <lvgl.h>
#include "app_manager.h"

// Quet camera an: quet WiFi xung quanh, cham diem nghi ngo (ten mang, hang san xuat theo MAC, mang mo), dinh vi bang cuong do tin hieu.
class CamScanApp : public AppBase {
public:
    void onCreate() override {}
    void onDestroy() override {}
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "Quét camera"; }
    const char* getIcon() override { return LV_SYMBOL_EYE_CLOSE; }
private:
    lv_obj_t* screen_ = nullptr;
};
// Quet xuyen tuong (cam bien WiFi CSI): phat hien chuyen dong / nhip tho tu nhieu loan tin hieu giua may va router.
class WallApp : public AppBase {
public:
    void onCreate() override {}
    void onDestroy() override {}
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "Quét xuyên tường"; }
    const char* getIcon() override { return LV_SYMBOL_LOOP; }
private:
    lv_obj_t* screen_ = nullptr;
};
extern CamScanApp camScanApp;
extern WallApp wallApp;
