#include "hostlink.h"

static uint32_t last_ms[2];
static bool heard[2];

void hostlink_heard(host_link_t link, uint32_t now) {
    if(link == HOST_NONE) return;
    heard[link - 1] = true;
    last_ms[link - 1] = now;
}

bool hostlink_alive(host_link_t link, uint32_t now) {
    if(link == HOST_NONE || !heard[link - 1]) return false;
    if(now - last_ms[link - 1] > HOSTLINK_HOLD_MS) heard[link - 1] = false;
    return heard[link - 1];
}
