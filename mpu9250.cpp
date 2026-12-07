#include "mpu9250.h"
#include "pins.h"
#include <Wire.h>
#include <math.h>
#include <Preferences.h>

static uint8_t MPU_ADDR = 0x68;      // 0x68 (AD0 thap) hoac 0x69 (AD0 cao) - tu do tim
#define AK8963_ADDR    0x0C

// MPU9250 registers
#define PWR_MGMT_1     0x6B
#define ACCEL_XOUT_H   0x3B
#define GYRO_XOUT_H    0x43
#define WHO_AM_I       0x75
#define INT_PIN_CFG    0x37
#define USER_CTRL      0x6A

// AK8963 registers
#define AK8963_ST1     0x02
#define AK8963_XOUT_L  0x03
#define AK8963_CNTL1   0x0A
#define AK8963_ASAX    0x10

Mpu9250Driver mpu;

// Giai phong bus I2C neu 1 thiet bi giu SDA (xung SCL 9 lan) roi khoi dong lai Wire o 100 kHz (day dai an toan hon 400 kHz)
static void i2c_recover() {
    Wire.end();
    pinMode(TOUCH_SDA, INPUT_PULLUP);
    pinMode(TOUCH_SCL, OUTPUT_OPEN_DRAIN);
    for (int i = 0; i < 9; i++) { digitalWrite(TOUCH_SCL, LOW); delayMicroseconds(6); digitalWrite(TOUCH_SCL, HIGH); delayMicroseconds(6); }
    Wire.begin(TOUCH_SDA, TOUCH_SCL);
    Wire.setClock(100000);
}

bool Mpu9250Driver::writeReg(uint8_t reg, uint8_t val) {
    Wire.beginTransmission(MPU_ADDR);
    Wire.write(reg);
    Wire.write(val);
    return Wire.endTransmission() == 0;
}

bool Mpu9250Driver::readRegs(uint8_t reg, uint8_t* buf, uint8_t len) {
    Wire.beginTransmission(MPU_ADDR);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    Wire.requestFrom((int)MPU_ADDR, (int)len);
    if (Wire.available() < len) return false;
    for (uint8_t i = 0; i < len; i++) buf[i] = Wire.read();
    return true;
}

bool Mpu9250Driver::begin() {
    // MPU9250 dung chung bus I2C (IO16 SDA / IO15 SCL) voi cam ung FT6336 (0x38) va ES8311 (0x18).
    // Wire da duoc khoi tao boi touch; MPU 0x68 / AK8963 0x0C khong trung dia chi.

    // Thu toi 6 lan (kem khoi phuc bus I2C) va ca 2 dia chi 0x68 / 0x69: day noi dai / tiep xuc long hay lam lan doc dau hong
    uint8_t who = 0;
    bool ok = false;
    for (int attempt = 0; attempt < 6 && !ok; attempt++) {
        if (attempt) { i2c_recover(); delay(40); }
        for (int a = 0; a < 2 && !ok; a++) {
            MPU_ADDR = a ? 0x69 : 0x68;
            writeReg(PWR_MGMT_1, 0x00);               // danh thuc
            delay(attempt ? 60 : 100);
            who = 0;
            readRegs(WHO_AM_I, &who, 1);
            // 0x68 MPU6050, 0x70 MPU6500, 0x71 MPU9250, 0x73 MPU9255 (deu co accel + gyro)
            if (who == 0x68 || who == 0x70 || who == 0x71 || who == 0x73) ok = true;
        }
    }
    if (!ok) {
        MPU_ADDR = 0x68;
        Serial.printf("MPU: khong tim thay (WHO_AM_I=0x%02X sau 6 lan thu)\n", who);
        return false;
    }

    // Enable I2C bypass de truy cap AK8963 (neu co)
    writeReg(INT_PIN_CFG, 0x02);
    writeReg(USER_CTRL, 0x00);
    delay(10);

    // Tu truong AK8963 (dia chi 0x0C, WIA = 0x48). MPU6500/6050 khong co.
    has_mag_ = false;
    Wire.beginTransmission(AK8963_ADDR);
    Wire.write(0x00);
    if (Wire.endTransmission(false) == 0) {
        Wire.requestFrom((int)AK8963_ADDR, 1);
        if (Wire.available() && Wire.read() == 0x48) has_mag_ = true;
    }
    if (has_mag_) {
        Wire.beginTransmission(AK8963_ADDR);
        Wire.write(AK8963_CNTL1);
        Wire.write(0x16);  // 16-bit output, continuous measurement 2
        Wire.endTransmission();
        delay(10);
    }
    Serial.printf("MPU: WHO_AM_I=0x%02X %s\n", who, has_mag_ ? "(co tu truong AK8963)" : "(KHONG co tu truong: la ban nghieng/khong la ban)");

    initialized_ = true;
    if (has_mag_ && calLoad()) Serial.println("MPU: da nap hieu chuan la ban tu NVS");
    return true;
}

