/* Janet configuration for ESP32-S3 (ESP-IDF).
 * Used twice: on the host by tools/gen-janet.sh to build the boot image into janet.c, and on the
 * target. Feature flags must match in both, so only the allocator part is target-specific. */
#ifndef JANETCONF_H
#define JANETCONF_H

#define JANET_VERSION_MAJOR 1
#define JANET_VERSION_MINOR 43
#define JANET_VERSION_PATCH 1
#define JANET_VERSION_EXTRA ""
#define JANET_VERSION "1.43.1"

#define JANET_SINGLE_THREADED
#define JANET_NO_DYNAMIC_MODULES
#define JANET_NO_EV /* needs OS polling (epoll/kqueue); events are driven from C instead */
#define JANET_NO_NET
#define JANET_NO_THREADS
#define JANET_NO_PROCESSES
#define JANET_NO_FFI
#define JANET_NO_FFI_JIT
#define JANET_NO_FILEWATCH
#define JANET_REDUCED_OS
#define JANET_NO_REALPATH
#define JANET_NO_SYMLINKS
#define JANET_NO_UMASK

#ifdef ESP_PLATFORM
#include <stdlib.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
/* Janet makes many small allocations: keep them out of the ~300 KB of internal RAM.
 * ESP-IDF returns NULL for 0-byte requests and Janet reads NULL as out of memory (it asks for
 * empty arrays while unmarshalling the boot image), so always request at least 1 byte. */
#define JANET_ESP_SIZE(x) ((x) ? (x) : 1)
#define janet_malloc(x) heap_caps_malloc(JANET_ESP_SIZE(x), MALLOC_CAP_SPIRAM)
#define janet_realloc(p, x) heap_caps_realloc((p), JANET_ESP_SIZE(x), MALLOC_CAP_SPIRAM)
#define janet_calloc(n, x) heap_caps_calloc(JANET_ESP_SIZE(n), JANET_ESP_SIZE(x), MALLOC_CAP_SPIRAM)
#define janet_free(p) heap_caps_free(p)
#define JANET_OUT_OF_MEMORY do { ESP_LOGE("janet", "out of memory"); abort(); } while (0)
#endif

#endif /* JANETCONF_H */
