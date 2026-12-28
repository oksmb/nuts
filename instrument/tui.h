/**
 * On-board USB VT100/ANSI full-screen TUI for Nuts Rev C.
 *
 * Mirrors the Flipper Zero 3-option Home screen (Run All | Run 1 | Settings),
 * capability-filtered Run 1 menu, and paginated ResultBook viewer over any
 * standard serial terminal (picocom, screen, minicom, PuTTY) with zero host
 * software required. Press Ctrl-] at any time to escape cleanly to the raw
 * `nuts>` debug CLI.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../nuts/proto/nuts_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Reset TUI state (called by console_reset). */
void tui_reset(void);

/** Show the menus on the console's terminal. */
void tui_enter(void);

/** Let time pass (a lone Esc key, live status). False if it ended the menus. */
bool tui_poll(void);

/** Exit TUI mode, restoring terminal cursor and returning to raw CLI. */
void tui_exit(void);

/** True while the USB serial terminal is in interactive TUI mode. */
bool tui_active(void);

/** Feed one received byte in TUI mode. Returns true if still in TUI mode,
 *  or false if the user exited back to the raw `nuts>` CLI (Ctrl-] or Home q). */
bool tui_take(uint8_t b);

/** Handle an instrument event (REPORT, TDR, DONE) while TUI is active. */
void tui_event(uint8_t type, const void* payload, size_t len);

#ifdef __cplusplus
}
#endif
