/**
 * Text console on the host link, for a person at a terminal (PuTTY, screen, minicom)
 * on the board's USB serial port, or on a USB-serial adapter at the Flipper header.
 *
 * Commands start the same tests the Flipper starts, with the same settings, and their
 * reports come back as the same text the Flipper shows: redrawn in place while a test
 * runs (VT100 cursor movement), or printed one after another ("ansi off").
 *
 * The board tells a terminal from a program by what arrives between frames: the wire
 * protocol always opens a frame with SLIP END (0xC0); a person types text. Either one
 * switches the link to its mode, so nuts_cli.py and the Flipper keep working.
 *
 * A terminal gets the menus (tui.h): as soon as it opens the USB port, or at the first key
 * there. Ctrl-] is the way from there to the command line, and as the first byte goes
 * straight to it (scripts). On the header's UART only Ctrl-] opens a terminal: the Flipper
 * prints its own log on those pins while no app uses them. USB takes over from it.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "nuts_hal.h"

void console_reset(void);

/** A byte from a host. True: the console took it (typed text); false: it belongs to the
 * wire protocol. */
bool console_take(HalHost from, uint8_t b);

/** Notice a terminal that came or went. */
void console_poll(void);

/** A person is at a terminal. */
bool console_on(void);
/** ... on this link: what the instrument sends it goes to console_event(). */
bool console_on_host(HalHost h);
/** To the terminal. */
bool console_write(const char* s, size_t n); /* false: the terminal did not take it all */

/** An instrument event (NP_EVT_*), shown as text. */
void console_event(uint8_t type, const void* payload, size_t len);
