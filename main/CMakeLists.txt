idf_component_register(
    SRCS "main.cpp" "janet_task.c" "lv_janet.c" "imu_janet.c" "buzzer_janet.c" "wifi_janet.c" "http_janet.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES janet esp_driver_usb_serial_jtag esp_timer esp_driver_ledc esp_wifi esp_netif esp_event nvs_flash esp_http_client esp-tls mbedtls)

# Keep the editor stubs and the API reference in step with the C binding tables
idf_build_get_property(python PYTHON)
set(binding_srcs
    "${CMAKE_CURRENT_SOURCE_DIR}/lv_janet.c" "${CMAKE_CURRENT_SOURCE_DIR}/imu_janet.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/buzzer_janet.c" "${CMAKE_CURRENT_SOURCE_DIR}/wifi_janet.c" "${CMAKE_CURRENT_SOURCE_DIR}/http_janet.c")
set(api_outputs "${CMAKE_SOURCE_DIR}/.janet-lsp/startup.janet" "${CMAKE_SOURCE_DIR}/docs/api.md")
add_custom_command(
    OUTPUT ${api_outputs}
    COMMAND ${python} "${CMAKE_SOURCE_DIR}/tools/gen-api.py" ${binding_srcs} ${api_outputs}
    DEPENDS ${binding_srcs} "${CMAKE_SOURCE_DIR}/tools/gen-api.py"
    VERBATIM)
add_custom_target(janet_api_docs ALL DEPENDS ${api_outputs})
