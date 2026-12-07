#pragma once
#include <Arduino.h>

// Nguon phat chung cho Nhac va Audio FX: doc WAV (PCM 16 bit) hoac MP3 tu the nho.
// MP3 luon duoc tron ve MONO (L+R)/2 roi ghi qua AudioMgr (di qua chuoi Audio FX neu dang bat).
// Cach dung: open() -> AudioMgr::outOpen(sampleRate()) -> tao task (stack = taskStack()) goi pump() lap lai.
// open/close goi tu luong chinh khi task da dung; requestSeek() goi tu luong nao cung duoc.
namespace PcmFile {
    bool     supported(const char* name);   // duoi .wav hoac .mp3
    bool     open(const char* path);        // false neu file loi / khong ho tro
    void     close();
    bool     isMp3();
    uint32_t sampleRate();
    uint32_t durationSec();                 // 0 neu khong biet
    uint32_t positionSec();
    void     requestSeek(uint32_t sec);
    bool     pump();                        // giai ma + phat 1 khoi; false = het bai hoac loi
    uint32_t taskStack();                   // dung luong stack can cho task phat
}
