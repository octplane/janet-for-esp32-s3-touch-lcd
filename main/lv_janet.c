/* Janet bindings for LVGL (lv/...) and the board (esp/...).
 *
 * Rules that keep LVGL and Janet safe together:
 * - Check and convert every argument BEFORE taking the LVGL lock: janet_panic longjmps out of
 *   the function and would leave the lock held.
 * - LVGL event and timer callbacks run in the LVGL task. They only queue (handler id, event code);
 *   the Janet task runs the handlers in lv_janet_dispatch_events(), called while the REPL waits.
 * - Lisp values never own LVGL objects: GC drops the wrapper, (lv/del obj) deletes the object.
 *   A delete callback clears the wrapper so a stale reference raises an error, not a crash. */
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include "bsp/esp-bsp.h"
#include "driver/usb_serial_jtag.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "janet.h"
#include "lvgl.h"

#define LOCKED(stmt) do { bsp_display_lock(0); stmt; bsp_display_unlock(); } while (0)

typedef struct {
    uint32_t id;
    lv_event_code_t code;
} queued_event_t;

static QueueHandle_t event_queue;
static JanetTable *handlers; /* handler id -> [f obj event] for lv/on, f for lv/timer */
static JanetTable *timers;   /* handler id -> pointer to its lv_timer_t */
static uint32_t next_handler_id = 1;

/* ---- lv/obj abstract type ---- */

typedef struct {
    lv_obj_t *obj; /* NULL once LVGL deleted the object */
} lvobj_t;

static void on_obj_deleted(lv_event_t *e)
{
    ((lvobj_t *)lv_event_get_user_data(e))->obj = NULL;
}

static int lvobj_gc(void *p, size_t len)
{
    (void)len;
    lvobj_t *w = p;
    LOCKED(if (w->obj) lv_obj_remove_event_cb_with_user_data(w->obj, on_obj_deleted, w));
    return 0;
}

static void lvobj_tostring(void *p, JanetBuffer *b)
{
    lvobj_t *w = p;
    if (w->obj) {
        char addr[24];
        snprintf(addr, sizeof addr, "%p", (void *)w->obj); /* janet_formatb's %p formats Janet values */
        janet_buffer_push_cstring(b, addr);
    } else {
        janet_buffer_push_cstring(b, "deleted");
    }
}

static const JanetAbstractType lvobj_type = {
    .name = "lv/obj",
    .gc = lvobj_gc,
    .tostring = lvobj_tostring,
};

/* Call with the LVGL lock held */
static Janet wrap_obj(lv_obj_t *obj)
{
    lvobj_t *w = janet_abstract(&lvobj_type, sizeof(lvobj_t));
    w->obj = obj;
    lv_obj_add_event_cb(obj, on_obj_deleted, LV_EVENT_DELETE, w);
    return janet_wrap_abstract(w);
}

static lv_obj_t *get_obj(const Janet *argv, int32_t n)
{
    lvobj_t *w = janet_getabstract(argv, n, &lvobj_type);
    if (!w->obj) {
        janet_panic("lv/obj was deleted");
    }
    return w->obj;
}

/* ---- keyword tables ---- */

typedef struct {
    const char *name;
    int value;
} kw_t;

static const kw_t EVENTS[] = {
    {"clicked", LV_EVENT_CLICKED},
    {"pressed", LV_EVENT_PRESSED},
    {"released", LV_EVENT_RELEASED},
    {"long-pressed", LV_EVENT_LONG_PRESSED},
    {"value-changed", LV_EVENT_VALUE_CHANGED},
    {NULL, 0},
};

