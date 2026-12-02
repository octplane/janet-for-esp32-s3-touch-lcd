/* Janet bindings for an HTTP(S) client (http/...), on esp_http_client.
 * Requests block the Janet task (so the REPL, touch and timer handlers) until they finish or time
 * out. HTTPS checks servers against the root certificates bundled by ESP-IDF (Mozilla's list). */
#include <ctype.h>
#include <string.h>
#include "esp_crt_bundle.h"
#include "esp_tls.h"
#include "mbedtls/x509.h"
#include "esp_http_client.h"
#include "janet.h"

bool wifi_janet_connected(void);

#define HTTP_TIMEOUT_MS 10000
#define HTTP_MAX_BODY (1024 * 1024) /* responses come from the network: cap what we keep in PSRAM */

typedef struct {
    JanetBuffer *body;
    JanetTable *headers;
    bool response_done; /* a response ended: the next header or data starts a new one (redirect) */
    bool too_big;
    esp_err_t tls_err; /* why the connection failed, from esp-tls: ESP_OK if unknown */
    int tls_code;      /* mbedTLS error code, negated by esp-tls (0x2700, not -0x2700); 0 if none */
} response_t;

/* Runs inside esp_http_client_perform, on the Janet task: may use Janet, must not janet_panic */
static esp_err_t on_http_event(esp_http_client_event_t *evt)
{
    response_t *r = evt->user_data;
    if ((evt->event_id == HTTP_EVENT_ON_HEADER || evt->event_id == HTTP_EVENT_ON_DATA) && r->response_done) {
        /* Only the last response (after redirects) is returned */
        r->body->count = 0;
        janet_table_clear(r->headers);
        r->response_done = false;
        r->too_big = false;
    }
    switch (evt->event_id) {
    case HTTP_EVENT_ON_HEADER: {
        /* Header names are case-insensitive: lower case makes (get headers "content-type") work */
        size_t n = strlen(evt->header_key);
        uint8_t *key = janet_string_begin((int32_t)n);
        for (size_t i = 0; i < n; i++) {
            key[i] = (uint8_t)tolower((unsigned char)evt->header_key[i]);
        }
        janet_table_put(r->headers, janet_wrap_string(janet_string_end(key)), janet_cstringv(evt->header_value ? evt->header_value : ""));
        break;
    }
    case HTTP_EVENT_ON_DATA:
        if (r->body->count + evt->data_len > HTTP_MAX_BODY) {
            r->too_big = true;
        } else {
            janet_buffer_push_bytes(r->body, evt->data, evt->data_len);
        }
        break;
    case HTTP_EVENT_ON_FINISH:
        r->response_done = true;
        break;
    case HTTP_EVENT_ERROR:
        if (evt->data) {
            int code = 0, flags = 0;
            esp_err_t e = esp_tls_get_and_clear_last_error(evt->data, &code, &flags);
            if (e != ESP_OK) {
                r->tls_err = e;
                r->tls_code = code;
            }
        }
        break;
    default:
        break;
    }
    return ESP_OK;
}

static esp_http_client_method_t parse_method(Janet m)
{
    static const struct { const char *name; esp_http_client_method_t method; } methods[] = {
        {"get", HTTP_METHOD_GET}, {"post", HTTP_METHOD_POST}, {"put", HTTP_METHOD_PUT},
        {"patch", HTTP_METHOD_PATCH}, {"delete", HTTP_METHOD_DELETE}, {"head", HTTP_METHOD_HEAD},
    };
    const uint8_t *kw = janet_getkeyword(&m, 0);
    for (size_t i = 0; i < sizeof(methods) / sizeof(methods[0]); i++) {
        if (!strcmp((const char *)kw, methods[i].name)) {
            return methods[i].method;
        }
    }
    janet_panicf("unknown method %v: use :get :post :put :patch :delete or :head", m);
}

