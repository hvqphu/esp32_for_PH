#pragma once
#include "app_manager.h"

// ---- Anh nen dung chung (Home, Media...): JPEG /home_bg.jpg giai ma vao bo dem RGB565 trong PSRAM ----
struct Wallpaper { uint8_t* buf = nullptr; lv_img_dsc_t dsc; };
lv_obj_t* wallpaper_create(lv_obj_t* parent, Wallpaper& w);   // tra ve doi tuong anh (da dua ra sau cung) hoac nullptr neu chua co anh nen
void      wallpaper_free(Wallpaper& w);                       // goi SAU khi da xoa man hinh

class HomeApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "Home"; }
    const char* getIcon() override { return LV_SYMBOL_HOME; }

    // Goi khi anh nen thay doi -> rebuild UI
    void refresh_background();

private:
    struct AppIcon {
        AppId id;
        const char* name;
        const char* symbol;
        lv_color_t color;
    };

    static const AppIcon icons_[];
    static const int     icon_count_;

    lv_obj_t* screen_ = nullptr;
    lv_obj_t* drawer_ = nullptr;     // ngan keo o duoi: keo len = hien hang app, ha xuong = chi con tay nam
    lv_obj_t* row_ = nullptr;        // hang app ngang trong ngan keo (vuot ngang de xem them)
    Wallpaper wp_;
    bool drawer_open_ = true;
    void set_drawer(bool open, bool anim);
    static void on_drawer_gesture(lv_event_t* e);
    static void on_handle_click(lv_event_t* e);
    static void on_screen_click(lv_event_t* e);

    void create_ui();
    void create_row(lv_obj_t* parent);
    static void on_icon_clicked(lv_event_t* e);
};
extern HomeApp homeApp;
