/**
 * Rev C five-LED status display and selectable bootup animations (D1..D5, left to right).
 *
 * Portable, polled, integer-only: runs at ~30 Hz during fades/throbs and skips bus writes
 * completely when steady (~144 us per 5-LED frame on CH32V307 = <0.5% CPU while breathing).
 *
 * Boot animations (NpBootAnim in nuts_proto.h):
 *   0 Blocks  - Falling Blocks (Tetris rainbow cascade)
 *   1 Scanner - Knight Rider / Cylon crimson comet sweep
 *   2 Aurora  - Flowing Northern Lights spectral wave
 *   3 Collide - Dual-pulse center collision & outward shockwave
 *   4 Sparkle - Asynchronous starfield shimmer
 *   5 Warp    - Center-out hyperdrive reactor ignition
 *   6 Random  - Pick one of 0..5 on every boot
 *
 * Status layout mirrors the board's left-to-right data flow:
 *   D1 (0): Controller  - Red (headless), Red throb (headless + remote-peer synced),
 *                         Orange (Flipper UART), Teal (USB)
 *   D2 (1): Job         - Dim Green (idle), Blue throb (actively testing / busy)
 *   D3 (2): U1 <-> U2   - Green (1G RGMII OK), Amber (100M degraded), Red (bridge/MAC fault),
 *                         Amber throb (25 MHz crystal fallback)
 *   D4 (3): U2 <-> SFP  - Off (SFP unpowered), Dim White (powered, empty cage),
 *                         Amber throb (module booting), Amber (SerDes down),
 *                         Green (SerDes up), Dim Violet (multi-gig SerDes bypass),
 *                         Red (module I2C/TX fault)
 *   D5 (4): Link speed  - Off (no link/module/power), ROYGBIV ascending:
 *                         Red 10M, Orange 100M, Yellow 1G, Green 2.5G, Blue 5G, Violet 10G
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "nuts_hal.h"
#include "../nuts/proto/nuts_proto.h"

typedef enum {
    LedPhaseBoot = 0, /* startup animation, fade-out, fade-in */
    LedPhaseStatus,   /* live D1..D5 hardware/link status */
    LedPhaseManual,   /* held by bring-up test or console `rgb` / `led off` */
} LedPhase;

/** Initialize LED engine, load NV preferences, and start the boot animation. */
void leds_init(void);

/** Replay the configured boot animation from the start (clears manual override). */
void leds_start_boot(void);

/** Replay a specific boot animation once without changing the saved preference. */
void leds_preview_anim(uint8_t anim);

/** Select and persist the boot animation (NpBootAnim). If `preview`, replay immediately. */
void leds_set_boot_anim(uint8_t anim, bool preview);

/** Configured boot animation preference (0..NpBootCount-1, including NpBootRandom). */
uint8_t leds_get_boot_anim(void);

/** Concrete animation (0..NpBootRandom-1) currently playing (resolved if Random). */
uint8_t leds_active_boot_anim(void);

/** Short human-readable name for a boot animation ID (<=7 chars, fits Flipper UI). */
const char* leds_boot_anim_name(uint8_t anim);

/** Persist current boot animation and LED brightness to MCU flash. */
void leds_save_prefs(void);

/** Pause (true) or resume (false) automatic status/boot rendering. */
void leds_override(bool manual);

/** Current operating phase. */
LedPhase leds_phase(void);

/** Advance animation/status display if due (throttled to ~30 Hz; cheap to call often). */
void leds_poll(void);

/** Render the current frame for timestamp `now` (ms) without touching the HAL (for tests). */
void leds_render(uint32_t now, uint8_t out[HAL_RGB_N][3]);
