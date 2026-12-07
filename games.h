#pragma once
#include "app_manager.h"
#include <Arduino.h>
#include "home.h"

// App "Giai tri": 8 tro choi nho. Xep hinh, Chim bay, Pha gach, 2048 choi duoc ca man hinh ngang va doc (theo huong dang dung); Ran san moi chi ngang; Nhay cao, Dua xe, Ban may bay chi doc; nut Tam dung trong moi tro.
// Do hoa theo kieu tile/sprite cua may NES: moi hinh la bitmap 1-bit vai byte, nen/man choi sinh bang thuat toan -> ca 4 tro chi ~ vai KB ma nguon, khong co file anh nao.
class GamesApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "Giai tri"; }
    const char* getIcon() override { return LV_SYMBOL_SHUFFLE; }
private:
    lv_obj_t* screen_ = nullptr;
    Wallpaper wp_;                       // anh nen Home sau menu
    int  start_id_ = -1;                 // tro duoc chon -> chay trong onUpdate (ngoai ham xu ly su kien LVGL)
    lv_obj_t* best_lbl_[8] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    static void on_tile(lv_event_t* e);
    void refresh_best();
};
extern GamesApp gamesApp;
