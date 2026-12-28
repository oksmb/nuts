/* Rev C 5-LED animation and status display engine: see leds.h. */
#include "leds.h"
#include "settings.h"
#include "inst.h"
#include "console.h"

#include <string.h>

/* ---- palette (0..255 before HAL brightness cap) ------------------------- */

typedef struct {
    uint8_t r, g, b;
} Rgb;

static const Rgb C_OFF        = {  0,   0,   0};
static const Rgb C_RED        = {255,   0,   0};
static const Rgb C_ORANGE     = {255,  72,   0};
static const Rgb C_AMBER      = {255, 110,   0};
static const Rgb C_YELLOW     = {255, 200,   0};
static const Rgb C_GREEN      = {  0, 220,   0};
static const Rgb C_TEAL       = {  0, 200, 180};
static const Rgb C_BLUE       = {  0,  80, 255};
static const Rgb C_VIOLET     = {170,   0, 255};
static const Rgb C_WHITE      = {180, 172, 160};

/* Rainbow block order for the 5-LED Tetris boot cascade (Red -> Violet). */
static const Rgb BOOT_COLORS[HAL_RGB_N] = {
    {255,   0,   0}, /* block 0 -> lands on D5: Red */
    {255,  72,   0}, /* block 1 -> lands on D4: Orange */
    {255, 200,   0}, /* block 2 -> lands on D3: Yellow */
    {  0, 220,   0}, /* block 3 -> lands on D2: Green */
    {170,   0, 255}, /* block 4 -> lands on D1: Violet */
};

/* ---- timing constants (ms) ---------------------------------------------- */

#define LED_TICK_MS       33u   /* ~30 Hz animation refresh */
#define THROB_PERIOD_MS   2000u /* slow, eye-friendly 0.5 Hz breathing */
#define THROB_MIN_SCALE   77u   /* ~30% of full brightness at trough */
#define THROB_MAX_SCALE   255u  /* 100% of capped brightness at peak */

#define BOOT_STEP_MS      90u   /* per-LED slide duration while a block falls */
#define BOOT_LAND_MS      140u  /* pause when a block lands and recolours the stack */
#define BOOT_FINAL_HOLD   280u  /* hold full Violet bar before fade-out */
#define BOOT_FADEOUT_MS   480u  /* smooth fade to black */
#define BOOT_PAUSE_MS     90u   /* brief dark beat before status mode */
#define BOOT_FADEIN_MS    320u  /* smooth ease-in into status display */

/* ---- state -------------------------------------------------------------- */

static const char* const BOOT_ANIM_NAMES[NpBootCount] = {
    "Blocks",
    "Scanner",
    "Aurora",
    "Collide",
    "Sparkle",
    "Warp",
    "Random",
};

static struct {
    LedPhase phase;
    uint8_t boot_anim;   /* saved preference: NpBootAnim (0..NpBootCount-1) */
    uint8_t active_anim; /* concrete animation playing (0..NpBootRandom-1) */
    uint8_t roll_count;  /* mixes into Random so repeated previews always vary */
    uint32_t boot_t0;
    uint32_t last_tick;
    bool ticked;
} ls;

/* ---- math helpers (integer only) ---------------------------------------- */

/* 33-entry half-wave cosine ease: (1 - cos(pi * i / 32)) / 2 scaled 0..255. */
static const uint8_t EASE32[33] = {
      0,   1,   2,   5,  10,  15,  21,  28,  37,  47,  57,  68,  80,  93, 106, 119,
    132, 146, 159, 172, 184, 196, 207, 217, 226, 234, 241, 246, 250, 253, 254, 255, 255,
};

/* Smooth 0..255 breathing wave over `period_ms`, mapped to [min_s, max_s]. */
static uint8_t throb_scale(uint32_t now, uint32_t period_ms, uint8_t min_s, uint8_t max_s) {
    uint32_t p = now % period_ms;
    uint32_t half = period_ms / 2u;
    uint32_t idx;
    if(p < half)
        idx = (p * 32u) / half;
    else
        idx = ((period_ms - p) * 32u) / half;
    if(idx > 32u) idx = 32u;
    uint8_t wave = EASE32[idx];
    return (uint8_t)(min_s + ((uint32_t)(max_s - min_s) * wave + 127u) / 255u);
}

