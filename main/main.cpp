#include "bsp/esp-bsp.h"
#include "esp_brookesia.hpp"
#define ESP_UTILS_LOG_TAG "Main"
#include "esp_lib_utils.h"

using namespace esp_brookesia;
using namespace esp_brookesia::gui;
using namespace esp_brookesia::systems::phone;

extern "C" void app_main(void)
{
    bsp_display_cfg_t cfg = {
        .lvgl_port_cfg = {
            .task_priority = 4,
            .task_stack = 10 * 1024, // Brookesia needs more than the 4 KiB default
            .task_affinity = -1,
            .task_max_sleep_ms = 500,
            .timer_period_ms = 5,
        },
        .buffer_size = BSP_LCD_H_RES * CONFIG_BSP_DISPLAY_LVGL_BUF_HEIGHT,
        .double_buffer = false,
        .flags = {.buff_dma = true, .buff_spiram = false},
    };
    ESP_UTILS_CHECK_NULL_EXIT(bsp_display_start_with_config(&cfg), "Start display failed");
    ESP_UTILS_CHECK_ERROR_EXIT(bsp_display_backlight_on(), "Backlight on failed");

    LvLock::registerCallbacks(
        [](int timeout_ms) { return bsp_display_lock(timeout_ms < 0 ? 0 : (timeout_ms == 0 ? 1 : timeout_ms)); },
        []() { bsp_display_unlock(); return true; });

    auto *phone = new Phone(); // lives forever; default dark stylesheet matches 240x280
    LvLockGuard gui_guard;
    ESP_UTILS_CHECK_FALSE_EXIT(phone->begin(), "Phone begin failed");

    std::vector<systems::base::Manager::RegistryAppInfo> apps;
    ESP_UTILS_CHECK_FALSE_EXIT(phone->initAppFromRegistry(apps), "Init apps failed");
    ESP_UTILS_CHECK_FALSE_EXIT(phone->installAppFromRegistry(apps), "Install apps failed");
}
