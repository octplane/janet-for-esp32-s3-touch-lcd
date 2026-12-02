/* Janet bindings for the QMI8658 6-axis IMU (imu/...), on the board's shared I2C bus.
 * The I2C master driver serialises access, so the touch driver in the LVGL task is not affected. */
#include "bsp/esp-bsp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "janet.h"
#include "qmi8658.h"

static qmi8658_dev_t imu;
static bool imu_ready;

/* Lazy: a missing or broken sensor raises an error in Janet instead of stopping the boot */
static void imu_init(void)
{
    if (imu_ready) {
        return;
    }
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (!bus) {
        janet_panic("I2C bus not available");
    }
    /* The address depends on how the board wires the SA0 pin */
    uint8_t addr = i2c_master_probe(bus, QMI8658_ADDRESS_HIGH, 50) == ESP_OK ? QMI8658_ADDRESS_HIGH
                                                                               : QMI8658_ADDRESS_LOW;
    /* Driver defaults: accel ±8 g, gyro ±512 °/s, both at 1 kHz; accel in mg, gyro in °/s */
    esp_err_t err = qmi8658_init(&imu, bus, addr);
    if (err != ESP_OK) {
        janet_panicf("IMU (QMI8658) init failed at 0x%x: %s", (uint64_t)addr, esp_err_to_name(err));
    }
    /* The first sample takes a few ms after enabling: without this, the first read is all zeros */
    bool ready = false;
    for (int i = 0; i < 100 && !ready; i++) {
        if (qmi8658_is_data_ready(&imu, &ready) != ESP_OK || !ready) {
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    }
    imu_ready = true;
}

/* The sensor is mounted rotated relative to the screen. Screen axes, like LVGL coordinates:
 * x toward the right edge, y toward the bottom edge, z into the screen (right-handed).
 * From the sensor's axes: (x y z) = (sy, -sx, sz). Checked on the board with samples/gyro.janet. */
static Janet screen_vec3(float sx, float sy, float sz)
{
    float x = sy, y = -sx, z = sz;
    Janet v[3] = {janet_wrap_number(x), janet_wrap_number(y), janet_wrap_number(z)};
    return janet_wrap_tuple(janet_tuple_n(v, 3));
}

static Janet cfun_read(int32_t argc, Janet *argv)
{
    (void)argv;
    janet_fixarity(argc, 0);
    imu_init();
    qmi8658_data_t d;
    esp_err_t err = qmi8658_read_sensor_data(&imu, &d);
    if (err != ESP_OK) {
        janet_panicf("IMU read failed: %s", esp_err_to_name(err));
    }
    JanetKV *st = janet_struct_begin(3);
    janet_struct_put(st, janet_ckeywordv("accel"), screen_vec3(d.accelX / 1000, d.accelY / 1000, d.accelZ / 1000));
    janet_struct_put(st, janet_ckeywordv("gyro"), screen_vec3(d.gyroX, d.gyroY, d.gyroZ));
    janet_struct_put(st, janet_ckeywordv("temp"), janet_wrap_number(d.temperature));
    return janet_wrap_struct(janet_struct_end(st));
}

static const JanetReg imu_cfuns[] = {
    {"read", cfun_read, "(imu/read)\n\nRead the IMU: {:accel [x y z] :gyro [x y z] :temp c}. Screen axes: x toward the right edge, y toward the bottom edge, z into the screen. At rest the axis pointing up reads +1 g, so flat and screen up, :accel is about [0 0 -1]. Acceleration in g (±8), rotation in degrees per second (±512, right-hand rule), temperature in °C. The first call initialises the sensor."},
    {NULL, NULL, NULL},
};

void imu_janet_register(JanetTable *env)
{
    janet_cfuns_prefix(env, "imu", imu_cfuns);
}
