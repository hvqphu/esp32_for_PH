#pragma once
#include <Arduino.h>

struct MpuData {
    float accel_x, accel_y, accel_z;    // g
    float gyro_x, gyro_y, gyro_z;       // °/s
    float mag_x, mag_y, mag_z;          // µT
    float temperature;                  // °C
    float pitch, roll, yaw;             // độ
    bool valid;
};

class Mpu9250Driver {
public:
    bool begin();
    bool read(MpuData* out);
    void calibrateMag(); // chạy 1 lần, xoay board theo hình số 8
    bool hasMag() const { return has_mag_; }   // false neu la MPU6500/6050 (khong co AK8963)
    float getHeading();  // 0-360, dùng mag + accel
    float headingFrom(const MpuData& d);          // tinh huong tu mau da doc (khong doc I2C lai)
    void calStart();                              // bat dau hieu chuan (xoay hinh so 8)
    void calFeed(const MpuData& d);               // nap mau trong luc hieu chuan
    bool calFinish();                             // tinh bias/scale va luu NVS
    bool calLoad();                               // nap tu NVS

private:
    bool writeReg(uint8_t reg, uint8_t val);
    bool readRegs(uint8_t reg, uint8_t* buf, uint8_t len);
    void readMag(MpuData* out);

    float mag_bias_x_ = 0, mag_bias_y_ = 0, mag_bias_z_ = 0;
    float mag_scale_x_ = 1, mag_scale_y_ = 1, mag_scale_z_ = 1;
    float mag_x_ = 0, mag_y_ = 0, mag_z_ = 0;   // gia tri tu (uT) da hieu chuan, lan doc gan nhat
    bool initialized_ = false;
    bool has_mag_ = false;
};

extern Mpu9250Driver mpu;