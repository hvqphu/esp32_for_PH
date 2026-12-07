#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include "config.h"
#include "pins.h"

class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9341 _panel;
  lgfx::Bus_SPI _bus;
  lgfx::Light_PWM _light;
public:
  LGFX() {
    {
      auto c = _bus.config();
      c.spi_host = SPI2_HOST;   // FSPI
      c.spi_mode = 0;
      c.freq_write = 40000000;  // 27MHz - an toàn cho dây jumper
      c.freq_read  = 16000000;
      c.pin_sclk   = TFT_SCK;
      c.pin_mosi   = TFT_MOSI;
      c.pin_miso   = TFT_MISO;
      c.pin_dc     = TFT_DC;
      _bus.config(c);
      _panel.setBus(&_bus);
    }
    {
      auto c = _panel.config();
      c.pin_cs        = TFT_CS;
      c.pin_rst       = -1;      // Nối với EN
      c.panel_width   = 240;
      c.panel_height  = 320;
      c.invert        = true;    // Bắt buộc cho màn IPS này
      c.rgb_order     = false;   // false = RGB, thử true nếu màu bị sai
      // Nếu hình bị lệch, bỏ comment 2 dòng dưới:
      // c.offset_x   = 0;
      // c.offset_y   = 0;
      _panel.config(c);
    }
    {
      auto c = _light.config();
      c.pin_bl       = TFT_BL;
      c.invert       = false;
      c.freq         = 44100;
      c.pwm_channel  = 7;
      _light.config(c);
      // KHONG gan den nen vao panel o day: lcd.init() se bat den nen ngay (do sang 127) trong luc man hinh con giu hinh cu
      // (hinh "ma" cua lan truoc luc danh thuc) -> chop. Den nen duoc bat sau, bang enableLight(), khi da xoa den.
    }
    setPanel(&_panel);
  }
  void enableLight(uint8_t brightness) {   // goi sau lcd.init() + fillScreen(den)
    _panel.setLight(&_light);
    _light.init(brightness);
  }
};

extern LGFX lcd;

void display_init();
// Huong man hinh theo lcd.setRotation: 1 ngang (mac dinh), 3 ngang lat 180 do, 0 / 2 doc (240x320).
// Chi cac app khai bao portrait_ok moi duoc dung huong doc (xem autorotate.cpp).
int  display_rotation();
void display_set_rotation(int r);     // doi huong LCD + do phan giai LVGL (qua lvgl_set_resolution)
int  screen_w();                      // chieu rong hien tai (320 ngang / 240 doc)
int  screen_h();
void lvgl_set_resolution(int w, int h);   // dinh nghia trong file .ino/main.cpp
void display_set_brightness(uint8_t percent);   // 0-100
uint8_t display_get_brightness();