static Rgb scale_rgb(Rgb c, uint8_t s) {
    Rgb out = {
        (uint8_t)(((uint16_t)c.r * s + 127u) / 255u),
        (uint8_t)(((uint16_t)c.g * s + 127u) / 255u),
        (uint8_t)(((uint16_t)c.b * s + 127u) / 255u),
    };
    return out;
}

static Rgb lerp_rgb(Rgb a, Rgb b, uint8_t t) {
    uint8_t inv = (uint8_t)(255u - t);
    Rgb out = {
        (uint8_t)(((uint16_t)a.r * inv + (uint16_t)b.r * t + 127u) / 255u),
        (uint8_t)(((uint16_t)a.g * inv + (uint16_t)b.g * t + 127u) / 255u),
        (uint8_t)(((uint16_t)a.b * inv + (uint16_t)b.b * t + 127u) / 255u),
    };
    return out;
}

static Rgb add_rgb(Rgb a, Rgb b) {
    uint16_t r = (uint16_t)a.r + b.r;
    uint16_t g = (uint16_t)a.g + b.g;
    uint16_t bl = (uint16_t)a.b + b.b;
    Rgb out = {
        (uint8_t)(r > 255u ? 255u : r),
        (uint8_t)(g > 255u ? 255u : g),
        (uint8_t)(bl > 255u ? 255u : bl),
    };
    return out;
}

static uint8_t ease_frac(uint32_t num, uint32_t den) {
    if(den == 0 || num >= den) return 255u;
    uint32_t idx = (num * 32u) / den;
    if(idx > 32u) idx = 32u;
    return EASE32[idx];
}

/* Curated 4-stop Northern Lights loop (emerald -> cyan -> violet -> magenta -> emerald). */
static Rgb aurora_color(uint8_t phase) {
    static const Rgb stops[4] = {
        {  0, 235, 110}, /* emerald */
        {  0, 195, 255}, /* glacier cyan */
        {135,  30, 255}, /* aurora violet */
        {220,  20, 175}, /* soft magenta */
    };
    uint8_t seg = (uint8_t)(phase >> 6);
    uint8_t frac = (uint8_t)((phase & 0x3Fu) << 2);
    return lerp_rgb(stops[seg & 3u], stops[(seg + 1u) & 3u], frac);
}

static void put_led(uint8_t out[HAL_RGB_N][3], uint8_t idx, Rgb c) {
    out[idx][0] = c.r;
    out[idx][1] = c.g;
    out[idx][2] = c.b;
}

/* ---- status frame computation (D1..D5) ---------------------------------- */

static Rgb speed_color(uint16_t mbps) {
    if(mbps == 0) return C_OFF;
    if(mbps <= 10) return C_RED;       /* 10M  */
    if(mbps <= 100) return C_ORANGE;   /* 100M */
    if(mbps <= 1000) return C_YELLOW;  /* 1G   */
    if(mbps <= 2500) return C_GREEN;   /* 2.5G */
    if(mbps <= 5000) return C_BLUE;    /* 5G   */
    return C_VIOLET;                   /* 10G  */
}

