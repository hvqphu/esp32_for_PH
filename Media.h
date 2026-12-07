#pragma once
#include "app_manager.h"
#include "home.h"

// App "Media": danh sach cuon (kieu Cai dat): Anh, Video, Nhac, Ghi am, Audio FX.
// Ho tro man hinh doc (portrait) - bo cuc dung chieu rong hien tai.
class MediaApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    const char* getName() override { return "Media"; }
    const char* getIcon() override { return LV_SYMBOL_DIRECTORY; }
private:
    lv_obj_t* screen_ = nullptr;
    static void on_row(lv_event_t* e);
};
extern MediaApp mediaApp;
