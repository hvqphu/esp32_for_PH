#include "power.h"
#include "pins.h"
#include "display.h"
#include "audio_manager.h"
#include <Wire.h>
#include <driver/gpio.h>
#include <esp_sleep.h>

void sensor_power(bool on) {
    gpio_hold_dis((gpio_num_t)SENSOR_PWR_PIN);        // sau ngu sau chan dang bi giu -> mo khoa
    pinMode(SENSOR_PWR_PIN, OUTPUT);
    digitalWrite(SENSOR_PWR_PIN, on ? SENSOR_PWR_ON : !SENSOR_PWR_ON);
    if (on) delay(250);                                // GPS / MPU can chut thoi gian khoi dong
}

void power_shutdown() {
    AudioMgr::ampOff();
    lcd.setBrightness(0);
    Serial2.end();                                     // tha chan UART/I2C de khong "cấp điện ngầm" nguoc vao cam bien dang tat
    pinMode(GPS_TX_PIN, INPUT);
    pinMode(GPS_RX_PIN, INPUT);
    Wire.end();
    sensor_power(false);
    gpio_hold_en((gpio_num_t)SENSOR_PWR_PIN);          // giu EN = tat trong luc ngu sau
    gpio_deep_sleep_hold_en();
    delay(100);
    esp_sleep_enable_ext0_wakeup(GPIO_NUM_0, 0);       // nut BOOT keo xuong 0
    esp_deep_sleep_start();
}
