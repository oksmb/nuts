#include "nuts_settings.h"
#include "proto/nuts_options.h"

#include <furi.h>
#include <storage/storage.h>
#include <flipper_format/flipper_format.h>

#define NUTS_SETTINGS_PATH APP_DATA_PATH("settings.conf")
#define NUTS_SETTINGS_TYPE "Nuts Settings"

static uint32_t read_num(FlipperFormat* ff, const char* key, uint32_t otherwise) {
    uint32_t v;
    return flipper_format_rewind(ff) && flipper_format_read_uint32(ff, key, &v, 1) ? v : otherwise;
}

static bool read_flag(FlipperFormat* ff, const char* key) {
    bool v = false;
    return flipper_format_rewind(ff) && flipper_format_read_bool(ff, key, &v, 1) && v;
}

static void read_ip(FlipperFormat* ff, const char* key, uint8_t* out) {
    uint8_t v[4];
    if(flipper_format_rewind(ff) && flipper_format_read_hex(ff, key, v, 4)) memcpy(out, v, 4);
}

/* the file of Nuts 0.4 and before */
static void load_v1(FlipperFormat* ff, NpSettings* s) {
    static const uint16_t ber_seconds[4] = {10, 30, 60, 300};
    s->cfg.static_ip = read_flag(ff, "Static IP");
    read_ip(ff, "IP", s->cfg.ip);
    read_ip(ff, "Mask", s->cfg.mask);
    read_ip(ff, "Gateway", s->cfg.gw);
    read_ip(ff, "DNS", s->cfg.dns);
    uint32_t nvp = read_num(ff, "NVP", 66);
    s->cfg.nvp_pct = nvp >= 50 && nvp <= 90 ? (uint8_t)nvp : 66;
    np_set_pick(s, NpSetUnit, read_flag(ff, "Feet"));
    np_set_pick(s, NpSetTdrMode, read_flag(ff, "TDR Always"));
    np_set_pick(s, NpSetSpeed, (uint8_t)read_num(ff, "BER Speed", 0));
    s->cfg.ber_seconds = ber_seconds[read_num(ff, "BER Time", 0) & 3u];
    np_set_pick(s, NpSetBlink, (uint8_t)read_num(ff, "Blink Rate", 1));
    np_set_pick(s, NpSetBootAnim, (uint8_t)read_num(ff, "Boot Anim", NpBootScanner));
    np_set_pick(s, NpSetBright, (uint8_t)read_num(ff, "LED Bright", 2));
    s->cfg.run_all_mask = read_num(ff, "RunAll Mask", NP_TEST_DEFAULT_RUN_ALL);
}

void nuts_settings_load(NpSettings* s, bool* unsent) {
    np_settings_default(s);
    *unsent = false;
    Storage* storage = furi_record_open(RECORD_STORAGE);
    FlipperFormat* ff = flipper_format_file_alloc(storage);
    FuriString* type = furi_string_alloc();
    uint32_t version = 0;
    if(flipper_format_file_open_existing(ff, NUTS_SETTINGS_PATH) &&
       flipper_format_read_header(ff, type, &version) &&
       furi_string_cmp_str(type, NUTS_SETTINGS_TYPE) == 0) {
        NpSettings f;
        uint32_t n = 0;
        if(version == 1)
            load_v1(ff, s);
        else if(
            flipper_format_get_value_count(ff, "Settings", &n) && n == sizeof(f) &&
            flipper_format_read_hex(ff, "Settings", (uint8_t*)&f, sizeof(f))) {
            *s = f;
            *unsent = read_flag(ff, "Unsent");
        }
    }
    furi_string_free(type);
    flipper_format_free(ff);
    furi_record_close(RECORD_STORAGE);
}

void nuts_settings_save(const NpSettings* s, bool unsent) {
    Storage* storage = furi_record_open(RECORD_STORAGE);
    FlipperFormat* ff = flipper_format_file_alloc(storage);
    if(flipper_format_file_open_always(ff, NUTS_SETTINGS_PATH) &&
       flipper_format_write_header_cstr(ff, NUTS_SETTINGS_TYPE, 2) &&
       flipper_format_write_hex(ff, "Settings", (const uint8_t*)s, sizeof(*s)))
        flipper_format_write_bool(ff, "Unsent", &unsent, 1);
    flipper_format_free(ff);
    furi_record_close(RECORD_STORAGE);
}
