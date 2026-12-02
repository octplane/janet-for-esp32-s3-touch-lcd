#include <stdio.h>
#include "bsp/esp-bsp.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "janet.h"
#include "lvgl.h"

void lv_janet_register(JanetTable *env);
void imu_janet_register(JanetTable *env);
void buzzer_janet_register(JanetTable *env);
void wifi_janet_register(JanetTable *env);
void http_janet_register(JanetTable *env);

static const char *TAG = "janet";
#define STARTUP_FILE BSP_SPIFFS_MOUNT_POINT "/main.janet"

/* Janet's own repl, reading lines from USB serial instead of stdin */
static const char *REPL_SRC =
    "(repl (fn [buf p] (esp/readline (string \"repl:\" ((:where p) 0) \":\" (:state p :delimiters) \"> \") buf))"
    " nil (curenv))";

static void show_error(const char *msg)
{
    bsp_display_lock(0);
    lv_obj_t *label = lv_label_create(lv_screen_active());
    lv_label_set_text_fmt(label, "main.janet failed:\n%s", msg);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(label, lv_pct(90));
    lv_obj_set_style_text_color(label, lv_color_hex(0xff4040), 0);
    lv_obj_center(label);
    bsp_display_unlock();
}

/* Failsafe: a failing startup script is reported, and the REPL starts anyway */
static void run_startup_file(JanetTable *env)
{
    FILE *f = fopen(STARTUP_FILE, "rb");
    if (!f) {
        ESP_LOGW(TAG, "%s not found, starting the REPL only", STARTUP_FILE);
        return;
    }
    JanetBuffer *src = janet_buffer(4096);
    janet_gcroot(janet_wrap_buffer(src));
    uint8_t chunk[512];
    size_t n;
    while ((n = fread(chunk, 1, sizeof chunk, f)) > 0) {
        janet_buffer_push_bytes(src, chunk, (int32_t)n);
    }
    fclose(f);

    Janet out;
    int64_t t0 = esp_timer_get_time();
    int status = janet_dobytes(env, src->data, src->count, "main.janet", &out); /* prints errors itself */
    janet_gcunroot(janet_wrap_buffer(src));
    if (status) {
        show_error((const char *)janet_to_string(out));
    } else {
        ESP_LOGI(TAG, "main.janet ran in %lld ms", (esp_timer_get_time() - t0) / 1000);
    }
}

static void janet_task(void *arg)
{
    janet_init();
    JanetTable *env = janet_core_env(NULL);
    lv_janet_register(env);
    imu_janet_register(env);
    buzzer_janet_register(env);
    wifi_janet_register(env);
    http_janet_register(env);

    if (bsp_spiffs_mount() == ESP_OK) {
        run_startup_file(env);
    } else {
        ESP_LOGE(TAG, "SPIFFS mount failed, starting the REPL only");
    }

    for (;;) {
        if (janet_dostring(env, REPL_SRC, "repl", NULL)) {
            vTaskDelay(pdMS_TO_TICKS(1000)); // the REPL itself failed: do not flood the log
        }
    }
}

void janet_start(void)
{
    // Blocking reads with a timeout, so the REPL can run UI events while it waits
    usb_serial_jtag_driver_config_t cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    cfg.rx_buffer_size = 4096; // room for a pasted or sent file
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&cfg));
    usb_serial_jtag_vfs_use_driver();

    // shortcut: 32 KB C stack, measured ~6 KB for small code; raise it for deep recursion
    xTaskCreatePinnedToCore(janet_task, "janet", 32 * 1024, NULL, 3, NULL, 1);
}
