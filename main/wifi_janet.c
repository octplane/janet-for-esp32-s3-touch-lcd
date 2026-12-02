/* Janet bindings for Wi-Fi in station mode (wifi/...).
 * Started on first use. ESP-IDF saves the last network given to wifi/connect in NVS, so
 * (wifi/connect) with no arguments reconnects to it, e.g. from main.janet. While connection is
 * wanted, the event handler reconnects after every disconnection. */
#include <string.h>
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "janet.h"
#include "nvs_flash.h"

/* Written by the event handler (event task), read by Janet: single words, no lock needed */
static volatile bool want_connected;
static volatile bool connected;
static volatile uint32_t ip_addr; /* network byte order, 0 without an address */
static volatile uint8_t last_reason; /* wifi_err_reason_t of the last disconnection */
static bool started;

/* For other bindings, e.g. http/ */
bool wifi_janet_connected(void)
{
    return connected;
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START && want_connected) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        connected = false;
        ip_addr = 0;
        last_reason = ((wifi_event_sta_disconnected_t *)data)->reason;
        if (want_connected) {
            esp_wifi_connect();
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_addr = ((ip_event_got_ip_t *)data)->ip_info.ip.addr;
        connected = true;
    }
}

#define CHECK(call) do { esp_err_t e_ = (call); if (e_ != ESP_OK) janet_panicf("%s: %s", #call, esp_err_to_name(e_)); } while (0)

static void wifi_start(void)
{
    if (started) {
        return;
    }
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        CHECK(nvs_flash_erase()); /* only after a partition layout or NVS format change */
        err = nvs_flash_init();
    }
    CHECK(err);
    CHECK(esp_netif_init());
    err = esp_event_loop_create_default();
    if (err != ESP_ERR_INVALID_STATE) { /* already created is fine */
        CHECK(err);
    }
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    CHECK(esp_wifi_init(&cfg));
    CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));
    CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    CHECK(esp_wifi_start()); /* WIFI_EVENT_STA_START then connects if wanted */
    started = true;
}

static Janet cfun_connect(int32_t argc, Janet *argv)
{
    janet_arity(argc, 0, 2);
    wifi_config_t cfg = {0};
    if (argc >= 1) {
        const char *ssid = janet_getcstring(argv, 0);
        const char *password = janet_optcstring(argv, argc, 1, "");
        if (strlen(ssid) == 0 || strlen(ssid) > sizeof cfg.sta.ssid) {
            janet_panic("SSID must be 1 to 32 bytes");
        }
        if (strlen(password) >= sizeof cfg.sta.password) {
            janet_panic("password must be at most 63 bytes");
        }
        memcpy(cfg.sta.ssid, ssid, strlen(ssid));
        strcpy((char *)cfg.sta.password, password);
    }
    wifi_start();
    if (argc >= 1) {
        CHECK(esp_wifi_set_config(WIFI_IF_STA, &cfg)); /* also saved in NVS */
    } else {
        CHECK(esp_wifi_get_config(WIFI_IF_STA, &cfg));
        if (cfg.sta.ssid[0] == 0) {
            janet_panic("no saved network: use (wifi/connect ssid password) once");
        }
    }
    bool was_wanted = want_connected;
    want_connected = true;
    if (was_wanted) {
        esp_wifi_disconnect(); /* the handler reconnects with the new settings */
    } else {
        esp_wifi_connect();
    }
    return janet_wrap_nil();
}

static Janet cfun_disconnect(int32_t argc, Janet *argv)
{
    (void)argv;
    janet_fixarity(argc, 0);
    want_connected = false;
    if (started) {
        esp_wifi_disconnect();
    }
    return janet_wrap_nil();
}

static Janet cfun_status(int32_t argc, Janet *argv)
{
    (void)argv;
    janet_fixarity(argc, 0);
    const char *state = !started ? "off" : connected ? "connected" : want_connected ? "connecting" : "disconnected";
    JanetTable *t = janet_table(6);
    janet_table_put(t, janet_ckeywordv("state"), janet_ckeywordv(state));
    if (started) {
        wifi_config_t cfg;
        if (esp_wifi_get_config(WIFI_IF_STA, &cfg) == ESP_OK && cfg.sta.ssid[0]) {
            janet_table_put(t, janet_ckeywordv("ssid"), janet_cstringv((const char *)cfg.sta.ssid));
        }
        wifi_ap_record_t ap;
        if (connected && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            janet_table_put(t, janet_ckeywordv("rssi"), janet_wrap_integer(ap.rssi));
        }
        if (ip_addr) {
            esp_ip4_addr_t ip = {.addr = ip_addr};
            char buf[16];
            janet_table_put(t, janet_ckeywordv("ip"), janet_cstringv(esp_ip4addr_ntoa(&ip, buf, sizeof buf)));
        }
        if (!connected && last_reason) {
            janet_table_put(t, janet_ckeywordv("last-error"), janet_wrap_integer(last_reason));
        }
    }
    return janet_wrap_struct(janet_table_to_struct(t));
}

static Janet cfun_scan(int32_t argc, Janet *argv)
{
    (void)argv;
    janet_fixarity(argc, 0);
    wifi_start();
    esp_err_t err = esp_wifi_scan_start(NULL, true); /* blocks about 2 s */
    if (err != ESP_OK) {
        janet_panicf("scan failed: %s (it cannot run while connecting)", esp_err_to_name(err));
    }
    wifi_ap_record_t recs[20];
    uint16_t n = 20;
    CHECK(esp_wifi_scan_get_ap_records(&n, recs));
    JanetArray *out = janet_array(n);
    for (int i = 0; i < n; i++) {
        JanetKV *st = janet_struct_begin(4);
        janet_struct_put(st, janet_ckeywordv("ssid"), janet_cstringv((const char *)recs[i].ssid));
        janet_struct_put(st, janet_ckeywordv("rssi"), janet_wrap_integer(recs[i].rssi));
        janet_struct_put(st, janet_ckeywordv("channel"), janet_wrap_integer(recs[i].primary));
        janet_struct_put(st, janet_ckeywordv("secure"), janet_wrap_boolean(recs[i].authmode != WIFI_AUTH_OPEN));
        janet_array_push(out, janet_wrap_struct(janet_struct_end(st)));
    }
    return janet_wrap_array(out);
}

static const JanetReg wifi_cfuns[] = {
    {"connect", cfun_connect, "(wifi/connect &opt ssid password)\n\nConnect to a network and keep reconnecting. Returns at once: check wifi/status. The network is saved, so (wifi/connect) with no arguments reconnects to the last one, e.g. at boot."},
    {"disconnect", cfun_disconnect, "(wifi/disconnect)\n\nDisconnect and stop reconnecting. The saved network is kept."},
    {"status", cfun_status, "(wifi/status)\n\nConnection state: {:state :off|:connecting|:connected|:disconnected :ssid name :ip \"a.b.c.d\" :rssi dBm :last-error reason}. Keys without a value are left out; :last-error is an ESP-IDF wifi_err_reason_t code."},
    {"scan", cfun_scan, "(wifi/scan)\n\nList up to 20 nearby networks: [{:ssid name :rssi dBm :channel n :secure bool} ...]. Blocks about 2 s, and fails while connecting."},
    {NULL, NULL, NULL},
};

void wifi_janet_register(JanetTable *env)
{
    janet_cfuns_prefix(env, "wifi", wifi_cfuns);
}
