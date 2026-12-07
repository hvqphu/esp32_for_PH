#pragma once
// HTTPS (mbedTLS) mac dinh ngon ~35-40 KB RAM trong lien tuc. Goi ham nay truoc khi tao WiFiClientSecure de mbedTLS cap phat trong PSRAM.
#include <esp_heap_caps.h>
#include <mbedtls/platform.h>
static void* tlsps_calloc(size_t n, size_t s) {
    void* p = heap_caps_calloc(n, s, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : heap_caps_calloc(n, s, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}
static void tlsps_free(void* p) { heap_caps_free(p); }
inline void tls_psram_hook() { static bool on = false; if (!on) { on = true; mbedtls_platform_set_calloc_free(tlsps_calloc, tlsps_free); } }