static void render_status(uint32_t now, uint8_t out[HAL_RGB_N][3]) {
    uint8_t breath = throb_scale(now, THROB_PERIOD_MS, THROB_MIN_SCALE, THROB_MAX_SCALE);

    /* D1 (0): Controller status */
    HalHost host = hal_host_kind();
    Rgb d1;
    if(host == HalHostFlipper) {
        d1 = C_ORANGE;
    } else if(host == HalHostUsb || console_on()) {
        d1 = C_TEAL;
    } else if(inst.peer_synced) {
        d1 = scale_rgb(C_RED, breath);
    } else {
        d1 = C_RED;
    }

    /* D2 (1): Job status (idle vs actively testing/serving) */
    bool busy = inst.task != NpTaskNone && !(inst.remote_auto && !inst.peer_synced);
    Rgb d2 = busy ? scale_rgb(C_BLUE, breath) : C_GREEN;

    /* D3 (2): U1 <-> U2 RGMII link (and crystal health) */
    Rgb d3;
    if(!hal_crystal_ok()) {
        d3 = scale_rgb(C_AMBER, breath);
    } else if(!inst.bridge_ok || !inst.mac_ok) {
        d3 = C_RED;
    } else if(inst.data_mbps >= 1000) {
        d3 = C_GREEN;
    } else {
        d3 = C_AMBER;
    }

    /* D4 (3): U2 <-> SFP SerDes & cage power */
    bool sfp_pwr = hal_sfp_powered();
    bool sfp_in = sfp_pwr && hal_sfp_present();
    Rgb d4;
    if(!sfp_pwr) {
        d4 = C_OFF;
    } else if(!sfp_in) {
        d4 = C_WHITE;
    } else if(inst.module_fault || hal_sfp_fault()) {
        d4 = C_RED;
    } else if(inst.module_booting) {
        d4 = scale_rgb(C_AMBER, breath);
    } else if(inst.serdes_up) {
        d4 = C_GREEN;
    } else if(inst.serdes_bypass) {
        d4 = C_VIOLET;
    } else {
        d4 = C_AMBER;
    }

    /* D5 (4): External cable/fiber link speed (ROYGBIV) */
    Rgb d5 = sfp_in ? speed_color(inst.ext_mbps) : C_OFF;

    put_led(out, 0, d1);
    put_led(out, 1, d2);
    put_led(out, 2, d3);
    put_led(out, 3, d4);
    put_led(out, 4, d5);
}

/* ---- selectable startup animations -------------------------------------- */

/* Shared closing transition: brief dark beat, then smooth ease-in into live status. */
static bool render_boot_tail(uint32_t elapsed, uint32_t tail_start, uint32_t now, uint8_t out[HAL_RGB_N][3]) {
    uint32_t t = tail_start;
    if(elapsed < t + BOOT_PAUSE_MS) return true;
    t += BOOT_PAUSE_MS;

    if(elapsed < t + BOOT_FADEIN_MS) {
        uint32_t lin = ((elapsed - t) * 255u) / BOOT_FADEIN_MS;
        uint8_t quad = (uint8_t)((lin * lin + 127u) / 255u);
        render_status(now, out);
        for(uint8_t k = 0; k < HAL_RGB_N; k++) {
            Rgb c = {out[k][0], out[k][1], out[k][2]};
            put_led(out, k, scale_rgb(c, quad));
        }
        return true;
    }
    return false;
}

/* 0. Blocks: Tetris-style rainbow cascade (original default). */
static bool render_boot_blocks(uint32_t elapsed, uint32_t now, uint8_t out[HAL_RGB_N][3]) {
    uint32_t t = 0;
    for(uint8_t b = 0; b < HAL_RGB_N; b++) {
        uint8_t dest = (uint8_t)(HAL_RGB_N - 1u - b);
        uint32_t slide_dur = (uint32_t)dest * BOOT_STEP_MS;
        if(elapsed < t + slide_dur) {
            uint8_t pos = (uint8_t)((elapsed - t) / BOOT_STEP_MS);
            put_led(out, pos, BOOT_COLORS[b]);
            if(b > 0) {
                for(uint8_t k = (uint8_t)(dest + 1u); k < HAL_RGB_N; k++)
                    put_led(out, k, BOOT_COLORS[b - 1u]);
            }
            return true;
        }
        t += slide_dur;

        uint32_t land_dur = (b == HAL_RGB_N - 1u) ? BOOT_FINAL_HOLD : BOOT_LAND_MS;
        if(elapsed < t + land_dur) {
            for(uint8_t k = dest; k < HAL_RGB_N; k++) put_led(out, k, BOOT_COLORS[b]);
            return true;
        }
        t += land_dur;
    }

    if(elapsed < t + BOOT_FADEOUT_MS) {
        uint32_t rem = (t + BOOT_FADEOUT_MS) - elapsed;
        uint32_t lin = (rem * 255u) / BOOT_FADEOUT_MS;
        uint8_t quad = (uint8_t)((lin * lin + 127u) / 255u);
        Rgb c = scale_rgb(BOOT_COLORS[HAL_RGB_N - 1u], quad);
        for(uint8_t k = 0; k < HAL_RGB_N; k++) put_led(out, k, c);
        return true;
    }
    return render_boot_tail(elapsed, t + BOOT_FADEOUT_MS, now, out);
}

