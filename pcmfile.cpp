#include "pcmfile.h"
#include "audio_manager.h"
#include "sd_card.h"
#include <esp_heap_caps.h>

#define MINIMP3_ONLY_MP3
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

namespace PcmFile {

static File g_f;
static bool g_open = false, g_mp3 = false;
static volatile int32_t g_seek = -1;       // giay can tua, -1 = khong

// ---- WAV ----
static uint32_t w_start = 0, w_size = 0, w_pos = 0, w_sr = 44100;
static uint8_t  w_ch = 2;
static int16_t  w_buf[1024];

// ---- MP3 ----
#define IBUF_SIZE 16384
static mp3dec_t* dec  = nullptr;
static uint8_t*  ibuf = nullptr;
static int16_t*  pcm  = nullptr;           // MINIMP3_MAX_SAMPLES_PER_FRAME mau
static int16_t*  mono = nullptr;
static int       ilen = 0, ioff = 0;
static bool      ieof = false;
static uint32_t  m_start = 0, m_end = 0, m_sr = 44100, m_dur = 0;
static uint64_t  m_samples = 0;

bool supported(const char* name) {
    size_t n = strlen(name);
    if (n < 5) return false;
    const char* e = name + n - 4;
    return !strcasecmp(e, ".wav") || !strcasecmp(e, ".mp3");
}

static bool parse_wav(File& f) {
    uint8_t h[12];
    if (f.read(h, 12) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return false;
    bool have_fmt = false;
    uint16_t fmt = 0, ch = 0, bits = 0; uint32_t sr = 0;
    while (f.available()) {
        uint8_t ck[8];
        if (f.read(ck, 8) != 8) return false;
        uint32_t sz = ck[4] | (ck[5] << 8) | (ck[6] << 16) | ((uint32_t)ck[7] << 24);
        if (!memcmp(ck, "fmt ", 4)) {
            uint8_t b[16];
            if (sz < 16 || f.read(b, 16) != 16) return false;
            fmt = b[0] | (b[1] << 8); ch = b[2] | (b[3] << 8);
            sr = b[4] | (b[5] << 8) | (b[6] << 16) | ((uint32_t)b[7] << 24);
            bits = b[14] | (b[15] << 8);
            have_fmt = true;
            uint32_t rest = sz - 16 + (sz & 1);
            if (rest) f.seek(f.position() + rest);
        } else if (!memcmp(ck, "data", 4)) {
            if (!have_fmt) return false;
            if (!((fmt == 1 || fmt == 0xFFFE) && bits == 16 && (ch == 1 || ch == 2) && sr >= 8000 && sr <= 48000)) return false;
            w_start = f.position();
            uint32_t left = f.size() - w_start;
            w_size = (sz > left || sz == 0) ? left : sz;
            w_size -= w_size % (ch * 2);
            w_sr = sr; w_ch = (uint8_t)ch;
            return true;
        } else {
            f.seek(f.position() + sz + (sz & 1));
        }
    }
    return false;
}

static void mp3_free() {
    if (dec)  { free(dec);  dec = nullptr; }
    if (ibuf) { free(ibuf); ibuf = nullptr; }
    if (pcm)  { free(pcm);  pcm = nullptr; }
    if (mono) { free(mono); mono = nullptr; }
}

static void mp3_refill() {
    if (ieof || ilen - ioff >= 4096) return;
    int rem = ilen - ioff;
    if (rem > 0 && ioff > 0) memmove(ibuf, ibuf + ioff, rem);
    ilen = rem > 0 ? rem : 0; ioff = 0;
    uint32_t pos = g_f.position();
    uint32_t left = m_end > pos ? m_end - pos : 0;
    uint32_t want = IBUF_SIZE - ilen;
    if (want > left) want = left;
    if (want == 0) { ieof = true; return; }
    int n = g_f.read(ibuf + ilen, want);
    if (n <= 0) { ieof = true; return; }
    ilen += n;
}

static bool mp3_open() {
    uint8_t h[10];
    m_start = 0;
    if (g_f.read(h, 10) == 10 && !memcmp(h, "ID3", 3)) {
        uint32_t sz = ((h[6] & 0x7F) << 21) | ((h[7] & 0x7F) << 14) | ((h[8] & 0x7F) << 7) | (h[9] & 0x7F);
        m_start = 10 + sz + ((h[5] & 0x10) ? 10 : 0);
    }
    m_end = g_f.size();
    if (m_end > m_start + 128) {                       // ID3v1 o cuoi file
        uint8_t t[3];
        g_f.seek(m_end - 128);
        if (g_f.read(t, 3) == 3 && !memcmp(t, "TAG", 3)) m_end -= 128;
    }
    if (m_end <= m_start + 1024) return false;

    dec  = (mp3dec_t*)malloc(sizeof(mp3dec_t));
    ibuf = (uint8_t*)heap_caps_malloc(IBUF_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);          // bo dem lon: uu tien PSRAM de giu RAM trong
    if (!ibuf) ibuf = (uint8_t*)malloc(IBUF_SIZE);
    pcm  = (int16_t*)heap_caps_malloc(MINIMP3_MAX_SAMPLES_PER_FRAME * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pcm) pcm = (int16_t*)malloc(MINIMP3_MAX_SAMPLES_PER_FRAME * sizeof(int16_t));
    mono = (int16_t*)malloc(1152 * sizeof(int16_t));
    if (!dec || !ibuf || !pcm || !mono) { mp3_free(); return false; }

    mp3dec_init(dec);
    g_f.seek(m_start); ilen = ioff = 0; ieof = false;
    mp3_refill();

    // Do khung dau tien KHONG giai ma (giai ma can ~13 KB stack, luong chinh khong du): chi tim khung va doc tieu de
    uint32_t frames = 0; bool got = false;
    int hz = 0, kbps = 0;
    for (int tries = 0; tries < 64 && ilen - ioff > 4 && !got; tries++) {
        int ffb = 0, fb = 0;
        int off = mp3d_find_frame(ibuf + ioff, ilen - ioff, &ffb, &fb);
        if (fb == 0 || off + fb > ilen - ioff) {          // het du lieu hop le trong bo dem -> doc them
            ioff = ilen > 3 ? ilen - 3 : ilen; mp3_refill();
            continue;
        }
        const uint8_t* p = ibuf + ioff + off;
        hz = hdr_sample_rate_hz(p); kbps = hdr_bitrate_kbps(p);
        int n = fb < 64 ? fb : 64;
        for (int o = 4; o + 12 <= n; o++) {
            if (!memcmp(p + o, "Xing", 4) || !memcmp(p + o, "Info", 4)) {
                if (p[o + 7] & 1) frames = ((uint32_t)p[o + 8] << 24) | ((uint32_t)p[o + 9] << 16) | ((uint32_t)p[o + 10] << 8) | p[o + 11];
                break;
            }
        }
        got = true;
    }
    if (!got || hz < 8000 || hz > 48000) { mp3_free(); return false; }
    m_sr = hz;
    uint32_t spf = hz >= 32000 ? 1152 : 576;
    if (frames) m_dur = (uint32_t)(((uint64_t)frames * spf) / hz);
    else if (kbps > 0) m_dur = (uint32_t)(((uint64_t)(m_end - m_start) * 8) / ((uint64_t)kbps * 1000));
    else m_dur = (m_end - m_start) / 16000;

    mp3dec_init(dec);                                   // phat lai tu dau
    g_f.seek(m_start); ilen = ioff = 0; ieof = false; m_samples = 0;
    return true;
}

bool open(const char* path) {
    close();
    g_f = SD_MMC.open(path);
    if (!g_f) return false;
    String n = path; n.toLowerCase();
    g_mp3 = n.endsWith(".mp3");
    bool ok = g_mp3 ? mp3_open() : parse_wav(g_f);
    if (!ok) { g_f.close(); return false; }
    if (!g_mp3) { g_f.seek(w_start); w_pos = 0; }
    g_seek = -1; g_open = true;
    return true;
}

void close() {
    if (g_f) g_f.close();
    mp3_free();
    g_open = false;
}

bool isMp3() { return g_mp3; }
uint32_t sampleRate() { return g_mp3 ? m_sr : w_sr; }
uint32_t durationSec() {
    if (!g_open) return 0;
    return g_mp3 ? m_dur : w_size / (w_sr * w_ch * 2);
}
uint32_t positionSec() {
    if (!g_open) return 0;
    return g_mp3 ? (uint32_t)(m_samples / m_sr) : w_pos / (w_sr * w_ch * 2);
}
void requestSeek(uint32_t sec) { g_seek = (int32_t)sec; }
uint32_t taskStack() { return g_mp3 ? 24576 : 4096; }

static void do_seek() {
    uint32_t sec = (uint32_t)g_seek; g_seek = -1;
    uint32_t dur = durationSec();
    if (dur && sec > dur) sec = dur;
    if (!g_mp3) {
        uint32_t bps = w_sr * w_ch * 2;
        uint32_t p = sec * bps; p -= p % (w_ch * 2);
        if (p > w_size) p = w_size;
        w_pos = p; g_f.seek(w_start + p);
    } else {
        uint32_t span = m_end - m_start;
        uint32_t off = dur ? (uint32_t)(((uint64_t)sec * span) / dur) : 0;
        if (off >= span) off = span - 1;
        g_f.seek(m_start + off);
        mp3dec_init(dec);
        ilen = ioff = 0; ieof = false;
        m_samples = (uint64_t)sec * m_sr;
    }
}

bool pump() {
    if (!g_open) return false;
    if (g_seek >= 0) do_seek();

    if (!g_mp3) {
        uint32_t remain = w_size - w_pos;
        if (remain == 0) return false;
        uint32_t want = 512u * w_ch * 2;
        if (want > remain) want = remain;
        int n = g_f.read((uint8_t*)w_buf, want);
        if (n <= 0) return false;
        w_pos += n;
        if (w_ch == 1) AudioMgr::outWriteMono16(w_buf, n / 2);
        else           AudioMgr::outWriteStereo16(w_buf, n / 4);
        return true;
    }

    mp3_refill();
    if (ilen - ioff <= 0) return false;
    mp3dec_frame_info_t info;
    int s = mp3dec_decode_frame(dec, ibuf + ioff, ilen - ioff, pcm, &info);
    if (info.frame_bytes == 0) {                        // khong tim thay khung hop le
        if (ieof) return false;
        ioff = ilen;                                    // bo rac, doc tiep
        return true;
    }
    ioff += info.frame_bytes;
    if (s > 0) {
        if (info.channels == 2) {
            for (int i = 0; i < s; i++) mono[i] = (int16_t)(((int32_t)pcm[2 * i] + pcm[2 * i + 1]) >> 1);
            AudioMgr::outWriteMono16(mono, s);
        } else {
            AudioMgr::outWriteMono16(pcm, s);
        }
        m_samples += s;
    }
    return true;
}

} // namespace PcmFile