void Mpu9250Driver::readMag(MpuData* out) {
    // Check data ready
    // Luon tra ve gia tri gan nhat, ke ca khi chua co mau moi
    out->mag_x = mag_x_; out->mag_y = mag_y_; out->mag_z = mag_z_;
    if (!has_mag_) return;

    Wire.beginTransmission(AK8963_ADDR);
    Wire.write(AK8963_ST1);
    Wire.endTransmission(false);
    Wire.requestFrom((int)AK8963_ADDR, 1);
    if (!Wire.available()) return;
    uint8_t st1 = Wire.read();
    if (!(st1 & 0x01)) return;

    // Read 7 bytes: X L/H, Y L/H, Z L/H, ST2
    Wire.beginTransmission(AK8963_ADDR);
    Wire.write(AK8963_XOUT_L);
    Wire.endTransmission(false);
    Wire.requestFrom((int)AK8963_ADDR, 7);
    if (Wire.available() < 7) return;

    uint8_t buf[7];
    for (int i = 0; i < 7; i++) buf[i] = Wire.read();

    int16_t mx = (int16_t)((buf[1] << 8) | buf[0]);
    int16_t my = (int16_t)((buf[3] << 8) | buf[2]);
    int16_t mz = (int16_t)((buf[5] << 8) | buf[4]);

    // 16-bit mode: 0.15 µT/LSB (AK8963 datasheet)
    const float scale = 0.15f;
    // AK8963 lech truc so voi accel/gyro cua MPU9250: X<->Y, Z dao dau
    float ax_ = (float)my * scale;
    float ay_ = (float)mx * scale;
    float az_ = -(float)mz * scale;
    mag_x_ = (ax_ - mag_bias_x_) * mag_scale_x_;
    mag_y_ = (ay_ - mag_bias_y_) * mag_scale_y_;
    mag_z_ = (az_ - mag_bias_z_) * mag_scale_z_;
    out->mag_x = mag_x_; out->mag_y = mag_y_; out->mag_z = mag_z_;
}

bool Mpu9250Driver::read(MpuData* out) {
    if (!initialized_) {
        out->valid = false;
        return false;
    }

    uint8_t buf[14];
    if (!readRegs(ACCEL_XOUT_H, buf, 14)) {
        out->valid = false;
        return false;
    }

    int16_t ax = (int16_t)((buf[0] << 8) | buf[1]);
    int16_t ay = (int16_t)((buf[2] << 8) | buf[3]);
    int16_t az = (int16_t)((buf[4] << 8) | buf[5]);
    int16_t temp_raw = (int16_t)((buf[6] << 8) | buf[7]);
    int16_t gx = (int16_t)((buf[8] << 8) | buf[9]);
    int16_t gy = (int16_t)((buf[10] << 8) | buf[11]);
    int16_t gz = (int16_t)((buf[12] << 8) | buf[13]);

    // ±2g → 16384 LSB/g
    out->accel_x = ax / 16384.0f;
    out->accel_y = ay / 16384.0f;
    out->accel_z = az / 16384.0f;

    // ±250°/s → 131 LSB/(°/s)
    out->gyro_x = gx / 131.0f;
    out->gyro_y = gy / 131.0f;
    out->gyro_z = gz / 131.0f;

    out->temperature = (temp_raw / 333.87f) + 21.0f;

    readMag(out);

    // Pitch/Roll từ accel
    out->pitch = atan2f(-out->accel_x, sqrtf(out->accel_y * out->accel_y + out->accel_z * out->accel_z)) * 180.0f / M_PI;
    out->roll  = atan2f(out->accel_y, out->accel_z) * 180.0f / M_PI;

    out->yaw = 0;
    out->valid = true;
    return true;
}