/* 1. Scanner: Knight Rider / Cylon smooth crimson comet sweep with ember tail. */
static bool render_boot_scanner(uint32_t elapsed, uint32_t now, uint8_t out[HAL_RGB_N][3]) {
    const uint32_t leg1 = 520u, leg2 = 520u, leg3 = 420u, fade = 460u;
    int32_t pos = 512; /* 0..1024 across D1..D5 */
    int dir = 1;       /* +1 moving right, -1 moving left, 0 resting at center */
    uint8_t env = 255u;

    if(elapsed < leg1) {
        pos = ((int32_t)ease_frac(elapsed, leg1) * 1024) / 255;
        dir = 1;
        if(elapsed < 120u) env = ease_frac(elapsed, 120u);
    } else if(elapsed < leg1 + leg2) {
        pos = 1024 - ((int32_t)ease_frac(elapsed - leg1, leg2) * 1024) / 255;
        dir = -1;
    } else if(elapsed < leg1 + leg2 + leg3) {
        pos = ((int32_t)ease_frac(elapsed - leg1 - leg2, leg3) * 512) / 255;
        dir = 1;
    } else if(elapsed < leg1 + leg2 + leg3 + fade) {
        uint32_t rem = (leg1 + leg2 + leg3 + fade) - elapsed;
        uint32_t lin = (rem * 255u) / fade;
        env = (uint8_t)((lin * lin + 127u) / 255u);
        pos = 512;
        dir = 0;
    } else {
        return render_boot_tail(elapsed, leg1 + leg2 + leg3 + fade, now, out);
    }

    const Rgb hot = {255, 42, 4};
    const Rgb ember = {210, 0, 0};
    for(uint8_t k = 0; k < HAL_RGB_N; k++) {
        int32_t led_p = (int32_t)k * 256;
        int32_t diff = led_p - pos;
        int32_t dist = diff < 0 ? -diff : diff;
        /* Trailing side stretches further so the comet leaves a warm ember wake. */
        bool behind = (dir > 0 && diff < 0) || (dir < 0 && diff > 0);
        int32_t span = behind ? 460 : 240;
        if(dist < span) {
            uint32_t lin = (uint32_t)(span - dist) * 255u / (uint32_t)span;
            uint8_t intens = (uint8_t)((lin * lin + 127u) / 255u);
            Rgb base = lerp_rgb(ember, hot, intens);
            uint8_t sc = (uint8_t)(((uint16_t)intens * env + 127u) / 255u);
            put_led(out, k, scale_rgb(base, sc));
        }
    }
    return true;
}

/* 2. Aurora: flowing Northern Lights spectral wave across all 5 LEDs. */
static bool render_boot_aurora(uint32_t elapsed, uint32_t now, uint8_t out[HAL_RGB_N][3]) {
    const uint32_t dur = 2000u;
    if(elapsed >= dur) return render_boot_tail(elapsed, dur, now, out);

    uint8_t env = 255u;
    if(elapsed < 380u) {
        env = ease_frac(elapsed, 380u);
    } else if(elapsed > 1500u) {
        uint32_t rem = dur - elapsed;
        uint32_t lin = (rem * 255u) / (dur - 1500u);
        env = (uint8_t)((lin * lin + 127u) / 255u);
    }

    uint32_t drift = (elapsed * 220u) / dur;
    for(uint8_t k = 0; k < HAL_RGB_N; k++) {
        uint8_t phase = (uint8_t)((drift + (uint32_t)k * 34u) & 0xFFu);
        Rgb c = aurora_color(phase);
        /* Gentle traveling brightness ripple (190..255) for organic shimmer */
        uint8_t rip = throb_scale(elapsed + (uint32_t)k * 220u, 1200u, 185u, 255u);
        uint8_t sc = (uint8_t)(((uint16_t)env * rip + 127u) / 255u);
        put_led(out, k, scale_rgb(c, sc));
    }
    return true;
}

