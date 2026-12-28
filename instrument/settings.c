#include "settings.h"
#include "inst.h"
#include "nuts_hal.h"

#include <string.h>

#define SAVE_AFTER_MS 1000u /* one flash write for a run of key presses */

static NpSettings live, told;
static bool dirty;
static uint32_t dirty_ms;

NpSettings* settings(void) {
    return &live;
}

void settings_load(void) {
    dirty = false;
    if(!hal_nv_load(&live, sizeof(live))) np_settings_default(&live);
    told = live;
}

static void save(void) {
    dirty = false;
    live.stored = 1;
    hal_nv_save(&live, sizeof(live));
}

/* true if something is different from what the hosts were last told */
static bool announce(void) {
    if(memcmp(&live, &told, sizeof(live)) == 0) return false;
    hal_rgb_brightness(live.led_bright);
    live.stored = 1;
    told = live;
    inst_send_all(NP_EVT_SETTINGS, &live, sizeof(live));
    return true;
}

void settings_touch(void) {
    if(!announce()) return;
    dirty = true;
    dirty_ms = hal_ms();
}

void settings_set(const NpSettings* s) {
    live = *s;
    if(live.boot_anim >= NpBootCount) live.boot_anim = NpBootScanner;
    live.stored = 1;
    (void)announce();
    save();
}

void settings_poll(void) {
    if(dirty && hal_ms() - dirty_ms >= SAVE_AFTER_MS) save();
}