static const kw_t ALIGNS[] = {
    {"center", LV_ALIGN_CENTER},
    {"top-left", LV_ALIGN_TOP_LEFT},
    {"top-mid", LV_ALIGN_TOP_MID},
    {"top-right", LV_ALIGN_TOP_RIGHT},
    {"bottom-left", LV_ALIGN_BOTTOM_LEFT},
    {"bottom-mid", LV_ALIGN_BOTTOM_MID},
    {"bottom-right", LV_ALIGN_BOTTOM_RIGHT},
    {"left-mid", LV_ALIGN_LEFT_MID},
    {"right-mid", LV_ALIGN_RIGHT_MID},
    {NULL, 0},
};

static const kw_t FLOWS[] = {
    {"row", LV_FLEX_FLOW_ROW},
    {"column", LV_FLEX_FLOW_COLUMN},
    {"row-wrap", LV_FLEX_FLOW_ROW_WRAP},
    {"column-wrap", LV_FLEX_FLOW_COLUMN_WRAP},
    {NULL, 0},
};

static int get_kw(const Janet *argv, int32_t n, const kw_t *table)
{
    const uint8_t *kw = janet_getkeyword(argv, n);
    for (const kw_t *k = table; k->name; k++) {
        if (!strcmp((const char *)kw, k->name)) {
            return k->value;
        }
    }
    janet_panicf("unknown keyword :%S", kw);
}

/* ---- events ---- */

static void on_event(lv_event_t *e)
{
    queued_event_t ev = {(uint32_t)(uintptr_t)lv_event_get_user_data(e), lv_event_get_code(e)};
    if (xQueueSend(event_queue, &ev, 0) != pdTRUE) {
        printf("lv: event queue full, event dropped\n");
    }
}

void lv_janet_dispatch_events(void)
{
    queued_event_t ev;
    while (xQueueReceive(event_queue, &ev, 0) == pdTRUE) {
        Janet key = janet_wrap_number(ev.id);
        if (ev.code == LV_EVENT_DELETE) {
            janet_table_remove(handlers, key);
            continue;
        }
        Janet handler = janet_table_get(handlers, key);
        JanetFunction *fn;
        int32_t argc = 0;
        Janet args[2];
        if (janet_checktype(handler, JANET_TUPLE)) { /* lv/on: (f obj event) */
            const Janet *h = janet_unwrap_tuple(handler);
            fn = janet_unwrap_function(h[0]);
            args[0] = h[1];
            args[1] = h[2];
            argc = 2;
        } else if (janet_checktype(handler, JANET_FUNCTION)) { /* lv/timer: (f) */
            fn = janet_unwrap_function(handler);
        } else {
            continue; /* already removed: event queued before lv/timer-del or deletion */
        }
        Janet out;
        JanetFiber *fiber = NULL;
        if (janet_pcall(fn, argc, args, &out, &fiber) != JANET_SIGNAL_OK) {
            janet_stacktrace(fiber, out);
            Janet timer = janet_table_get(timers, key);
            if (!janet_checktype(timer, JANET_NIL)) { /* would fail again on every tick */
                LOCKED(lv_timer_delete(janet_unwrap_pointer(timer)));
                janet_table_remove(timers, key);
                janet_table_remove(handlers, key);
                printf("timer %u stopped after this error\n", (unsigned)ev.id);
            }
            continue;
        }
        Janet timer = janet_table_get(timers, key); /* nil if the handler ran lv/timer-del */
        if (!janet_checktype(timer, JANET_NIL)) {
            LOCKED(lv_timer_resume(janet_unwrap_pointer(timer)));
        }
    }
}

/* ---- lv/... functions ---- */

static Janet cfun_screen(int32_t argc, Janet *argv)
{
    (void)argv;
    janet_fixarity(argc, 0);
    Janet out;
    LOCKED(out = wrap_obj(lv_screen_active()));
    return out;
}

typedef lv_obj_t *(*create_fn)(lv_obj_t *parent);

static Janet create(int32_t argc, Janet *argv, create_fn fn)
{
    janet_arity(argc, 0, 1);
    lv_obj_t *parent = argc ? get_obj(argv, 0) : NULL;
    Janet out;
    LOCKED(out = wrap_obj(fn(parent ? parent : lv_screen_active())));
    return out;
}