/* 3. Collide: cyan + magenta plasma pulses rush inward, collide at D3, ripple outward. */
static bool render_boot_collide(uint32_t elapsed, uint32_t now, uint8_t out[HAL_RGB_N][3]) {
    const uint32_t rush = 620u, flash = 260u, wave = 880u;
    const Rgb c_left = {0, 220, 255};
    const Rgb c_right = {255, 40, 145};
    const Rgb c_core = {255, 235, 190};

    if(elapsed < rush) {
        /* Accelerating inward trajectories (quadratic ease-in) */
        uint32_t lin = (elapsed * 255u) / rush;
        uint32_t acc = (lin * lin + 127u) / 255u;
        int32_t pos_l = (int32_t)((acc * 512u) / 255u);
        int32_t pos_r = 1024 - pos_l;
        uint8_t env = elapsed < 120u ? ease_frac(elapsed, 120u) : 255u;
        for(uint8_t k = 0; k < HAL_RGB_N; k++) {
            int32_t lp = (int32_t)k * 256;
            Rgb sum = C_OFF;
            int32_t dl = lp - pos_l;
            if(dl < 0) dl = -dl;
            if(dl < 320) {
                uint8_t s = (uint8_t)(((uint32_t)(320 - dl) * env) / 320u);
                sum = add_rgb(sum, scale_rgb(c_left, s));
            }
            int32_t dr = lp - pos_r;
            if(dr < 0) dr = -dr;
            if(dr < 320) {
                uint8_t s = (uint8_t)(((uint32_t)(320 - dr) * env) / 320u);
                sum = add_rgb(sum, scale_rgb(c_right, s));
            }
            put_led(out, k, sum);
        }
        return true;
    }

    if(elapsed < rush + flash) {
        uint8_t f = ease_frac(elapsed - rush, flash);
        put_led(out, 2, c_core);
        Rgb halo = lerp_rgb(C_VIOLET, c_core, f);
        put_led(out, 1, scale_rgb(halo, (uint8_t)(90u + (f >> 1))));
        put_led(out, 3, scale_rgb(halo, (uint8_t)(90u + (f >> 1))));
        return true;
    }

    if(elapsed < rush + flash + wave) {
        uint32_t we = elapsed - rush - flash;
        uint32_t lin = (we * 255u) / wave;
        uint32_t rem = 255u - lin;
        uint8_t decay = (uint8_t)((rem * rem + 127u) / 255u);
        int32_t radius = (int32_t)((ease_frac(we, wave) * 680u) / 255u);
        Rgb ring_col = lin < 128u ? lerp_rgb(c_core, C_VIOLET, (uint8_t)(lin * 2u))
                                  : lerp_rgb(C_VIOLET, C_BLUE, (uint8_t)((lin - 128u) * 2u));
        for(uint8_t k = 0; k < HAL_RGB_N; k++) {
            int32_t d_ctr = (int32_t)k * 256 - 512;
            if(d_ctr < 0) d_ctr = -d_ctr;
            int32_t d_ring = d_ctr - radius;
            if(d_ring < 0) d_ring = -d_ring;
            if(d_ring < 300) {
                uint32_t band = (uint32_t)(300 - d_ring) * 255u / 300u;
                uint8_t sc = (uint8_t)((band * decay + 127u) / 255u);
                put_led(out, k, scale_rgb(ring_col, sc));
            }
        }
        return true;
    }
    return render_boot_tail(elapsed, rush + flash + wave, now, out);
}

