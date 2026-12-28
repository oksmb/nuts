/** Watch: the link observed until somebody stops it. Every drop, speed change and burst of
 * errors is kept with its time; errors and the signal margin are logged over the whole run. */
#pragma once

#include "../nuts/proto/nuts_proto.h"

void watch_run(void);

/** Another second in the log. When it is full, two steps become one. */
void watch_log(NpWatch* w, uint32_t errors, bool down, int8_t snr);
/** Something happened; the oldest goes when there is no room. */
void watch_event(NpWatch* w, uint8_t kind, uint32_t n);