void Mpu9250Driver::calibrateMag() {
    // Đơn giản: đọc min/max trong 5 giây, tính bias
    mag_bias_x_ = mag_bias_y_ = mag_bias_z_ = 0;
    mag_scale_x_ = mag_scale_y_ = mag_scale_z_ = 1;
    float min_x = 9999, max_x = -9999;
    float min_y = 9999, max_y = -9999;
    float min_z = 9999, max_z = -9999;

    uint32_t start = millis();
    while (millis() - start < 5000) {
        MpuData d;
        if (read(&d) && (d.mag_x != 0 || d.mag_y != 0 || d.mag_z != 0)) {
            if (d.mag_x < min_x) min_x = d.mag_x;
            if (d.mag_x > max_x) max_x = d.mag_x;
            if (d.mag_y < min_y) min_y = d.mag_y;
            if (d.mag_y > max_y) max_y = d.mag_y;
            if (d.mag_z < min_z) min_z = d.mag_z;
            if (d.mag_z > max_z) max_z = d.mag_z;
        }
        delay(50);
    }

    mag_bias_x_ = (max_x + min_x) / 2.0f;
    mag_bias_y_ = (max_y + min_y) / 2.0f;
    mag_bias_z_ = (max_z + min_z) / 2.0f;

    float range_x = (max_x - min_x) / 2.0f;
    float range_y = (max_y - min_y) / 2.0f;
    float range_z = (max_z - min_z) / 2.0f;
    float avg_range = (range_x + range_y + range_z) / 3.0f;

    if (range_x > 0) mag_scale_x_ = avg_range / range_x;
    if (range_y > 0) mag_scale_y_ = avg_range / range_y;
    if (range_z > 0) mag_scale_z_ = avg_range / range_z;

    Serial.printf("Mag calibrated: bias(%.2f, %.2f, %.2f)\n", mag_bias_x_, mag_bias_y_, mag_bias_z_);
}

static float cal_min_[3], cal_max_[3];
void Mpu9250Driver::calStart() {
    for (int i = 0; i < 3; i++) { cal_min_[i] = 9999; cal_max_[i] = -9999; }
    mag_bias_x_ = mag_bias_y_ = mag_bias_z_ = 0;
    mag_scale_x_ = mag_scale_y_ = mag_scale_z_ = 1;
}
void Mpu9250Driver::calFeed(const MpuData& d) {
    // nap mau tho (tru bias hien tai = 0 trong luc hieu chuan)
    float v[3] = {d.mag_x, d.mag_y, d.mag_z};
    if (v[0] == 0 && v[1] == 0 && v[2] == 0) return;
    for (int i = 0; i < 3; i++) { if (v[i] < cal_min_[i]) cal_min_[i] = v[i]; if (v[i] > cal_max_[i]) cal_max_[i] = v[i]; }
}
bool Mpu9250Driver::calFinish() {
    float r[3];
    for (int i = 0; i < 3; i++) r[i] = (cal_max_[i] - cal_min_[i]) / 2.0f;
    if (r[0] < 5 || r[1] < 5 || r[2] < 2) return false;      // chua xoay du -> bo qua
    mag_bias_x_ = (cal_max_[0] + cal_min_[0]) / 2.0f;
    mag_bias_y_ = (cal_max_[1] + cal_min_[1]) / 2.0f;
    mag_bias_z_ = (cal_max_[2] + cal_min_[2]) / 2.0f;
    float avg = (r[0] + r[1] + r[2]) / 3.0f;
    mag_scale_x_ = avg / r[0]; mag_scale_y_ = avg / r[1]; mag_scale_z_ = avg / r[2];
    Preferences p; p.begin("magcal", false);
    float v[6] = {mag_bias_x_, mag_bias_y_, mag_bias_z_, mag_scale_x_, mag_scale_y_, mag_scale_z_};
    p.putBytes("c", v, sizeof(v)); p.end();
    return true;
}
bool Mpu9250Driver::calLoad() {
    Preferences p; p.begin("magcal", true);
    float v[6];
    bool ok = p.getBytesLength("c") == sizeof(v) && p.getBytes("c", v, sizeof(v)) == sizeof(v);
    p.end();
    if (!ok) return false;
    mag_bias_x_ = v[0]; mag_bias_y_ = v[1]; mag_bias_z_ = v[2];
    mag_scale_x_ = v[3]; mag_scale_y_ = v[4]; mag_scale_z_ = v[5];
    return true;
}

float Mpu9250Driver::getHeading() {
    MpuData d;
    if (!read(&d)) return 0;
    return headingFrom(d);
}

float Mpu9250Driver::headingFrom(const MpuData& d) {

    // Tilt-compensated heading
    float pitch = d.pitch * M_PI / 180.0f;
    float roll  = d.roll * M_PI / 180.0f;

    float Xh = d.mag_x * cosf(pitch) + d.mag_z * sinf(pitch);
    float Yh = d.mag_x * sinf(roll) * sinf(pitch) + d.mag_y * cosf(roll) - d.mag_z * sinf(roll) * cosf(pitch);

    float heading = atan2f(-Yh, Xh) * 180.0f / M_PI;
    if (heading < 0) heading += 360.0f;
    return heading;
}