static Janet do_request(esp_http_client_method_t method, const char *url, JanetByteView body,
                        const JanetKV *headers, int32_t header_cap)
{
    if (strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) {
        janet_panicf("URL must start with http:// or https://: %s", url);
    }
    /* Check header types before creating the client, so an error leaks nothing */
    for (int32_t i = 0; headers && i < header_cap; i++) {
        if (!janet_checktype(headers[i].key, JANET_NIL)
            && (!janet_checktypes(headers[i].key, JANET_TFLAG_BYTES) || !janet_checktypes(headers[i].value, JANET_TFLAG_BYTES))) {
            janet_panicf("headers must map strings to strings, got %v %v", headers[i].key, headers[i].value);
        }
    }
    /* Without a connection lwIP may not even be started, and DNS would only fail after a delay */
    if (!wifi_janet_connected()) {
        janet_panic("Wi-Fi is not connected: see (wifi/status)");
    }

    response_t r = {.body = janet_buffer(256), .headers = janet_table(8)};
    esp_http_client_config_t config = {
        .url = url,
        .method = method,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .event_handler = on_http_event,
        .user_data = &r,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .user_agent = "esp32-janet",
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        janet_panicf("cannot create a client for %s", url);
    }
    for (int32_t i = 0; headers && i < header_cap; i++) {
        if (!janet_checktype(headers[i].key, JANET_NIL)) {
            esp_http_client_set_header(client, (const char *)janet_to_string(headers[i].key),
                                       (const char *)janet_to_string(headers[i].value));
        }
    }
    if (body.len > 0) {
        esp_http_client_set_post_field(client, (const char *)body.bytes, body.len);
    }
    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    if (err != ESP_OK && r.tls_code == -MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) {
        janet_panicf("request to %s failed: the server's certificate is not trusted", url);
    }
    if (err != ESP_OK && r.tls_code) {
        janet_panicf("request to %s failed: %s (mbedTLS -0x%04x)", url, esp_err_to_name(r.tls_err), (uint64_t)r.tls_code);
    }
    if (err != ESP_OK) {
        janet_panicf("request to %s failed: %s", url, esp_err_to_name(r.tls_err != ESP_OK ? r.tls_err : err));
    }
    if (r.too_big) {
        janet_panicf("response from %s is larger than %d bytes", url, HTTP_MAX_BODY);
    }
    JanetKV *st = janet_struct_begin(3);
    janet_struct_put(st, janet_ckeywordv("status"), janet_wrap_integer(status));
    janet_struct_put(st, janet_ckeywordv("headers"), janet_wrap_struct(janet_table_to_struct(r.headers)));
    janet_struct_put(st, janet_ckeywordv("body"), janet_stringv(r.body->data, r.body->count));
    return janet_wrap_struct(janet_struct_end(st));
}

/* Headers argument: struct or table of strings, or nil */
static const JanetKV *opt_headers(const Janet *argv, int32_t argc, int32_t n, int32_t *cap)
{
    *cap = 0;
    if (n >= argc || janet_checktype(argv[n], JANET_NIL)) {
        return NULL;
    }
    int32_t len;
    const JanetKV *kvs;
    if (!janet_dictionary_view(argv[n], &kvs, &len, cap)) {
        janet_panic_type(argv[n], n, JANET_TFLAG_DICTIONARY);
    }
    return kvs;
}

static Janet cfun_get(int32_t argc, Janet *argv)
{
    janet_arity(argc, 1, 2);
    const char *url = janet_getcstring(argv, 0);
    int32_t cap;
    const JanetKV *headers = opt_headers(argv, argc, 1, &cap);
    return do_request(HTTP_METHOD_GET, url, (JanetByteView){0}, headers, cap);
}

static Janet cfun_request(int32_t argc, Janet *argv)
{
    janet_arity(argc, 2, 4);
    esp_http_client_method_t method = parse_method(argv[0]);
    const char *url = janet_getcstring(argv, 1);
    JanetByteView body = {0};
    if (argc > 2 && !janet_checktype(argv[2], JANET_NIL)) {
        body = janet_getbytes(argv, 2);
    }
    int32_t cap;
    const JanetKV *headers = opt_headers(argv, argc, 3, &cap);
    return do_request(method, url, body, headers, cap);
}

static const JanetReg http_cfuns[] = {
    {"get", cfun_get, "(http/get url &opt headers)\n\nGET url (http:// or https://) and return {:status code :headers {...} :body string}. headers is a struct of strings to send. Header names in the result are lower case. Follows redirects. Blocks until done, at most 10 s without data; the body is limited to 1 MB. Raises an error if Wi-Fi is not connected or the request fails; an HTTP error status such as 404 is returned, not raised."},
    {"request", cfun_request, "(http/request method url &opt body headers)\n\nSend a request and return {:status code :headers {...} :body string}. method is :get :post :put :patch :delete or :head; body is a string or buffer, or nil. Set the content type in headers, e.g. {\"Content-Type\" \"application/json\"}. Same rules as http/get."},
    {NULL, NULL, NULL},
};

void http_janet_register(JanetTable *env)
{
    janet_cfuns_prefix(env, "http", http_cfuns);
}
