#include "bsp/esp-bsp.h"
#include "esp_check.h"

static const char *TAG = "main";

extern "C" void janet_start(void);

extern "C" void app_main(void)
{
    // Starts SPI, ST7789, CST816 touch and the LVGL task; the UI itself is built by janet/main.janet
    if (bsp_display_start() == nullptr) {
        ESP_LOGE(TAG, "Start display failed");
        return;
    }
    ESP_ERROR_CHECK(bsp_display_backlight_on());
    janet_start();
}
