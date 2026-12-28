#pragma once

#include <gui/canvas.h>
#include "../proto/nuts_proto.h"

/** Reflections along the cable, drawn from y `top` to the distance axis at `axis`.
 * zoom: pair 0..3, or 4 for all of them stacked. */
void tdr_draw_waveform(Canvas* canvas, const NpTdr* t, bool feet, uint8_t zoom, int32_t top, int32_t axis);
