/* Where a reading falls: low / normal / extreme, for the scales both screens draw.
 *
 * These are reference marks, not verdicts: nothing here fails a test. They come from
 * bench cables of known condition, measured with an AQR113C (docs/DESIGN.md, "Reference
 * ranges"): 4 m Cat6 control, 22 ft and 25 ft runs, an inline coupler, one plug with its
 * pairs untwisted, vintage Cat5, a split pair, a shorted cable. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    NpZoneGood = 0, /* what healthy cables read */
    NpZoneFair, /* works, with less in hand */
    NpZonePoor, /* what the faulty cables read */
} NpZone;

typedef struct {
    int16_t min, max; /* ends of the scale */
    int16_t fair, poor; /* first value outside good, and outside fair */
} NpRange; /* fair < poor: higher is worse; fair > poor: lower is worse */

/* 0.1 dB above the 10GBASE-T limit. Controls 3.3..6.8, untwisted plug 3.9, Cat5 2.9 */
static const NpRange np_range_snr = {0, 80, 30, 15};
/* 0.1 dB absolute SNR (PHYs that report no margin): healthy 88X3310 22..28, BCM84891L 33..39 */
static const NpRange np_range_abs_snr = {150, 400, 220, 200};
/* 0.1 ns; cable standards allow 45 ns over 100 m of horizontal cable, 50 ns a channel */
static const NpRange np_range_skew = {0, 600, 200, 450};
/* 0.001 decoder iterations a frame at 10G. Controls 1.06..1.67, coupler 1.60, Cat5 1.78 */
static const NpRange np_range_ldpc = {1000, 2500, 1700, 2000};
/* 0.1 ADC counts RMS with our transmitters off. Quiet 5..40 */
static const NpRange np_range_noise = {0, 2000, 800, 1500};
/* 0.1 dBm received optical power; the module in the cage sets the limits (np_range_light) */
static const NpRange np_range_rx_dbm = {-300, 0, -140, -180};
/* 0.1 C, the PHY's own sensor: 40..75 is usual for these modules in an open cage */
static const NpRange np_range_die = {200, 1100, 750, 900};

/* Near-end crosstalk in dBm by tone frequency; nearer 0 is worse. It rises with frequency
 * in any cable. The worst pair of the control cable reads -60/-32/-27 at 10/100/250 MHz,
 * of a 10 ft patch cable -58/-38/-31/-28/-27/-33 at 10/25/50/75/100/150, the untwisted
 * plug -55/-24/-25, the split pair -9/-11/-13. */
#define NP_NEXT_MIN_DBM (-70)
static inline NpRange np_range_next(uint16_t mhz) {
    static const int16_t at[5][3] = {{10, -40, -25}, {25, -35, -22}, {50, -29, -19}, {100, -26, -16}, {250, -21, -15}};
    NpRange r = {NP_NEXT_MIN_DBM, 0, at[4][1], at[4][2]};
    if(mhz <= at[0][0]) mhz = (uint16_t)at[0][0];
    for(int i = 1; i < 5; i++) {
        if((int)mhz > at[i][0]) continue;
        int32_t f = (int)mhz - at[i - 1][0], w = at[i][0] - at[i - 1][0];
        r.fair = (int16_t)(at[i - 1][1] + (at[i][1] - at[i - 1][1]) * f / w);
        r.poor = (int16_t)(at[i - 1][2] + (at[i][2] - at[i - 1][2]) * f / w);
        break;
    }
    return r;
}

static inline NpZone np_zone(const NpRange* r, int32_t v) {
    if(r->fair <= r->poor) return v >= r->poor ? NpZonePoor : v >= r->fair ? NpZoneFair : NpZoneGood;
    return v < r->poor ? NpZonePoor : v < r->fair ? NpZoneFair : NpZoneGood;
}

/* Position on a scale `width` wide, 0..width. */
static inline int32_t np_scale(const NpRange* r, int32_t v, int32_t width) {
    if(v < r->min) v = r->min;
    if(v > r->max) v = r->max;
    return (v - r->min) * width / (r->max - r->min);
}
