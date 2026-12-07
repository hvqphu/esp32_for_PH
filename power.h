#pragma once
#include <Arduino.h>

// Nguon cam bien (GPS + MPU) cap boi module buck-boost TPS63020, bat/tat bang chan EN (SENSOR_PWR_PIN).
void sensor_power(bool on);   // bat/tat (bat: doi ~250 ms cho cam bien khoi dong)
void power_shutdown();        // tat nguon thiet bi: loa, den nen, cam bien -> ngu sau (danh thuc bang nut BOOT). Khong tro ve.