static Janet cfun_obj(int32_t argc, Janet *argv) { return create(argc, argv, lv_obj_create); }
static Janet cfun_label(int32_t argc, Janet *argv) { return create(argc, argv, lv_label_create); }
static Janet cfun_button(int32_t argc, Janet *argv) { return create(argc, argv, lv_button_create); }
static Janet cfun_image(int32_t argc, Janet *argv) { return create(argc, argv, lv_image_create); }
static Janet cfun_slider(int32_t argc, Janet *argv) { return create(argc, argv, lv_slider_create); }
static Janet cfun_bar(int32_t argc, Janet *argv) { return create(argc, argv, lv_bar_create); }
static Janet cfun_arc(int32_t argc, Janet *argv) { return create(argc, argv, lv_arc_create); }
static Janet cfun_switch(int32_t argc, Janet *argv) { return create(argc, argv, lv_switch_create); }
static Janet cfun_checkbox(int32_t argc, Janet *argv) { return create(argc, argv, lv_checkbox_create); }
static Janet cfun_spinner(int32_t argc, Janet *argv) { return create(argc, argv, lv_spinner_create); }

/* Sliders are bars and spinners are arcs to LVGL, so these two classes cover all value widgets. */
static bool is_arc(lv_obj_t *obj, const char *fn)
{
    if (lv_obj_has_class(obj, &lv_arc_class)) {
        return true;
    }
    if (!lv_obj_has_class(obj, &lv_bar_class)) {
        janet_panicf("%s needs a slider, bar or arc", fn);
    }
    return false;
}

static Janet cfun_set_value(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 2);
    lv_obj_t *obj = get_obj(argv, 0);
    int32_t v = janet_getinteger(argv, 1);
    if (is_arc(obj, "lv/set-value")) {
        LOCKED(lv_arc_set_value(obj, v));
    } else {
        LOCKED(lv_bar_set_value(obj, v, LV_ANIM_OFF));
    }
    return argv[0];
}

static Janet cfun_value(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 1);
    lv_obj_t *obj = get_obj(argv, 0);
    int32_t v;
    if (is_arc(obj, "lv/value")) {
        LOCKED(v = lv_arc_get_value(obj));
    } else {
        LOCKED(v = lv_bar_get_value(obj));
    }
    return janet_wrap_integer(v);
}

static Janet cfun_set_range(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 3);
    lv_obj_t *obj = get_obj(argv, 0);
    int32_t min = janet_getinteger(argv, 1), max = janet_getinteger(argv, 2);
    if (min >= max) {
        janet_panic("min must be less than max");
    }
    if (is_arc(obj, "lv/set-range")) {
        LOCKED(lv_arc_set_range(obj, min, max));
    } else {
        LOCKED(lv_bar_set_range(obj, min, max));
    }
    return argv[0];
}

static Janet cfun_checked(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 1);
    lv_obj_t *obj = get_obj(argv, 0);
    bool on;
    LOCKED(on = lv_obj_has_state(obj, LV_STATE_CHECKED));
    return janet_wrap_boolean(on);
}

static Janet cfun_set_checked(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 2);
    lv_obj_t *obj = get_obj(argv, 0);
    bool on = janet_truthy(argv[1]);
    if (on) {
        LOCKED(lv_obj_add_state(obj, LV_STATE_CHECKED));
    } else {
        LOCKED(lv_obj_remove_state(obj, LV_STATE_CHECKED));
    }
    return argv[0];
}

static Janet cfun_flex(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 2);
    lv_obj_t *obj = get_obj(argv, 0);
    int flow = get_kw(argv, 1, FLOWS);
    LOCKED(lv_obj_set_flex_flow(obj, flow));
    return argv[0];
}

static Janet cfun_set_pad(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 2);
    lv_obj_t *obj = get_obj(argv, 0);
    int32_t px = janet_getinteger(argv, 1);
    LOCKED(lv_obj_set_style_pad_all(obj, px, 0));
    return argv[0];
}

