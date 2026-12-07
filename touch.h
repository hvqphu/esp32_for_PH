#pragma once
#include <lvgl.h>
#include <Wire.h>
#include "pins.h"

#define TOUCH_ADDR_FT   0x38
#define TOUCH_ADDR_CST  0x15

class TouchDriver {
public:
    bool begin();
    bool read(int16_t *x, int16_t *y, bool *pressed);
    static void lvgl_read(lv_indev_drv_t *drv, lv_indev_data_t *data);

private:
    uint8_t addr_ = 0;
    bool available_ = false;
};

extern TouchDriver touch;