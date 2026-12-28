/* Who is talking to the board: the Flipper on the UART, a computer on USB, or both. Portable
 * (the host tests build it). The two links are independent; the instrument core keeps their
 * conversations apart. Both hosts send something at least every 2 s while connected. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define HOSTLINK_HOLD_MS 5000u

typedef enum {
    HOST_NONE,
    HOST_UART,
    HOST_USB,
} host_link_t;

/* Bytes arrived on `link` at `now` (ms). */
void hostlink_heard(host_link_t link, uint32_t now);

/* It has spoken within HOSTLINK_HOLD_MS. */
bool hostlink_alive(host_link_t link, uint32_t now);
