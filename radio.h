#pragma once
#include <lvgl.h>
#include "app_manager.h"

// Radio online: phat luong MP3 (Icecast/Shoutcast, http hoac https) qua WiFi.
// Danh sach dai: mac dinh trong code; them / xoa dai bang trang web (muc Radio) hoac sua file /radio.txt tren the SD (moi dong "Ten|URL").
class RadioApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "Radio"; }
    const char* getIcon() override { return LV_SYMBOL_WIFI; }
private:
    lv_obj_t* screen_ = nullptr;
};

extern RadioApp radioApp;

// Danh sach dai (dung boi trang web de them / xoa; luu trong the SD /radio.txt, toi da 40 dai)
int radio_station_count();
const char* radio_station_name(int i);
const char* radio_station_url(int i);
bool radio_station_add(const char* name, const char* url, const char** err);   // false + err neu khong hop le
bool radio_station_remove(int i);
