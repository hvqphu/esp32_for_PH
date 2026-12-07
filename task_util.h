#pragma once
// Tao task: uu tien stack trong RAM trong; neu het RAM trong (khoi lien tuc lon nhat qua nho) thi
// dung stack dat trong PSRAM (chi dung cho task KHONG ghi flash/NVS/LittleFS - chi doc SD, I2S, mang).
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
struct PsTask { StackType_t* stk = nullptr; StaticTask_t* tcb = nullptr; uint32_t sz = 0; };
inline bool task_create_any(PsTask& pt, TaskFunction_t fn, const char* name, uint32_t stack, void* arg, UBaseType_t prio, BaseType_t core) {
    if (xTaskCreatePinnedToCore(fn, name, stack, arg, prio, NULL, core) == pdPASS) return true;
    if (!pt.stk || pt.sz < stack) {                     // task cu (neu co) da ket thuc: giai phong roi cap lai dung co
        if (pt.stk) { free(pt.stk); pt.stk = nullptr; }
        pt.stk = (StackType_t*)heap_caps_malloc((size_t)stack * sizeof(StackType_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        pt.sz = pt.stk ? stack : 0;
    }
    if (!pt.tcb) pt.tcb = (StaticTask_t*)heap_caps_malloc(sizeof(StaticTask_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!pt.stk || !pt.tcb) return false;
    delay(40);                                          // doi task truoc (neu co) thoat han khoi TCB/stack nay
    Serial.printf("[TASK] %s: het RAM trong -> stack %u B dat trong PSRAM\n", name, (unsigned)stack);
    return xTaskCreateStaticPinnedToCore(fn, name, stack, arg, prio, pt.stk, pt.tcb, core) != NULL;
}
