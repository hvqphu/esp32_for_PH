#include "display.h"
#include "pins.h"
#include <Arduino.h>

LGFX lcd;
static uint8_t s_brightness = 80;

void display_init() {
    pinMode(TFT_BL, OUTPUT);
    digitalWrite(TFT_BL, LOW);       // den nen TAT trong luc khoi tao panel (tranh chop hinh cu / man trang luc reset)
    lcd.init();
    lcd.setRotation(1);              // Xoay ngang 320x240
    lcd.fillScreen(TFT_BLACK);
    lcd.enableLight(0);              // gan PWM den nen, van tat; do sang that duoc dat sau (display_set_brightness)
    lcd.setBrightness((uint8_t)(s_brightness * 255 / 100));
    Serial.println("Display init OK");
}

static int s_rot = 1;
int display_rotation() { return s_rot; }
int screen_w() { return (s_rot & 1) ? 320 : 240; }
int screen_h() { return (s_rot & 1) ? 240 : 320; }
void display_set_rotation(int r) {
    r &= 3;
    if (r == s_rot) return;
    bool res_change = ((r ^ s_rot) & 1) != 0;     // ngang <-> doc
    s_rot = r;
    lcd.setRotation(r);
    if (res_change) lvgl_set_resolution(screen_w(), screen_h());
}

void display_set_brightness(uint8_t percent) {
    if (percent > 100) percent = 100;
    s_brightness = percent;
    lcd.setBrightness((uint8_t)(percent * 255 / 100));
}

uint8_t display_get_brightness() {
    return s_brightness;
}