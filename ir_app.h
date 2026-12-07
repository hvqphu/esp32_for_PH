#pragma once
#include <lvgl.h>
#include "app_manager.h"

// App "Hong ngoai": dieu khien hong ngoai da nang.
//  - Du lieu lenh nam tren the SD, thu muc /ir (toi da 1 GB), dinh dang Flipper ".ir" (vd: tai kho Flipper-IRDB roi chep vao /ir)
//  - Phat: GPIO IR_TX_PIN (pins.h) qua transistor + LED hong ngoai; Hoc lenh: mat thu (VS1838/TSOP) o IR_RX_PIN
//  - Do ma: tu gui lan luot lenh "Power" cua cac file trong thu muc de tim loai phu hop voi thiet bi
class IrApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "Hong ngoai"; }
    const char* getIcon() override { return LV_SYMBOL_EYE_OPEN; }
private:
    lv_obj_t* screen_ = nullptr;
};
extern IrApp irApp;
