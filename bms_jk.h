#pragma once
#include <lvgl.h>
#include "app_manager.h"

// App BMS: ket noi BLE toi mach JK BMS (Jikong) va CHI DOC thong so (khong gui lenh ghi cau hinh).
// Man Home: vong cung % pin, ap/dong, cell cao/thap, dung luong, nhiet. Man Status: thong so chinh co dinh,
// phia duoi chon doc lap "Dien ap cell" / "Dien tro cell".
class BmsApp : public AppBase {
public:
    void onCreate() override {}
    void onDestroy() override {}
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "BMS pin"; }
    const char* getIcon() override { return LV_SYMBOL_BATTERY_FULL; }
private:
    lv_obj_t* screen_ = nullptr;
};
extern BmsApp bmsApp;

// CHE DO BMS (nhu che do AI): vao app BMS -> khoi dong lai toi gian (khong WiFi/web/SD/kiem tra cam bien), khoi tao BLE truoc het de co RAM trong. Bam "Quay lai" -> khoi dong lai binh thuong.
bool bms_mode_requested();    // goi dau setup(): true neu vua khoi dong lai de vao che do BMS
bool bms_mode_active();
void bms_early_ble();
void bms_mode_run();          // giao dien + BLE cua che do BMS (khong tro ve); goi sau display_init() va touch.begin()         // goi ngay sau bms_mode_requested() == true
