#include "lvgl.h"
#include "esp_brookesia.hpp"
#define ESP_UTILS_LOG_TAG "Hello"
#include "esp_lib_utils.h"
#include "hello_app.hpp"

using namespace esp_brookesia::systems;

bool HelloApp::run()
{
    // Objects created here are recorded and freed by Brookesia when the app closes
    lv_obj_t *label = lv_label_create(lv_screen_active());
    lv_label_set_text(label, "Hello from\nESP32-S3-Touch-LCD-1.69");
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(label);
    return true;
}

bool HelloApp::back()
{
    return notifyCoreClosed();
}

ESP_UTILS_REGISTER_PLUGIN_WITH_CONSTRUCTOR(base::App, HelloApp, "Hello", []() {
    return std::make_shared<HelloApp>();
})