static Janet cfun_set_gap(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 2);
    lv_obj_t *obj = get_obj(argv, 0);
    int32_t px = janet_getinteger(argv, 1);
    LOCKED(lv_obj_set_style_pad_gap(obj, px, 0));
    return argv[0];
}

static Janet cfun_set_radius(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 2);
    lv_obj_t *obj = get_obj(argv, 0);
    int32_t px = janet_getinteger(argv, 1);
    LOCKED(lv_obj_set_style_radius(obj, px, 0));
    return argv[0];
}

static Janet cfun_set_border(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 3);
    lv_obj_t *obj = get_obj(argv, 0);
    int32_t width = janet_getinteger(argv, 1);
    lv_color_t c = lv_color_hex((uint32_t)janet_getinteger64(argv, 2));
    LOCKED(lv_obj_set_style_border_width(obj, width, 0); lv_obj_set_style_border_color(obj, c, 0));
    return argv[0];
}

static Janet cfun_set_opa(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 2);
    lv_obj_t *obj = get_obj(argv, 0);
    int32_t opa = janet_getinteger(argv, 1);
    if (opa < 0 || opa > 255) {
        janet_panic("opacity must be in [0, 255]");
    }
    LOCKED(lv_obj_set_style_opa(obj, (lv_opa_t)opa, 0));
    return argv[0];
}

static Janet cfun_hide(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 1);
    lv_obj_t *obj = get_obj(argv, 0);
    LOCKED(lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN));
    return argv[0];
}

static Janet cfun_show(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 1);
    lv_obj_t *obj = get_obj(argv, 0);
    LOCKED(lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN));
    return argv[0];
}

static Janet cfun_set_src(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 2);
    lv_obj_t *obj = get_obj(argv, 0);
    const char *name = janet_getcstring(argv, 1);
    if (!lv_obj_check_type(obj, &lv_image_class)) {
        janet_panic("lv/set-src needs an image");
    }
    char src[64]; /* LVGL's stdio driver maps drive S: to /spiffs/ (CONFIG_LV_FS_STDIO_*) */
    if (snprintf(src, sizeof src, "S:%s", name) >= (int)sizeof src) {
        janet_panic("file name too long");
    }
    lv_image_header_t header;
    lv_result_t res;
    LOCKED(res = lv_image_decoder_get_info(src, &header));
    if (res != LV_RESULT_OK) {
        janet_panicf("cannot open or decode %s in /spiffs (PNG, JPEG and BMP are supported)", name);
    }
    LOCKED(lv_image_set_src(obj, src)); /* LVGL copies file paths */
    return argv[0];
}

static Janet cfun_set_scale(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 2);
    lv_obj_t *obj = get_obj(argv, 0);
    double factor = janet_getnumber(argv, 1);
    if (!lv_obj_check_type(obj, &lv_image_class)) {
        janet_panic("lv/set-scale needs an image");
    }
    if (factor <= 0 || factor > 100) {
        janet_panic("scale factor must be in ]0, 100]");
    }
    LOCKED(lv_image_set_scale(obj, (uint32_t)(factor * 256))); /* 256 is 1x */
    return argv[0];
}

static Janet cfun_drop_image_cache(int32_t argc, Janet *argv)
{
    (void)argv;
    janet_fixarity(argc, 0);
    LOCKED(lv_image_cache_drop(NULL); lv_image_header_cache_drop(NULL));
    return janet_wrap_nil();
}

static Janet cfun_set_text(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 2);
    lv_obj_t *obj = get_obj(argv, 0);
    const char *text = (const char *)janet_to_string(argv[1]); /* any value, like `string` */
    if (lv_obj_check_type(obj, &lv_checkbox_class)) {
        LOCKED(lv_checkbox_set_text(obj, text));
        return argv[0];
    }
    if (!lv_obj_check_type(obj, &lv_label_class)) {
        janet_panic("lv/set-text needs a label or checkbox");
    }
    LOCKED(lv_label_set_text(obj, text));
    return argv[0];
}

