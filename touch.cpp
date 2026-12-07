#include "display.h"
#include "touch.h"
#include <Arduino.h>
#include "screen_sleep.h"
#include "config.h"

int display_rotation();   // display.cpp
TouchDriver touch;

bool TouchDriver::begin() {
    Wire.begin(TOUCH_SDA, TOUCH_SCL);
    Wire.setClock(100000);     // 100 kHz: on dinh hon voi day noi MPU/BMP dai (cam ung doc 6 byte van nhanh)

    Wire.beginTransmission(TOUCH_ADDR_FT);
    if (Wire.endTransmission() == 0) {
        addr_ = TOUCH_ADDR_FT;
        available_ = true;
        Serial.println("Touch: FT6x36 found");
        return true;
    }

    Wire.beginTransmission(TOUCH_ADDR_CST);
    if (Wire.endTransmission() == 0) {
        addr_ = TOUCH_ADDR_CST;
        available_ = true;
        Serial.println("Touch: CST series found");
        return true;
    }

    Serial.println("Touch: No controller found");
    available_ = false;
    return false;
}

bool TouchDriver::read(int16_t *x, int16_t *y, bool *pressed) {
    if (!available_) {
        *pressed = false;
        return false;
    }

    Wire.beginTransmission(addr_);
    Wire.write(0x02);
    if (Wire.endTransmission(false) != 0) {
        *pressed = false;
        return false;
    }

    Wire.requestFrom((int)addr_, 6);
    if (Wire.available() < 6) {
        *pressed = false;
        return false;
    }

    uint8_t buf[6];
    for (int i = 0; i < 6; i++) buf[i] = Wire.read();

    uint8_t points = buf[0] & 0x0F;
    if (points == 0) {
        *pressed = false;
        return true;
    }

    int16_t nx = ((buf[1] & 0x0F) << 8) | buf[2];    // toa do tho cua tam cam ung: 0..239 x 0..319 (doc, rotation 0)
    int16_t ny = ((buf[3] & 0x0F) << 8) | buf[4];

    // Doi sang toa do man hinh theo huong hien tai (lcd.setRotation r: xoay thuan chieu kim dong ho r*90 do)
    int rot = display_rotation();
    int W, H;
    switch (rot) {
        // Doc: thuc te cam ung bi nguoc 2 truc o ban 6.0 -> doi cho hai cong thuc rot 0 / rot 2
        case 0:  *x = 239 - nx;           *y = 319 - ny;            W = 240; H = 320; break;
        case 2:  *x = nx;                 *y = ny;                  W = 240; H = 320; break;
        case 3:  *x = ny;                 *y = 239 - nx;            W = 320; H = 240; break;
        default: *x = 319 - ny;           *y = nx;                  W = 320; H = 240; break;   // rot 1: ngang binh thuong (nhu truoc day)
    }

    // Hop may che vien man hinh: chi cham duoc vung giua -> keo gian vung do ra toan man hinh (cai dat > Vien cam ung)
    int m = g_settings.touch_inset;
    if (m > 0 && m < 40) {
        *x = (int16_t)(((int)*x - m) * (W - 1) / (W - 1 - 2 * m));
        *y = (int16_t)(((int)*y - m) * (H - 1) / (H - 1 - 2 * m));
    }

    if (*x < 0) *x = 0;
    if (*x >= W) *x = W - 1;
    if (*y < 0) *y = 0;
    if (*y >= H) *y = H - 1;

    *pressed = true;
    return true;
}

void TouchDriver::lvgl_read(lv_indev_drv_t *drv, lv_indev_data_t *data) {
    int16_t x, y;
    bool pressed;
    bool ok = touch.read(&x, &y, &pressed);
    if (screen_sleep_swallow(ok && pressed)) { data->state = LV_INDEV_STATE_REL; return; }   // dang ngu / vua danh thuc
    if (ok && pressed) {
        data->point.x = x;
        data->point.y = y;
        data->state = LV_INDEV_STATE_PR;
    } else {
        data->state = LV_INDEV_STATE_REL;
    }
}