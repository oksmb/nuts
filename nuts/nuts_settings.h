/* The settings live on the board (NpSettings in its flash), shared with the terminal menus.
 * The SD card keeps a copy, for menus without a board and for a board never set up. */
#pragma once

#include "proto/nuts_proto.h"

/* unsent: changed here without a board; the next one that connects gets them */
void nuts_settings_load(NpSettings* s, bool* unsent);
void nuts_settings_save(const NpSettings* s, bool unsent);
