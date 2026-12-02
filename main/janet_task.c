#include <stdio.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "janet.h"

static const char *TAG = "janet";

static void log_mem(const char *when)
{
    ESP_LOGI(TAG, "%s: PSRAM free %u KB, internal free %u KB", when,
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
}

static void eval(JanetTable *env, const char *src)
{
    Janet out;
    int64_t t0 = esp_timer_get_time();
    int status = janet_dostring(env, src, "smoke", &out);
    int64_t dt = esp_timer_get_time() - t0;
    ESP_LOGI(TAG, "%s => %s (status %d, %lld us)", src, (const char *)janet_to_string(out), status, dt);
}

static void janet_task(void *arg)
{
    log_mem("before init");
    int64_t t0 = esp_timer_get_time();
    janet_init();
    JanetTable *env = janet_core_env(NULL); // unmarshals the boot image: the expensive part
    ESP_LOGI(TAG, "startup %lld ms", (esp_timer_get_time() - t0) / 1000);
    log_mem("after core env");

    eval(env, "(+ 1 2)");
    eval(env, "(string/format \"%q\" {:a 1 :b [1 2 3]})");
    eval(env, "(do (defn fib [n] (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2))))) (fib 20))");
    eval(env, "(peg/match ~(* \"lv\" (capture :d+)) \"lv92\")");
    eval(env, "(do (def f (fiber/new (fn [] (yield 1) (yield 2) 3))) [(resume f) (resume f) (resume f)])");
    eval(env, "(error \"expected failure\")");
    janet_collect();
    log_mem("after gc");
    ESP_LOGI(TAG, "C stack high-water mark: %u bytes free", (unsigned)uxTaskGetStackHighWaterMark(NULL));
    vTaskDelete(NULL);
}

void janet_start(void)
{
    // shortcut: 32 KB C stack is a first guess; check the high-water mark log and adjust
    xTaskCreatePinnedToCore(janet_task, "janet", 32 * 1024, NULL, 3, NULL, 1);
}
