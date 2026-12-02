#pragma once
#include "systems/phone/esp_brookesia_phone_app.hpp"

class HelloApp : public esp_brookesia::systems::phone::App {
public:
    // name, launcher icon (nullptr = default), default screen, status bar, navigation bar
    HelloApp() : App("Hello", nullptr, true, false, false) {}

protected:
    bool run() override;
    bool back() override;
};
