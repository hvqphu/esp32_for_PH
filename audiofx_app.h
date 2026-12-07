#pragma once
#include "app_manager.h"
#include <lvgl.h>

// App "Audio FX" (trong Media): phat WAV tu the nho, chinh EQ / nen / delay / reverb ngay luc phat.
// Vao app: ampli loa tren bo TAT (codec van phat) -> lay tin hieu ngo vao ampli dua ra ampli ngoai; bat lai bang cong tac.
// Ho tro man hinh doc.
class AudioFxApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "Audio FX"; }
    const char* getIcon() override { return LV_SYMBOL_SETTINGS; }
};
extern AudioFxApp audioFxApp;
