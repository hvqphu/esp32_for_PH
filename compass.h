#pragma once
#include "app_manager.h"
#include "mpu9250.h"
#include <TinyGPSPlus.h>

class CompassApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "MPU"; }
    const char* getIcon() override { return LV_SYMBOL_GPS; }

private:
    lv_obj_t* screen_ = nullptr;
    // 3 bieu do (Gia toc / Con quay / Tu truong), moi bieu do 3 duong X-Y-Z
    lv_obj_t* chart_[3] = {nullptr};
    lv_chart_series_t* ser_[3][3] = {};
    lv_obj_t* hdr_[3] = {nullptr};       // dong so lieu X/Y/Z tren moi bieu do
    lv_obj_t* ring_ = nullptr;
    lv_obj_t* shaft_ = nullptr;
    lv_obj_t* head_ = nullptr;
    lv_obj_t* deg_lbl_ = nullptr;
    lv_obj_t* info_[6] = {nullptr};      // goc nghieng, nhiet do, ap suat, do cao, |a|

    TinyGPSPlus gps_;
    bool mpu_ok_ = false;
    bool mag_ = false;            // MPU co cam bien tu (AK8963) khong; khong co -> do thi thu 3 la goc nghieng, la ban theo GPS
    bool baro_ok_ = false;
    uint32_t cal_end_ms_ = 0;     // dang hieu chuan neu > 0
    float p_hpa_ = 0, alt_m_ = 0; // loc ap suat/do cao
    float hx_ = 0, hy_ = 1;      // vector huong (loc nhieu)
    uint32_t gps_start_ms_ = 0;
    bool gps_fallback_done_ = false;

    void create_ui();
    void update_needle(float heading);
    static void on_calibrate(lv_event_t* e);
};
extern CompassApp compassApp;