/* 4. Sparkle: staggered soft starfield swells culminating in a constellation glow. */
static bool render_boot_sparkle(uint32_t elapsed, uint32_t now, uint8_t out[HAL_RGB_N][3]) {
    const uint32_t dur = 2050u;
    if(elapsed >= dur) return render_boot_tail(elapsed, dur, now, out);

    static const Rgb star_col[HAL_RGB_N] = {
        {170, 225, 255}, /* ice blue */
        {200, 145, 255}, /* soft lavender */
        {255, 240, 200}, /* warm starlight */
        {120, 235, 250}, /* pale cyan */
        {165, 195, 255}, /* periwinkle */
    };
    static const uint16_t start_a[HAL_RGB_N] = {0u, 360u, 140u, 520u, 250u};
    static const uint16_t start_b[HAL_RGB_N] = {740u, 960u, 640u, 1080u, 850u};
    const uint32_t pulse_dur = 520u;
    const uint32_t fin_start = 1320u;

    for(uint8_t k = 0; k < HAL_RGB_N; k++) {
        uint8_t bright = 0;
        const uint16_t starts[2] = {start_a[k], start_b[k]};
        for(int p = 0; p < 2; p++) {
            if(elapsed >= starts[p] && elapsed < (uint32_t)starts[p] + pulse_dur) {
                uint32_t dt = elapsed - starts[p];
                uint32_t half = pulse_dur / 2u;
                uint8_t v = dt < half ? ease_frac(dt, half) : ease_frac(pulse_dur - dt, half);
                if(v > bright) bright = v;
            }
        }
        /* Constellation finale: all 5 gently bloom together and ease out */
        if(elapsed >= fin_start) {
            uint32_t dt = elapsed - fin_start;
            uint32_t fd = dur - fin_start;
            uint32_t peak = fd / 3u;
            uint8_t v = dt < peak ? ease_frac(dt, peak)
                                  : (uint8_t)(((fd - dt) * 255u) / (fd - peak));
            if(dt >= peak) v = (uint8_t)(((uint16_t)v * v + 127u) / 255u);
            v = (uint8_t)(((uint16_t)v * 210u) / 255u);
            if(v > bright) bright = v;
        }
        put_led(out, k, scale_rgb(star_col[k], bright));
    }
    return true;
}

/* 5. Warp: symmetric center-out reactor spool-up & hyperdrive jump. */
static bool render_boot_warp(uint32_t elapsed, uint32_t now, uint8_t out[HAL_RGB_N][3]) {
    const uint32_t dur = 1850u;
    if(elapsed >= dur) return render_boot_tail(elapsed, dur, now, out);

    static const uint16_t ring_on[3] = {0u, 320u, 640u};    /* dist from center: 0, 1, 2 */
    static const uint16_t ring_off[3] = {1380u, 1280u, 1180u};
    const Rgb warm = {255, 130, 0};
    const Rgb warp_c = {30, 210, 255};
    const Rgb jump_c = {190, 235, 255};

    for(uint8_t k = 0; k < HAL_RGB_N; k++) {
        uint8_t ring = k < 2 ? (uint8_t)(2u - k) : (uint8_t)(k - 2u); /* 2, 1, 0, 1, 2 */
        uint32_t on_t = ring_on[ring];
        uint32_t off_t = ring_off[ring];
        if(elapsed < on_t) continue;

        uint8_t env = 255u;
        if(elapsed < on_t + 260u) {
            env = ease_frac(elapsed - on_t, 260u);
        } else if(elapsed > off_t) {
            uint32_t fade_len = dur - off_t;
            uint32_t rem = dur - elapsed;
            uint32_t lin = (rem * 255u) / fade_len;
            env = (uint8_t)((lin * lin + 127u) / 255u);
        }

        /* Color shifts from warm amber core -> electric cyan -> crisp warp blue-white */
        uint8_t shift = elapsed < 1050u ? ease_frac(elapsed, 1050u) : 255u;
        Rgb c = lerp_rgb(ring == 0 ? warm : C_TEAL, warp_c, shift);
        if(elapsed >= 920u && elapsed < 1350u) {
            uint32_t dt = elapsed - 920u;
            uint8_t pulse = dt < 215u ? ease_frac(dt, 215u) : ease_frac(430u - dt, 215u);
            c = lerp_rgb(c, jump_c, pulse);
        }
        put_led(out, k, scale_rgb(c, env));
    }
    return true;
}

