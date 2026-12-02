idf_component_register(
    SRCS "main.cpp" "janet_task.c" "lv_janet.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES janet esp_driver_usb_serial_jtag esp_timer)
