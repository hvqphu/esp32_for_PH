#pragma once
#include "app_manager.h"
#include <Arduino.h>

class PhotoApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "Ảnh"; }
    const char* getIcon() override { return LV_SYMBOL_IMAGE; }

private:
    lv_obj_t* screen_ = nullptr;
    lv_obj_t* img_obj_ = nullptr;
    lv_obj_t* info_label_ = nullptr;
    lv_obj_t* slide_btn_ = nullptr;
    lv_obj_t* slide_label_ = nullptr;
    int current_idx_ = 0;
    bool slideshow_enabled_ = true;
    uint32_t last_change_ms_ = 0;
    int file_count_ = 0;
    char file_names_[100][96];
    void scan_images();
    void show_image();
    bool held_ = false;
    static void on_screen_event(lv_event_t* e);
};

extern PhotoApp photoApp;