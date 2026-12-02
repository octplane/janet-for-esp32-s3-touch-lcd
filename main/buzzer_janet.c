/* Janet bindings for the board's buzzer (buzzer/...): a square wave from the LEDC PWM peripheral.
 * Tones with a duration are stopped by an esp_timer, so Janet does not block. */
#include "driver/ledc.h"
#include "esp_timer.h"
#include "janet.h"

/* GPIO42 on boards with octal PSRAM (ESP32-S3R8, this one). Waveshare's older pin map says GPIO33,
 * which octal PSRAM uses. The backlight uses LEDC timer 1 and channel 1 (BSP), so use 2. */
#define BUZZER_GPIO 42
#define BUZZER_MODE LEDC_LOW_SPEED_MODE
#define BUZZER_TIMER LEDC_TIMER_2
#define BUZZER_CHANNEL LEDC_CHANNEL_2
#define BUZZER_DUTY_ON 512 /* 50% of 10 bits: loudest square wave */

static esp_timer_handle_t stop_timer;

static void buzzer_off(void)
{
    ledc_set_duty(BUZZER_MODE, BUZZER_CHANNEL, 0);
    ledc_update_duty(BUZZER_MODE, BUZZER_CHANNEL);
}

static void on_stop(void *arg)
{
    (void)arg;
    buzzer_off();
}

static void buzzer_init(void)
{
    if (stop_timer) {
        return;
    }
    ledc_timer_config_t timer = {
        .speed_mode = BUZZER_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = BUZZER_TIMER,
        .freq_hz = 2000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_channel_config_t channel = {
        .gpio_num = BUZZER_GPIO,
        .speed_mode = BUZZER_MODE,
        .channel = BUZZER_CHANNEL,
        .timer_sel = BUZZER_TIMER,
        .duty = 0,
    };
    const esp_timer_create_args_t stop_args = {.callback = on_stop, .name = "buzzer"};
    if (ledc_timer_config(&timer) != ESP_OK || ledc_channel_config(&channel) != ESP_OK ||
        esp_timer_create(&stop_args, &stop_timer) != ESP_OK) {
        janet_panic("buzzer init failed");
    }
}

static Janet cfun_tone(int32_t argc, Janet *argv)
{
    janet_arity(argc, 1, 2);
    int32_t hz = janet_getinteger(argv, 0);
    int32_t ms = janet_optinteger(argv, argc, 1, 0);
    if (hz < 20 || hz > 20000) {
        janet_panic("frequency must be 20 to 20000 Hz");
    }
    if (ms < 0) {
        janet_panic("duration must be positive");
    }
    buzzer_init();
    esp_timer_stop(stop_timer); /* a new tone replaces the current one; fails harmlessly if idle */
    if (ledc_set_freq(BUZZER_MODE, BUZZER_TIMER, hz) != ESP_OK) {
        janet_panicf("cannot play %d Hz", hz);
    }
    ledc_set_duty(BUZZER_MODE, BUZZER_CHANNEL, BUZZER_DUTY_ON);
    ledc_update_duty(BUZZER_MODE, BUZZER_CHANNEL);
    if (ms > 0) {
        esp_timer_start_once(stop_timer, (uint64_t)ms * 1000);
    }
    return janet_wrap_nil();
}

static Janet cfun_off(int32_t argc, Janet *argv)
{
    (void)argv;
    janet_fixarity(argc, 0);
    if (stop_timer) {
        esp_timer_stop(stop_timer);
        buzzer_off();
    }
    return janet_wrap_nil();
}

static const JanetReg buzzer_cfuns[] = {
    {"tone", cfun_tone, "(buzzer/tone hz &opt ms)\n\nPlay a square wave at hz (20 to 20000). With ms, stop after ms milliseconds; without, play until buzzer/off. Returns at once. The buzzer is loudest around 2000 to 4000 Hz."},
    {"off", cfun_off, "(buzzer/off)\n\nStop the buzzer."},
    {NULL, NULL, NULL},
};

void buzzer_janet_register(JanetTable *env)
{
    janet_cfuns_prefix(env, "buzzer", buzzer_cfuns);
}
