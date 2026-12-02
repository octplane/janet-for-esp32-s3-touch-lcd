idf_component_register(
    SRCS "main.cpp" "janet_task.c" "lv_janet.c" "imu_janet.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES janet esp_driver_usb_serial_jtag esp_timer)

# Keep the editor's view of the bindings (janet-lsp stubs) in step with the C binding tables
idf_build_get_property(python PYTHON)
set(lsp_stubs "${CMAKE_SOURCE_DIR}/.janet-lsp/startup.janet")
set(binding_srcs "${CMAKE_CURRENT_SOURCE_DIR}/lv_janet.c" "${CMAKE_CURRENT_SOURCE_DIR}/imu_janet.c")
add_custom_command(
    OUTPUT "${lsp_stubs}"
    COMMAND ${python} "${CMAKE_SOURCE_DIR}/tools/gen-lsp-stubs.py" ${binding_srcs} "${lsp_stubs}"
    DEPENDS ${binding_srcs} "${CMAKE_SOURCE_DIR}/tools/gen-lsp-stubs.py"
    VERBATIM)
add_custom_target(janet_lsp_stubs ALL DEPENDS "${lsp_stubs}")