static Janet cfun_center(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 1);
    lv_obj_t *obj = get_obj(argv, 0);
    LOCKED(lv_obj_center(obj));
    return argv[0];
}

static Janet cfun_align(int32_t argc, Janet *argv)
{
    janet_arity(argc, 2, 4);
    lv_obj_t *obj = get_obj(argv, 0);
    int align = get_kw(argv, 1, ALIGNS);
    int32_t x = janet_optinteger(argv, argc, 2, 0);
    int32_t y = janet_optinteger(argv, argc, 3, 0);
    LOCKED(lv_obj_align(obj, align, x, y));
    return argv[0];
}

static Janet cfun_set_pos(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 3);
    lv_obj_t *obj = get_obj(argv, 0);
    int32_t x = janet_getinteger(argv, 1), y = janet_getinteger(argv, 2);
    LOCKED(lv_obj_set_pos(obj, x, y));
    return argv[0];
}

static Janet cfun_set_size(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 3);
    lv_obj_t *obj = get_obj(argv, 0);
    int32_t w = janet_getinteger(argv, 1), h = janet_getinteger(argv, 2);
    LOCKED(lv_obj_set_size(obj, w, h));
    return argv[0];
}

static Janet cfun_set_bg_color(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 2);
    lv_obj_t *obj = get_obj(argv, 0);
    lv_color_t c = lv_color_hex((uint32_t)janet_getinteger64(argv, 1));
    LOCKED(lv_obj_set_style_bg_color(obj, c, 0); lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0));
    return argv[0];
}

static Janet cfun_set_text_color(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 2);
    lv_obj_t *obj = get_obj(argv, 0);
    lv_color_t c = lv_color_hex((uint32_t)janet_getinteger64(argv, 1));
    LOCKED(lv_obj_set_style_text_color(obj, c, 0));
    return argv[0];
}

static Janet cfun_del(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 1);
    lv_obj_t *obj = get_obj(argv, 0);
    LOCKED(lv_obj_delete(obj));
    return janet_wrap_nil();
}

static Janet cfun_clean(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 1);
    lv_obj_t *obj = get_obj(argv, 0);
    LOCKED(lv_obj_clean(obj));
    return argv[0];
}

static bool accepts_args(const JanetFunction *fn, int32_t n)
{
    const JanetFuncDef *def = fn->def;
    return def->min_arity <= n && (def->max_arity >= n || (def->flags & JANET_FUNCDEF_FLAG_VARARG));
}

static Janet cfun_on(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 3);
    lv_obj_t *obj = get_obj(argv, 0);
    lv_event_code_t code = get_kw(argv, 1, EVENTS);
    JanetFunction *fn = janet_getfunction(argv, 2);
    if (!accepts_args(fn, 2)) { /* fail here, not on every event */
        janet_panic("handler must take two arguments: (fn [obj event] ...)");
    }
    uint32_t id = next_handler_id++;
    Janet handler[3] = {argv[2], argv[0], argv[1]};
    janet_table_put(handlers, janet_wrap_number(id), janet_wrap_tuple(janet_tuple_n(handler, 3)));
    LOCKED(lv_obj_add_event_cb(obj, on_event, code, (void *)(uintptr_t)id);
           lv_obj_add_event_cb(obj, on_event, LV_EVENT_DELETE, (void *)(uintptr_t)id));
    return argv[0];
}

static void on_timer(lv_timer_t *t)
{
    /* One tick in flight per timer: a slow handler must not fill the queue and drop touch events.
     * lv_janet_dispatch_events() resumes the timer once the handler has run. */
    queued_event_t ev = {(uint32_t)(uintptr_t)lv_timer_get_user_data(t), LV_EVENT_ALL};
    if (xQueueSend(event_queue, &ev, 0) == pdTRUE) {
        lv_timer_pause(t);
    }
}

