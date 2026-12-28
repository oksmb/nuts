/* The board's settings: one copy, kept in the MCU's flash and shared by the Flipper app,
 * the terminal menus and the CLI. */
#pragma once

#include "../nuts/proto/nuts_proto.h"

/** Read them from flash (defaults on a board that never saved any). */
void settings_load(void);
/** The live copy. Change a field, then call settings_touch(). */
NpSettings* settings(void);
/** Something may have changed: apply it, tell the hosts, and save it a moment later. */
void settings_touch(void);
/** Replace them all (from a host) and save at once: a Flipper may cut the power next. */
void settings_set(const NpSettings* s);
/** Save what settings_touch() left; called while the board is idle. */
void settings_poll(void);
