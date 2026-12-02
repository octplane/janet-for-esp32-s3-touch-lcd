#include "bsp/esp-bsp.h"
#include "esp_check.h"
#include "lvgl.h"

static const char *TAG = "main";

static void ui_create(lv_obj_t *screen)
{
    lv_obj_t *label = lv_label_create(screen);
    lv_label_set_text(label, "Hello from\nESP32-S3-Touch-LCD-1.69");
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(label);
}

extern "C" void app_main(void)
{
    // Starts SPI, ST7789, CST816 touch and the LVGL task
    if (bsp_display_start() == nullptr) {
        ESP_LOGE(TAG, "Start display failed");
        return;
    }
    ESP_ERROR_CHECK(bsp_display_backlight_on());

    bsp_display_lock(0); // LVGL is not thread-safe: hold its lock outside the LVGL task
    ui_create(lv_screen_active());
    bsp_display_unlock();
}