static Janet cfun_timer(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 2);
    int32_t ms = janet_getinteger(argv, 0);
    JanetFunction *fn = janet_getfunction(argv, 1);
    if (ms < 1) {
        janet_panic("period must be at least 1 ms");
    }
    uint32_t id = next_handler_id++;
    Janet key = janet_wrap_number(id);
    janet_table_put(handlers, key, janet_wrap_function(fn));
    lv_timer_t *t;
    LOCKED(t = lv_timer_create(on_timer, ms, (void *)(uintptr_t)id));
    janet_table_put(timers, key, janet_wrap_pointer(t));
    return key;
}

static Janet cfun_timer_del(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 1);
    Janet key = janet_wrap_number(janet_getinteger(argv, 0));
    Janet timer = janet_table_get(timers, key);
    if (janet_checktype(timer, JANET_NIL)) {
        janet_panic("no such timer");
    }
    LOCKED(lv_timer_delete(janet_unwrap_pointer(timer)));
    janet_table_remove(timers, key);
    janet_table_remove(handlers, key); /* events still queued for it are ignored */
    return janet_wrap_nil();
}

static Janet cfun_touch(int32_t argc, Janet *argv)
{
    (void)argv;
    janet_fixarity(argc, 0);
    lv_indev_t *indev = bsp_display_get_input_dev();
    if (!indev) {
        janet_panic("no touch input device");
    }
    lv_point_t p = {0};
    bool pressed = false;
    LOCKED(lv_indev_get_point(indev, &p); pressed = lv_indev_get_state(indev) == LV_INDEV_STATE_PRESSED);
    Janet t[3] = {janet_wrap_integer(p.x), janet_wrap_integer(p.y), janet_wrap_boolean(pressed)};
    return janet_wrap_tuple(janet_tuple_n(t, 3));
}

/* ---- esp/... functions ---- */

static Janet cfun_readline(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 2);
    const char *prompt = janet_getcstring(argv, 0);
    JanetBuffer *buf = janet_getbuffer(argv, 1);
    fputs(prompt, stdout);
    fflush(stdout);
    for (;;) {
        lv_janet_dispatch_events(); /* touch handlers run while the REPL waits for input */
        uint8_t c;
        if (usb_serial_jtag_read_bytes(&c, 1, pdMS_TO_TICKS(5)) <= 0 || c == '\r') {
            continue;
        }
        janet_buffer_push_u8(buf, c);
        if (c == '\n') {
            return argv[1];
        }
    }
}

/* Files in /spiffs, named as lv/set-src names them. SPIFFS is flat: "icons/a.png" is one name. */
static Janet cfun_ls(int32_t argc, Janet *argv)
{
    (void)argv;
    janet_fixarity(argc, 0);
    DIR *dir = opendir("/spiffs");
    if (!dir) {
        janet_panic("cannot open /spiffs");
    }
    JanetArray *names = janet_array(16);
    for (struct dirent *e; (e = readdir(dir));) {
        janet_array_push(names, janet_cstringv(e->d_name));
    }
    closedir(dir);
    return janet_wrap_array(names);
}

static Janet cfun_rm(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 1);
    const char *name = janet_getcstring(argv, 0);
    char path[64];
    if (snprintf(path, sizeof path, "/spiffs/%s", name) >= (int)sizeof path) {
        janet_panic("file name too long");
    }
    if (unlink(path) != 0) {
        janet_panicf("cannot remove %s from /spiffs", name);
    }
    return janet_wrap_nil();
}

