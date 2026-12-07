#include "codec.h"
#include "pins.h"
#include <Wire.h>
#include <driver/i2s_std.h>
#include <cstring>

namespace Codec {

static uint8_t s_addr  = 0;
static bool    s_ready = false;
static uint8_t s_vol   = 70;
static uint8_t s_gain  = 50;

static bool wr(uint8_t reg, uint8_t val) {
    Wire.beginTransmission(s_addr);
    Wire.write(reg);
    Wire.write(val);
    return Wire.endTransmission() == 0;
}

static bool probe(uint8_t a) {
    Wire.beginTransmission(a);
    return Wire.endTransmission() == 0;
}


// ES8311 can MCLK (+BCLK/LRCK) dang chay khi ghi thanh ghi. Tam thoi bat I2S de cap clock.
static i2s_chan_handle_t s_clk = nullptr;
static void clock_start() {
    s_clk = nullptr;

    size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    if (largest < 10000) {
        Serial.printf("[CODEC] clock_start bo qua, RAM thap: %u B\n", (unsigned)largest);
        return;
    }

    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.dma_desc_num = 3;
    cc.dma_frame_num = 96;
    cc.auto_clear = true;

    if (i2s_new_channel(&cc, &s_clk, NULL) != ESP_OK) {
        s_clk = nullptr;
        return;
    }

    i2s_std_config_t sc = {};
    sc.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(16000);
    sc.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    sc.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;
    sc.gpio_cfg.mclk = (gpio_num_t)I2S_MCLK;
    sc.gpio_cfg.bclk = (gpio_num_t)I2S_BCLK;
    sc.gpio_cfg.ws   = (gpio_num_t)I2S_LRCK;
    sc.gpio_cfg.dout = I2S_GPIO_UNUSED;
    sc.gpio_cfg.din  = I2S_GPIO_UNUSED;

    if (i2s_channel_init_std_mode(s_clk, &sc) != ESP_OK || i2s_channel_enable(s_clk) != ESP_OK) {
        i2s_del_channel(s_clk);
        s_clk = nullptr;
        return;
    }
    delay(20);
}
static void clock_stop() {
    if (!s_clk) return;
    i2s_channel_disable(s_clk);
    i2s_del_channel(s_clk);
    s_clk = nullptr;
}

static void apply_volume() {
    if (!s_ready) return;
    // REG32: 0x00 = mute, 0xBF = 0 dB, moi buoc 0.5 dB. Toi da 0 dB (tren 0 dB se meo/vo tieng).
    // 100% = 0 dB, 0% = mute, dai chinh 40 dB.
    // 100% = 0xBF = 0 dB (khong vuot 0 dB vi se meo), 1% ~ -24 dB
    uint8_t v = (s_vol == 0) ? 0x00 : (uint8_t)(0x90 + ((int)s_vol * 51) / 100);
    wr(0x32, v);
}

static void apply_gain() {
    if (!s_ready) return;
    // PGA analog 0..10 (0..30 dB, 3 dB/buoc). Truoc day co dinh 30 dB -> mic bi bao hoa, nhieu.
    uint8_t pga = (uint8_t)((s_gain * 10) / 100);
    wr(0x14, 0x10 | pga);   // bit4 = chon MIC1P/1N
}

void mute(bool m) {
    if (!s_ready) return;
    wr(0x31, m ? 0x60 : 0x00);   // bit6/5 = DAC mute
}

bool begin(int bits, bool clk_running) {
    // Wire da duoc touch.begin() khoi tao; goi lai de chac chan
    Wire.begin(TOUCH_SDA, TOUCH_SCL);
    Wire.setClock(400000);
    if (!clk_running) clock_start();

    if (probe(0x18))      s_addr = 0x18;
    else if (probe(0x19)) s_addr = 0x19;
    else {
        s_ready = false;
        if (!clk_running) clock_stop();
        Serial.println("ES8311: khong tim thay (0x18/0x19)");
        return false;
    }

    // Trinh tu giong HET sketch test da nghe sach (cau hinh 4): slave, MCLK = 256*fs, I2S.
    uint8_t sdp = (bits == 32) ? 0x10 : 0x0C;   // bit4:2 = do dai tu
    bool ok = true;
    ok &= wr(0x00, 0x1F); delay(20);
    ok &= wr(0x00, 0x00);
    ok &= wr(0x00, 0x00);
    ok &= wr(0x45, 0x00);
    ok &= wr(0x01, 0x30);
    ok &= wr(0x02, 0x00);
    ok &= wr(0x03, 0x10);
    ok &= wr(0x16, 0x24);
    ok &= wr(0x04, 0x10);
    ok &= wr(0x05, 0x00);
    ok &= wr(0x0B, 0x00);
    ok &= wr(0x0C, 0x00);
    ok &= wr(0x10, 0x1F);
    ok &= wr(0x11, 0x7F);
    ok &= wr(0x00, 0x80);            // power on, SLAVE
    delay(50);
    ok &= wr(0x01, 0x3F);            // bat clock, MCLK tu chan MCLK
    ok &= wr(0x06, 0x03);
    ok &= wr(0x07, 0x00);
    ok &= wr(0x08, 0xFF);
    ok &= wr(0x09, sdp);
    ok &= wr(0x0A, sdp);
    ok &= wr(0x17, 0xC7);
    ok &= wr(0x0E, 0x02);
    ok &= wr(0x12, 0x00);
    ok &= wr(0x14, 0x1A);
    ok &= wr(0x0D, 0x01);
    ok &= wr(0x15, 0x40);
    ok &= wr(0x37, 0x08);
    ok &= wr(0x44, 0x08);

    s_ready = ok;
    mute(true);                      // luon bat dau o trang thai mute; AudioMgr::ampOn() se bo mute
    apply_volume();
    apply_gain();
    if (!clk_running) clock_stop();
    Serial.printf("ES8311: addr 0x%02X %s\n", s_addr, ok ? "OK" : "loi ghi thanh ghi");
    return ok;
}

bool ready() { return s_ready; }
uint8_t addr() { return s_addr; }
int readReg(uint8_t reg) {
    if (!s_addr) return -1;
    Wire.beginTransmission(s_addr); Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return -1;
    Wire.requestFrom((int)s_addr, 1);
    return Wire.available() ? Wire.read() : -1;
}
// Quet bus I2C, tra ve chuoi cac dia chi tim thay
void scan(char* out, size_t n) {
    out[0] = 0;
    for (uint8_t a = 1; a < 127; a++) {
        if (probe(a)) { size_t l = strlen(out); snprintf(out + l, n - l, "%02X ", a); }
    }
    if (!out[0]) snprintf(out, n, "(không có)");
}

void setVolume(uint8_t p)  { s_vol  = p > 100 ? 100 : p; apply_volume(); }
void setMicGain(uint8_t p) { s_gain = p > 100 ? 100 : p; apply_gain(); }

}