/* Returns true while the boot animation is still running, false once finished. */
static bool render_boot(uint32_t elapsed, uint32_t now, uint8_t out[HAL_RGB_N][3]) {
    memset(out, 0, HAL_RGB_N * 3u);
    switch(ls.active_anim) {
    case NpBootScanner: return render_boot_scanner(elapsed, now, out);
    case NpBootAurora:  return render_boot_aurora(elapsed, now, out);
    case NpBootCollide: return render_boot_collide(elapsed, now, out);
    case NpBootSparkle: return render_boot_sparkle(elapsed, now, out);
    case NpBootWarp:    return render_boot_warp(elapsed, now, out);
    case NpBootBlocks:
    default:            return render_boot_blocks(elapsed, now, out);
    }
}

static uint8_t resolve_boot_anim(uint8_t pref) {
    if(pref == NpBootRandom)
        return (uint8_t)((hal_random() + ls.roll_count++) % NpBootRandom);
    return pref < NpBootRandom ? pref : NpBootScanner;
}

/* ---- public API --------------------------------------------------------- */

void leds_init(void) {
    memset(&ls, 0, sizeof(ls));
    ls.boot_anim = NpBootScanner;
    ls.boot_anim = settings()->boot_anim < NpBootCount ? settings()->boot_anim : NpBootScanner;
    hal_rgb_brightness(settings()->led_bright);
    ls.active_anim = resolve_boot_anim(ls.boot_anim);
    ls.phase = LedPhaseBoot;
    ls.boot_t0 = hal_ms();
}

void leds_start_boot(void) {
    ls.active_anim = resolve_boot_anim(ls.boot_anim);
    ls.phase = LedPhaseBoot;
    ls.boot_t0 = hal_ms();
    ls.ticked = false;
}

void leds_preview_anim(uint8_t anim) {
    ls.active_anim = resolve_boot_anim(anim < NpBootCount ? anim : NpBootScanner);
    ls.phase = LedPhaseBoot;
    ls.boot_t0 = hal_ms();
    ls.ticked = false;
}

void leds_set_boot_anim(uint8_t anim, bool preview) {
    ls.boot_anim = anim < NpBootCount ? anim : NpBootScanner;
    settings()->boot_anim = ls.boot_anim;
    settings_touch();
    if(preview) leds_start_boot();
}

uint8_t leds_get_boot_anim(void) {
    return ls.boot_anim;
}

uint8_t leds_active_boot_anim(void) {
    return ls.active_anim;
}

const char* leds_boot_anim_name(uint8_t anim) {
    return anim < NpBootCount ? BOOT_ANIM_NAMES[anim] : BOOT_ANIM_NAMES[0];
}

void leds_save_prefs(void) {
    settings()->led_bright = hal_rgb_get_brightness();
    settings_touch();
}

void leds_override(bool manual) {
    ls.phase = manual ? LedPhaseManual : LedPhaseStatus;
    ls.ticked = false;
}

LedPhase leds_phase(void) {
    return ls.phase;
}

void leds_render(uint32_t now, uint8_t out[HAL_RGB_N][3]) {
    if(ls.phase == LedPhaseBoot) {
        if(render_boot(now - ls.boot_t0, now, out)) return;
        ls.phase = LedPhaseStatus;
    }
    render_status(now, out);
}

void leds_poll(void) {
    if(ls.phase == LedPhaseManual) return;
    uint32_t now = hal_ms();
    /* If a host-initiated test starts during the boot animation, jump straight to status mode. */
    if(ls.phase == LedPhaseBoot && inst.task != NpTaskNone && !inst.remote_auto) {
        ls.phase = LedPhaseStatus;
        ls.ticked = false;
    }
    if(ls.ticked && now - ls.last_tick < LED_TICK_MS) return;
    ls.last_tick = now;
    ls.ticked = true;

    uint8_t frame[HAL_RGB_N][3];
    leds_render(now, frame);
    hal_rgb_frame(frame);
}