static Janet cfun_heap(int32_t argc, Janet *argv)
{
    (void)argv;
    janet_fixarity(argc, 0);
    JanetKV *st = janet_struct_begin(2);
    janet_struct_put(st, janet_ckeywordv("psram-free"),
                     janet_wrap_number(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    janet_struct_put(st, janet_ckeywordv("internal-free"),
                     janet_wrap_number(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
    return janet_wrap_struct(janet_struct_end(st));
}

static Janet cfun_millis(int32_t argc, Janet *argv)
{
    (void)argv;
    janet_fixarity(argc, 0);
    return janet_wrap_number((double)(esp_timer_get_time() / 1000));
}

static Janet cfun_sleep(int32_t argc, Janet *argv)
{
    janet_fixarity(argc, 1);
    vTaskDelay(pdMS_TO_TICKS(janet_getinteger(argv, 0)));
    return janet_wrap_nil();
}

static const JanetReg lv_cfuns[] = {
    {"screen", cfun_screen, "(lv/screen)\n\nThe active screen."},
    {"obj", cfun_obj, "(lv/obj &opt parent)\n\nCreate a base object (a container)."},
    {"label", cfun_label, "(lv/label &opt parent)\n\nCreate a label."},
    {"button", cfun_button, "(lv/button &opt parent)\n\nCreate a button. Put a label in it for text."},
    {"image", cfun_image, "(lv/image &opt parent)\n\nCreate an image. Set the file with lv/set-src."},
    {"set-src", cfun_set_src, "(lv/set-src image file)\n\nShow file from /spiffs (the janet/ folder), e.g. \"logo.png\". PNG, JPEG and BMP are supported. Decoded images are cached."},
    {"set-scale", cfun_set_scale, "(lv/set-scale image factor)\n\nScale an image, 1 is the original size."},
    {"drop-image-cache", cfun_drop_image_cache, "(lv/drop-image-cache)\n\nForget all decoded images, so files replaced on the board are read again by the next lv/set-src. Images already on screen keep their current pixels."},
    {"slider", cfun_slider, "(lv/slider &opt parent)\n\nCreate a slider, range 0 to 100. Fires :value-changed while dragged."},
    {"bar", cfun_bar, "(lv/bar &opt parent)\n\nCreate a progress bar, range 0 to 100."},
    {"arc", cfun_arc, "(lv/arc &opt parent)\n\nCreate a round slider, range 0 to 100. Fires :value-changed while dragged."},
    {"switch", cfun_switch, "(lv/switch &opt parent)\n\nCreate an on/off switch. Read it with lv/checked?. Fires :value-changed when toggled."},
    {"checkbox", cfun_checkbox, "(lv/checkbox &opt parent)\n\nCreate a checkbox. Set its text with lv/set-text, read it with lv/checked?. Fires :value-changed when toggled."},
    {"spinner", cfun_spinner, "(lv/spinner &opt parent)\n\nCreate a spinning busy indicator."},
    {"set-value", cfun_set_value, "(lv/set-value obj n)\n\nSet the value of a slider, bar or arc. Does not fire :value-changed."},
    {"value", cfun_value, "(lv/value obj)\n\nThe value of a slider, bar or arc."},
    {"set-range", cfun_set_range, "(lv/set-range obj min max)\n\nSet the range of a slider, bar or arc."},
    {"checked?", cfun_checked, "(lv/checked? obj)\n\nTrue if a switch, checkbox or checkable object is on."},
    {"set-checked", cfun_set_checked, "(lv/set-checked obj on)\n\nTurn a switch or checkbox on or off. Does not fire :value-changed."},
    {"flex", cfun_flex, "(lv/flex obj flow)\n\nLay out the children of obj one after the other. flow is :row, :column, :row-wrap or :column-wrap."},
    {"set-pad", cfun_set_pad, "(lv/set-pad obj px)\n\nSet the space between the edge of obj and its children, in pixels."},
    {"set-gap", cfun_set_gap, "(lv/set-gap obj px)\n\nSet the space between the children of a flex container, in pixels."},
    {"set-radius", cfun_set_radius, "(lv/set-radius obj px)\n\nSet the corner radius in pixels."},
    {"set-border", cfun_set_border, "(lv/set-border obj width rgb)\n\nSet the border width in pixels (0 for none) and color, rgb as 0xRRGGBB."},
    {"set-opa", cfun_set_opa, "(lv/set-opa obj opa)\n\nSet the opacity of obj and its children, from 0 (invisible) to 255 (opaque)."},
    {"hide", cfun_hide, "(lv/hide obj)\n\nHide obj and its children. Hidden objects take no space in a flex layout and get no touch events."},
    {"show", cfun_show, "(lv/show obj)\n\nShow obj again after lv/hide."},
    {"set-text", cfun_set_text, "(lv/set-text obj value)\n\nSet the text of a label or checkbox. Any value is converted with `string`."},
    {"center", cfun_center, "(lv/center obj)\n\nCenter obj in its parent."},
    {"align", cfun_align, "(lv/align obj align &opt x y)\n\nAlign obj in its parent. align is :center, :top-left, :top-mid, :top-right, :bottom-left, :bottom-mid, :bottom-right, :left-mid or :right-mid."},
    {"set-pos", cfun_set_pos, "(lv/set-pos obj x y)\n\nSet the position in pixels, relative to the parent."},
    {"set-size", cfun_set_size, "(lv/set-size obj w h)\n\nSet the size in pixels."},
    {"set-bg-color", cfun_set_bg_color, "(lv/set-bg-color obj rgb)\n\nSet an opaque background color, rgb as 0xRRGGBB."},
    {"set-text-color", cfun_set_text_color, "(lv/set-text-color obj rgb)\n\nSet the text color, rgb as 0xRRGGBB."},
    {"del", cfun_del, "(lv/del obj)\n\nDelete obj and its children."},
    {"clean", cfun_clean, "(lv/clean obj)\n\nDelete the children of obj."},
    {"on", cfun_on, "(lv/on obj event f)\n\nCall (f obj event) on event: :clicked, :pressed, :released, :long-pressed or :value-changed. Handlers run while the REPL waits for input."},
    {"timer", cfun_timer, "(lv/timer ms f)\n\nCall (f) every ms milliseconds. Returns an id for lv/timer-del. Runs while the REPL waits for input, so with a resolution of about 5 ms. If the handler is slower than ms, ticks are skipped, not queued. A timer whose handler raises an error is stopped."},
    {"timer-del", cfun_timer_del, "(lv/timer-del id)\n\nStop the timer created by lv/timer."},
    {"touch", cfun_touch, "(lv/touch)\n\nLast touch point and state: [x y pressed?]."},
    {NULL, NULL, NULL},
};

static const JanetReg esp_cfuns[] = {
    {"readline", cfun_readline, "(esp/readline prompt buf)\n\nPrint prompt, append one line of USB serial input to buf. Runs pending UI events while waiting."},
    {"ls", cfun_ls, "(esp/ls)\n\nNames of the files in /spiffs, as lv/set-src takes them, e.g. @[\"main.janet\" \"icons/logo.png\"]."},
    {"rm", cfun_rm, "(esp/rm name)\n\nDelete a file from /spiffs. name is as esp/ls shows it. Flashing restores the files from janet/."},
    {"heap", cfun_heap, "(esp/heap)\n\nFree memory in bytes: {:psram-free n :internal-free n}."},
    {"millis", cfun_millis, "(esp/millis)\n\nMilliseconds since boot."},
    {"sleep", cfun_sleep, "(esp/sleep ms)\n\nBlock for ms milliseconds. UI events wait until it returns."},
    {NULL, NULL, NULL},
};

void lv_janet_register(JanetTable *env)
{
    event_queue = xQueueCreate(32, sizeof(queued_event_t));
    handlers = janet_table(16);
    janet_gcroot(janet_wrap_table(handlers));
    timers = janet_table(8);
    janet_gcroot(janet_wrap_table(timers));
    janet_cfuns_prefix(env, "lv", lv_cfuns);
    janet_cfuns_prefix(env, "esp", esp_cfuns);
}
