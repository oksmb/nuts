/* Text console: see console.h. */
#include "console.h"
#include "../nuts/proto/nuts_options.h"
#include "inst.h"
#include "fmt.h"
#include "sfp.h"
#include "bridge.h"
#include "suite.h"
#include "aqr_diag.h"
#include "peer_ctrl.h"
#include "tui.h"
#include "settings.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define CON_LINE 64
#define PROMPT   "nuts> "

static struct {
    bool on; /* a person at a terminal has the link `host` */
    HalHost host;
    bool port_open; /* the USB port, at the last look */
    uint32_t port_ms; /* when it opened */
    bool ansi; /* redraw live reports in place */
    bool started; /* the running test was started here */
    bool cr; /* the last byte was CR: a following LF is the same Enter */
    uint8_t esc; /* escape sequence: 0 none, 1 after ESC, 2 after ESC [ */
    uint8_t len;
    char line[CON_LINE + 1];
    char last[CON_LINE + 1]; /* the last command, for Up */
    uint8_t shown; /* lines of the report on screen */
    uint16_t shown_crc; /* its checksum, 0: none */
} con;

/* ---- output ------------------------------------------------------------- */

static void out(const char* s, size_t n) {
    if(n) hal_host_write(con.host, (const uint8_t*)s, n);
}

bool console_write(const char* s, size_t n) {
    return !n || hal_host_write(con.host, (const uint8_t*)s, n);
}

static void outs(const char* s) {
    out(s, strlen(s));
}

static void outf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void outf(const char* fmt, ...) {
    char b[100];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    if(n > 0) out(b, (size_t)n < sizeof(b) ? (size_t)n : sizeof(b) - 1);
}

/* text with \n line ends, for a terminal (\r\n); returns the number of lines */
static uint8_t out_text(const char* t, size_t len) {
    uint8_t lines = 0;
    while(len) {
        const char* nl = memchr(t, '\n', len);
        size_t n = nl ? (size_t)(nl - t) : len;
        out(t, n);
        outs("\r\n");
        lines++;
        t += n + (nl ? 1 : 0);
        len -= n + (nl ? 1 : 0);
    }
    return lines;
}

static void prompt(void) {
    outs(PROMPT);
    out(con.line, con.len);
}

/* ---- settings and their names ------------------------------------------- */

static const struct {
    const char* name;
    uint16_t mask;
} speeds[] = {
    {"auto", NP_SPD_ALL},
    {"10M", NP_SPD_10F},
    {"100M", NP_SPD_100F},
    {"1G", NP_SPD_1000F},
    {"2.5G", NP_SPD_2500},
    {"5G", NP_SPD_5000},
    {"10G", NP_SPD_10000},
};

static bool eq(const char* a, const char* b) {
    for(; *a && *b; a++, b++) {
        char x = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
        char y = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
        if(x != y) return false;
    }
    return *a == *b;
}

static bool num(const char* s, uint32_t* v) {
    uint32_t x = 0;
    if(!*s) return false;
    for(int i = 0; s[i]; i++) {
        if(s[i] < '0' || s[i] > '9' || i >= 7) return false;
        x = x * 10u + (uint32_t)(s[i] - '0');
    }
    *v = x;
    return true;
}

/* "a.b.c.d", or with prefix != NULL also "a.b.c.d/n" (*prefix -1 without) */
static bool ipv4(const char* s, uint8_t ip[4], int* prefix) {
    if(prefix) *prefix = -1;
    for(int i = 0; i < 4; i++) {
        uint32_t v = 0;
        int digits = 0;
        for(; *s >= '0' && *s <= '9' && digits < 3; s++, digits++) v = v * 10u + (uint32_t)(*s - '0');
        if(!digits || v > 255) return false;
        ip[i] = (uint8_t)v;
        if(i < 3 && *s++ != '.') return false;
    }
    if(*s == '/' && prefix) {
        uint32_t p;
        if(!num(s + 1, &p) || p > 32) return false;
        *prefix = (int)p;
        return true;
    }
    return *s == 0;
}

static void prefix_mask(int prefix, uint8_t mask[4]) {
    for(int i = 0; i < 4; i++) {
        int bits = prefix - 8 * i;
        bits = bits < 0 ? 0 : bits > 8 ? 8 : bits;
        mask[i] = (uint8_t)(0xFF00u >> bits);
    }
}

static const char* speed_name(uint16_t mask) {
    for(size_t i = 0; i < sizeof(speeds) / sizeof(speeds[0]); i++)
        if(speeds[i].mask == mask) return speeds[i].name;
    return "?";
}

static void show(void) {
    const NpConfig* c = &settings()->cfg;
    if(c->static_ip)
        outf(
            "IP: %u.%u.%u.%u/%u gw %u.%u.%u.%u dns %u.%u.%u.%u\r\n",
            c->ip[0], c->ip[1], c->ip[2], c->ip[3], nuts_mask_to_prefix(c->mask),
            c->gw[0], c->gw[1], c->gw[2], c->gw[3], c->dns[0], c->dns[1], c->dns[2], c->dns[3]);
    else
        outs("IP: DHCP\r\n");
    if(c->vlan) outf("VLAN: %u, tagged\r\n", c->vlan);
    else outs("VLAN: untagged\r\n");
    static const uint8_t gw[4] = {0, 0, 0, 0}, dns[4] = {255, 255, 255, 255};
    if(memcmp(c->ping_dst, gw, 4) == 0)
        outs("Ping: the gateway\r\n");
    else if(memcmp(c->ping_dst, dns, 4) == 0)
        outs("Ping: the DNS server\r\n");
    else
        outf("Ping: %u.%u.%u.%u\r\n", c->ping_dst[0], c->ping_dst[1], c->ping_dst[2], c->ping_dst[3]);
    outf("TDR velocity (NVP): %u %%\r\n", c->nvp_pct);
    outf("BER and loss test: %s, %u s\r\n", speed_name(c->ber_speeds), c->ber_seconds);
    outf("Port blinker: %u ms\r\n", c->blink_ms);
    outf("Live results: %s\r\n", con.ansi ? "redrawn in place (ansi on)" : "one after another (ansi off)");
}

static void help(void) {
    outs("Tests (Ctrl-C or q stops one; Up repeats the last command):\r\n"
         "  runall               streamlined capability-aware full suite (paginated)\r\n"
         "  link                 link, partner, pairs (live)\r\n"
         "  tdr [nvp]            cable test; nvp: velocity in % (66)\r\n"
         "  ber [speed] [s]      bit errors on a live link\r\n"
         "  loss [speed] [s]     frames out and back through a remote peer (1G max)\r\n"
         "                       speed: auto 10M 100M 1G 2.5G 5G 10G\r\n"
         "  switch               LLDP/CDP: switch, port, VLAN\r\n"
         "  ip [dhcp | a.b.c.d/n [gw] [dns]]   address, then a gateway ping\r\n"
         "  vlan off|1-4094      tag of ip, ping, dns and extip\r\n"
         "  ping [gw | dns | a.b.c.d]\r\n"
         "  dns                  looks a name up at each DNS server\r\n"
         "  extip                public address\r\n"
         "  sniffer              top talkers, protocol mix (live)\r\n"
         "  watch                link drops, errors and margin, until stopped\r\n"
         "  blink [ms]           port blinker\r\n"
         "  sfp                  module identity, optical levels\r\n"
         "  selftest, bringup    board checks\r\n"
         "  remote               be the far end for a tester elsewhere\r\n"
         "Other: show (settings), ansi on|off (live redraw), help\r\n"
         "Arguments are kept, also by the menus and the Flipper app.\r\n"
         "Debug (hex unless noted):\r\n"
         "  i2c scan | i2c <addr> <reg> [count] | i2c w <addr> <reg> <byte>...\r\n"
         "  mdio rb|c45|c22 <devad dec> <reg> [value]   the module's PHY\r\n"
         "  bridge <space> <reg hex> [value hex]        the YT8531SH\r\n"
         "  rgmii [last | clk pin|pll | lines | rx]   MCU-bridge link: the timing in use (last),\r\n"
         "                       or measure it again;\r\n"
         "                       the MAC's 125 MHz from the bridge or the MCU; each TX\r\n"
         "                       data line; frames of every length through a loopback\r\n"
         "  rgmii speed auto|100|1000   the data path's top speed (traffic tests)\r\n"
         "  rs [rs0 rs1]         the module's rate select pins (0 0 by default)\r\n"
         "  pwr [on|off|cycle]   SFP cage power switch (U4 TPS2553) & fault status\r\n"
         "  bootloader           restart into the chip's ROM loader, to flash over USB\r\n"
        "  rgb <led> <r> <g> <b>  manual RGB override (0-4, left to right; 0-255 each)\r\n"
         "  led [bright <0-255> | boot [name|0-6] | demo [name] | auto | off]\r\n"
         "  caps                 show detected SFP chipset & capability bitmasks\r\n"
         "  aqr info|ldpc|tdr|next|xtalk|psd|lb|bert  AQR113C L1 cable-lab diagnostics\r\n"
         "  peer caps|bert|sweep  command a headless remote nuts over 0x88B5\r\n"
         "  llmdump              deep capture of every supported metric -> AI prompt\r\n"
         "  prompt               re-print the AI prompt from the latest run\r\n"
         "  tui                  launch full-screen VT100 interactive menu (Ctrl-] to exit)\r\n");
}

/* ---- debug: buses and registers, for bring-up ------------------------------ */

static bool hexnum(const char* s, uint32_t* v) {
    uint32_t x = 0;
    if(s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    if(!*s) return false;
    for(int i = 0; s[i]; i++) {
        char c = s[i];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if(d < 0 || i >= 8) return false;
        x = x * 16u + (uint32_t)d;
    }
    *v = x;
    return true;
}

static void dbg_i2c(char** arg, int n) {
    uint32_t addr, reg, cnt = 16, b;
    if(n == 1 && eq(arg[0], "scan")) {
        outs("I2C:");
        for(uint8_t a = 0x08; a < 0x78; a++)
            if(hal_i2c_probe(a)) outf(" %02X", a);
        outs("\r\n");
        return;
    }
    if(n >= 4 && n <= 11 && eq(arg[0], "w") && hexnum(arg[1], &addr) && hexnum(arg[2], &reg) && addr < 0x80) {
        uint8_t buf[9];
        buf[0] = (uint8_t)reg;
        for(int i = 3; i < n; i++) {
            if(!hexnum(arg[i], &b) || b > 0xFF) goto usage;
            buf[i - 2] = (uint8_t)b;
        }
        outs(hal_i2c_write((uint8_t)addr, buf, (size_t)(n - 2)) ? "written\r\n" : "no answer\r\n");
        return;
    }
    if((n == 2 || n == 3) && hexnum(arg[0], &addr) && hexnum(arg[1], &reg) && addr < 0x80 && reg < 0x100 &&
       (n == 2 || (num(arg[2], &cnt) && cnt >= 1 && cnt <= 128))) {
        for(uint32_t off = 0; off < cnt; off += 16) {
            uint8_t a = (uint8_t)(reg + off), buf[16];
            size_t k = cnt - off < 16 ? cnt - off : 16;
            if(!hal_i2c_read((uint8_t)addr, &a, 1, buf, k)) {
                outs("no answer\r\n");
                return;
            }
            outf("%02X:", a);
            for(size_t i = 0; i < k; i++) outf(" %02X", buf[i]);
            outs("\r\n");
        }
        return;
    }
usage:
    outs("i2c scan | i2c <addr> <reg> [count] | i2c w <addr> <reg> <byte>... (hex)\r\n");
}

static void dbg_mdio(char** arg, int n) {
    static const struct {
        const char* name;
        SfpMdio mode;
    } modes[] = {{"rb", SfpMdioRollball}, {"c45", SfpMdioC45}, {"c22", SfpMdioC22}};
    uint32_t dev, reg, val;
    SfpMdio mode = SfpMdioNone;
    for(size_t i = 0; n >= 1 && i < sizeof(modes) / sizeof(modes[0]); i++)
        if(eq(arg[0], modes[i].name)) mode = modes[i].mode;
    if(mode == SfpMdioNone || (n != 3 && n != 4) || !num(arg[1], &dev) || dev > 31 || !hexnum(arg[2], &reg) ||
       reg > 0xFFFF || (n == 4 && (!hexnum(arg[3], &val) || val > 0xFFFF))) {
        outs("mdio rb|c45|c22 <devad> <reg> [value] (devad decimal, reg and value hex)\r\n");
        return;
    }
    if(mode == SfpMdioRollball) sfp_rollball_unlock();
    if(n == 4) {
        if(sfp_mdio_write(mode, (uint8_t)dev, (uint16_t)reg, (uint16_t)val))
            outs("written\r\n");
        else if(mode == SfpMdioRollball)
            outf("no answer (RollBall status %02X)\r\n", sfp_rollball_status());
        else
            outs("no answer\r\n");
        return;
    }
    uint16_t v;
    if(sfp_mdio_read(mode, (uint8_t)dev, (uint16_t)reg, &v))
        outf("%lu.%04lX = %04X\r\n", (unsigned long)dev, (unsigned long)reg, v);
    else if(mode == SfpMdioRollball)
        outf("no answer (RollBall status %02X)\r\n", sfp_rollball_status());
    else
        outs("no answer\r\n");
}

/* the MAC's receive error counters between two readings */
static void out_rx_errors(const HalMacStats* a, const HalMacStats* b) {
    static const char* const kinds[] = {"CRC", "RX_ER", "overflow", "length", "other"};
    outf("ring errors %lu", (unsigned long)(b->rx_err - a->rx_err));
    for(int k = 0; k < 5; k++)
        if(b->rx_kind[k] != a->rx_kind[k]) outf(" %s %lu", kinds[k], (unsigned long)(b->rx_kind[k] - a->rx_kind[k]));
    outf(", missed %lu", (unsigned long)(b->rx_missed - a->rx_missed));
}

/* frames out and back through the bridge's loopback at the settings in use */
static void rgmii_rx(uint16_t len) {
    HalMacStats s0, s1;
    if(!bridge_loopback(true, 1000)) {
        outs("The bridge did not go into loopback.\r\n");
        return;
    }
    hal_mac_stats(&s0);
    uint8_t got = rgmii_loop_count(RGMII_PATTERN_MIX, len, RGMII_LOOP_FRAMES);
    hal_mac_stats(&s1);
    bridge_loopback(false, 1000);
    outf("Loop %4u B: %u/%u, CRC %lu, ", len, got, RGMII_LOOP_FRAMES, (unsigned long)(s1.rx_bad - s0.rx_bad));
    out_rx_errors(&s0, &s1);
    outs("\r\n");
}

/* frames of every length out through the bridge's loopback and back, under three DMA
 * settings; what came back damaged is compared bit by bit with what was sent */
static void dbg_rgmii_rx(void) {
    static const struct {
        const char* name;
        bool burst32, sf;
    } cfg[] = {{"burst 1", false, false}, {"burst 32", true, false}, {"burst 32 SF", true, true}};
    static const struct {
        const char* name;
        uint16_t pattern;
    } pat[] = {{"none", 0x00}, {"D0", 0x01}, {"D1", 0x02}, {"D2", 0x04}, {"D3", 0x08}, {"all", 0x0F}};
    RgmiiLoop r;
    uint32_t flips[8] = {0};
    uint16_t lo = 0xFFFF, hi = 0xFFFF;
    int best = 0;
    unsigned best_ok = 0;
    const RgmiiCal* c = &inst.rgmii;
    if(!bridge_loopback(true, 1000)) {
        outs("The bridge did not go into loopback.\r\n");
        return;
    }
    /* the transmit side first: the loopback rows mean little if it is not clean */
    outf("MCU rev %08lX. TX at %s%u, bridge step %u (%s): %u bad of 32\r\n", (unsigned long)hal_chip_id(),
         c->invert ? "/clk d" : "clk d", c->step, c->tx_delay, c->tx_ok ? "calibrated" : "no clean setting found",
         rgmii_tx_pattern(RGMII_PATTERN_MIX, 32));
    hal_mac_rx_keep_errors(true);
    outf("RX through the bridge's loopback, intact of %u:\r\n DMA         ", RGMII_LOOP_FRAMES);
    for(int l = 0; l < RGMII_LOOP_LENS; l++) outf(" %4u", rgmii_loop_lens[l]);
    outs("\r\n");
    for(int c = 0; c < 3; c++) {
        unsigned ok = 0, dam = 0, lost = 0;
        hal_mac_dma(cfg[c].burst32, cfg[c].sf);
        rgmii_loop_sweep(&r, RGMII_PATTERN_MIX);
        outf(" %-11s", cfg[c].name);
        for(int l = 0; l < RGMII_LOOP_LENS; l++) {
            outf(" %4u", r.ok[l]);
            ok += r.ok[l];
            dam += r.damaged[l];
            lost += r.lost[l];
        }
        outf("\r\n   damaged %u (shorter by 1-3 B %u, 4-15 %u, 16-255 %u, more %u), lost %u;\r\n   ", dam,
             r.short_by[0], r.short_by[1], r.short_by[2], r.short_by[3], lost);
        out_rx_errors(&r.before, &r.after);
        outs("\r\n");
        for(int b = 0; b < 8; b++) flips[b] += r.flips[b];
        if(r.first_lo != 0xFFFF && (lo == 0xFFFF || r.first_lo < lo)) lo = r.first_lo;
        if(r.first_hi != 0xFFFF && (hi == 0xFFFF || r.first_hi > hi)) hi = r.first_hi;
        if(ok > best_ok) {
            best_ok = ok;
            best = c;
        }
    }
    hal_mac_dma(cfg[best].burst32, cfg[best].sf);
    outf(" now using %s\r\n", cfg[best].name);
    /* the same at 100 Mbit/s: a 25 MHz clock, ten times the timing margin */
    if(bridge_loopback(true, 100)) {
        hal_mac_set_speed(100, true);
        rgmii_loop_sweep(&r, RGMII_PATTERN_MIX);
        outf(" %-11s", "100 Mbit/s");
        for(int l = 0; l < RGMII_LOOP_LENS; l++) outf(" %4u", r.ok[l]);
        outs("\r\n");
        hal_mac_set_speed(1000, true);
        bridge_loopback(true, 1000);
    } else {
        outs(" 100 Mbit/s: the bridge did not loop\r\n");
    }
    outs(" wrong bits b0..b7 (b0-3 RXD0-3 rising edge, b4-7 falling):\r\n ");
    for(int b = 0; b < 8; b++) outf(" %lu", (unsigned long)flips[b]);
    if(lo != 0xFFFF) outf("\r\n first wrong byte at offset %u..%u", lo, hi);
    outf("\r\n 1514 B by payload, intact of %u:", RGMII_LOOP_FRAMES);
    for(size_t i = 0; i < sizeof(pat) / sizeof(pat[0]); i++)
        outf(" %s %u", pat[i].name, rgmii_loop_count(pat[i].pattern, 1514, RGMII_LOOP_FRAMES));
    outs("\r\n");
    hal_mac_rx_keep_errors(false);
    bridge_loopback(false, 1000);
}

static void dbg_rgmii(char** arg, int n) {
    if(!inst.bridge_ok || !inst.mac_ok) {
        outs("The bridge or the MAC is not up: see selftest.\r\n");
        return;
    }
    if(n == 1 && eq(arg[0], "lines")) {
        static const struct {
            const char* name;
            uint16_t pattern;
        } pat[] = {{"none", 0x00}, {"D0", 0x01}, {"D1", 0x02}, {"D2", 0x04}, {"D3", 0x08},
                   {"all", 0x0F}, {"mixed", RGMII_PATTERN_MIX}};
        const RgmiiCal* c = &inst.rgmii;
        if(!bridge_loopback(true, 1000)) {
            outs("The bridge did not go into loopback.\r\n");
            return;
        }
        outf("TX at %s%u, bridge step %u, bad of 32:\r\n", c->invert ? "/clk d" : "clk d", c->step, c->tx_delay);
        for(size_t i = 0; i < sizeof(pat) / sizeof(pat[0]); i++)
            outf(" %s %u%s", pat[i].name, rgmii_tx_pattern(pat[i].pattern, 32), i == 4 ? "\r\n" : "");
        outs("\r\n");
        bridge_loopback(false, 1000);
        return;
    }
    if(n == 1 && eq(arg[0], "last")) {
        char t[640];
        rgmii_text(&inst.rgmii, t, sizeof(t));
        out_text(t, strlen(t));
        outf("Try %u, data path %uM\r\n", inst.cal_tries, inst.data_mbps);
        return;
    }
    if(n == 1 && eq(arg[0], "rx")) {
        dbg_rgmii_rx();
        return;
    }
    if(n == 2 && eq(arg[0], "speed") && (eq(arg[1], "auto") || eq(arg[1], "100") || eq(arg[1], "1000"))) {
        inst.data_force = eq(arg[1], "auto") ? 0 : eq(arg[1], "100") ? 100 : 1000;
        inst_data_path();
        inst.adv_valid = false; /* the next traffic test negotiates again */
        outf("Data path: %uM%s\r\n", inst.data_mbps, inst.data_force ? " (set)" : " (from the check)");
        return;
    }
    if(n == 2 && eq(arg[0], "clk") && (eq(arg[1], "pin") || eq(arg[1], "pll"))) {
        if(!hal_mac_clock(eq(arg[1], "pll"))) {
            outs("The MAC did not start on that clock.\r\n");
            return;
        }
    } else if(n) {
        outs("rgmii [last | clk pin|pll | lines | rx | speed auto|100|1000]\r\n");
        return;
    }
    outf("MAC 125 MHz: %s\r\n", hal_mac_clock_internal() ? "MCU PLL" : "bridge CLK125 pin");
    char t[640];
    rgmii_calibrate(&inst.rgmii);
    inst_data_path();
    rgmii_text(&inst.rgmii, t, sizeof(t));
    out_text(t, strlen(t) - (strlen(t) && t[strlen(t) - 1] == '\n'));
    outf("Data path: %uM%s\r\n", inst.data_mbps, inst.data_force ? " (set)" : "");
    rgmii_rx(64);
    rgmii_rx(1514);
}

static void dbg_bridge(char** arg, int n) {
    static const char* const names[4] = {"UTP", "SDS", "EXT", "SDS EXT"};
    uint32_t sp, reg, val;
    uint16_t v;
    if((n != 2 && n != 3) || !num(arg[0], &sp) || sp > 3 || !hexnum(arg[1], &reg) || reg > 0xFFFF ||
       (sp < 2 && reg > 31) || (n == 3 && (!hexnum(arg[2], &val) || val > 0xFFFF))) {
        outs("bridge <space> <reg> [value]: space 0 UTP, 1 SDS (reg 0-1f),\r\n"
             " 2 EXT, 3 SDS EXT (reg 0-ffff); reg and value hex\r\n");
        return;
    }
    if(n == 3)
        outs(bridge_reg_write((uint8_t)sp, (uint16_t)reg, (uint16_t)val) ? "written\r\n" : "no answer\r\n");
    else if(bridge_reg_read((uint8_t)sp, (uint16_t)reg, &v))
        outf("%s %lX = %04X\r\n", names[sp], (unsigned long)reg, v);
    else
        outs("no answer\r\n");
}

static bool parse_pair(const char* s, uint8_t* p) {
    if(!s || s[1] != '\0') return false;
    char c = s[0];
    if(c >= 'a' && c <= 'd') { *p = (uint8_t)(c - 'a'); return true; }
    if(c >= 'A' && c <= 'D') { *p = (uint8_t)(c - 'A'); return true; }
    return false;
}

static bool parse_aqr_rate(const char* s, AqrDiagRate* r) {
    if(eq(s, "auto")) { *r = AqrRateAuto; return true; }
    if(eq(s, "100m")) { *r = AqrRate100M; return true; }
    if(eq(s, "1g"))   { *r = AqrRate1G; return true; }
    if(eq(s, "2.5g")) { *r = AqrRate2G5; return true; }
    if(eq(s, "5g"))   { *r = AqrRate5G; return true; }
    if(eq(s, "10g"))  { *r = AqrRate10G; return true; }
    return false;
}

static void dbg_aqr(char** arg, int n) {
    if(n < 1) {
        outs("aqr info | ldpc [s] | tdr | next <a-d> <a-d> | xtalk | psd [on|off]\r\n"
             "aqr lb <off|net-deep|net-shallow|sys-local|sys-net> [1g|10g|auto]\r\n"
             "aqr bert <1g|10g> [s]\r\n");
        return;
    }
    if(hal_sfp_present()) (void)inst_module_open("AQR", false); /* it may be asleep: its registers do not answer then */
    inst.idle_since_ms = hal_ms(); /* awake for the next command, too */
    if(!inst.phy_ok || inst.phy.kind != NutsPhyAqr) {
        outs("No AQR113C PHY detected (insert an AQR113C SFP+ module).\r\n");
        return;
    }
    if(eq(arg[0], "info")) {
        AqrFwInfo info;
        if(!aqr_fw_info(&inst.phy, &info)) { outs("aqr info failed\r\n"); return; }
        outf("AQR113C ID=%08lX FW=%u.%u (build 0x%04X)\r\n", (unsigned long)inst.phy.id,
             info.fw_id >> 8, info.fw_id & 0xFFu, info.fw_build);
        if(info.ver_str[0]) outf("DRAM FW: %s\r\n", info.ver_str);
        if(info.die_temp_valid) {
            int t = info.die_temp_x10;
            outf("Die temp: %s%d.%d C\r\n", t < 0 ? "-" : "", (t < 0 ? -t : t) / 10,
                 (t < 0 ? -t : t) % 10);
        }
        return;
    }
    if(eq(arg[0], "ldpc")) {
        uint32_t secs = 2;
        if(n >= 2 && (!num(arg[1], &secs) || secs < 1 || secs > 60)) {
            outs("Usage: aqr ldpc [1-60]\r\n");
            return;
        }
        NutsPhyStatus ps;
        uint32_t t0 = hal_ms();
        bool up;
        while(!(up = nuts_phy_status(&inst.phy, &ps) && ps.link) && hal_ms() - t0 < 15000u)
            if(!inst_sleep(200)) break; /* just woken, it links again */
        if(!up || ps.speed < 2500u) {
            outs("LDPC needs a link at 2.5G or more.\r\n");
            return;
        }
        AqrLdpcStats st;
        if(!aqr_ldpc_sample(&inst.phy, (uint16_t)secs, &st)) { outs("LDPC read failed\r\n"); return; }
        outf("LDPC (%u ms): good=%lu uncorr=%lu crc8=%lu avg=%u.%03u >=2=%u.%u%%\r\n",
             st.window_ms, (unsigned long)st.good_frames, (unsigned long)st.uncorr,
             (unsigned long)st.crc8, st.avg_iter_x1000 / 1000u, st.avg_iter_x1000 % 1000u,
             st.iter2_pct_x10 / 10u, st.iter2_pct_x10 % 10u);
        outf("Iters 1-4: %lu %lu %lu %lu\r\n", (unsigned long)st.iter[0], (unsigned long)st.iter[1],
             (unsigned long)st.iter[2], (unsigned long)st.iter[3]);
        outf("Iters 5-8: %lu %lu %lu %lu\r\n", (unsigned long)st.iter[4], (unsigned long)st.iter[5],
             (unsigned long)st.iter[6], (unsigned long)st.iter[7]);
        return;
    }
    if(eq(arg[0], "tdr")) {
        NpTdr t;
        uint8_t nvp = settings()->cfg.nvp_pct ? settings()->cfg.nvp_pct : 66u;
        if(!aqr_tdr_wave(&inst.phy, nvp, &t)) {
            outf("Ext TDR failed: %s\r\n", t.msg);
            return;
        }
        static const char* const pn[4] = {"A(1,2)", "B(3,6)", "C(4,5)", "D(7,8)"};
        outf("AQR Ext TDR (%s):\r\n", t.msg);
        for(int i = 0; i < 4; i++) {
            /* the echo alone: a good far port looks like a short here */
            outf("  %s: %u.%um (echo %+d%%)\r\n", pn[i], t.pair[i].distance_dm / 10u,
                 t.pair[i].distance_dm % 10u, t.pair[i].amplitude);
        }
        return;
    }
    if(eq(arg[0], "next")) {
        uint8_t tx = 0, rx = 1;
        if(n != 3 || !parse_pair(arg[1], &tx) || !parse_pair(arg[2], &rx)) {
            outs("Usage: aqr next <a-d> <a-d>\r\n");
            return;
        }
        AqrToneSweep sw;
        if(!aqr_tone_next_sweep(&inst.phy, tx, rx, 10, 250, 30, &sw)) {
            outs("Tone sweep failed\r\n");
            return;
        }
        outf("NEXT TX=%c -> RX=%c:\r\n", 'A' + tx, 'A' + rx);
        for(uint8_t i = 0; i < sw.count; i++) {
            int p = sw.pts[i].dbm_x2;
            outf("  %3u MHz (bin %3u): %s%d.%d dBm\r\n", sw.pts[i].mhz, sw.pts[i].fbin,
                 p < 0 ? "-" : "+", (p < 0 ? -p : p) / 2, ((p < 0 ? -p : p) & 1) * 5);
        }
        return;
    }
    if(eq(arg[0], "xtalk")) {
        static const uint16_t mhz[3] = {10, 100, 250};
        NpXtalk xt;
        char t[200];
        if(!aqr_next_scan(&inst.phy, mhz, 3, &xt, NULL)) { outs("Crosstalk scan failed\r\n"); return; }
        out_text(t, suite_xtalk_text(&xt, t, sizeof(t)));
        return;
    }
    if(eq(arg[0], "psd")) {
        bool tx_on = (n >= 2 && eq(arg[1], "on"));
        AqrNoisePsd psd;
        if(!aqr_noise_psd(&inst.phy, tx_on, &psd, NULL, NULL)) { outs("Noise PSD failed\r\n"); return; }
        outf("Noise PSD (TX %s):\r\n", tx_on ? "ON" : "OFF");
        for(int i = 0; i < 4; i++) {
            int m = psd.mean_x10[i];
            outf("  Pair %c: min=%d max=%d mean=%s%d.%d rms=%u.%u (%u smp)\r\n", 'A' + i,
                 psd.min_val[i], psd.max_val[i], m < 0 ? "-" : "", (m < 0 ? -m : m) / 10,
                 (m < 0 ? -m : m) % 10, psd.rms_x10[i] / 10u, psd.rms_x10[i] % 10u, psd.samples[i]);
        }
        return;
    }
    if(eq(arg[0], "lb")) {
        AqrLoopback mode = AqrLbOff;
        AqrDiagRate rate = AqrRateAuto;
        if(n < 2) { outs("Usage: aqr lb <off|net-deep|net-shallow|sys-local|sys-net> [rate]\r\n"); return; }
        if(eq(arg[1], "off")) mode = AqrLbOff;
        else if(eq(arg[1], "net-deep")) mode = AqrLbNetDeep;
        else if(eq(arg[1], "net-shallow")) mode = AqrLbNetShallow;
        else if(eq(arg[1], "sys-local")) mode = AqrLbSysLocal;
        else if(eq(arg[1], "sys-net")) mode = AqrLbSysNet;
        else { outs("Unknown loopback mode\r\n"); return; }
        if(n >= 3 && !parse_aqr_rate(arg[2], &rate)) { outs("Unknown rate\r\n"); return; }
        uint16_t echo = 0;
        if(!aqr_loopback_set(&inst.phy, mode, rate, &echo)) { outs("Loopback set failed\r\n"); return; }
        outf("Loopback %s (%s): 1E.C888=0x%04X\r\n", aqr_loopback_name(mode),
             aqr_diag_rate_name(rate), echo);
        return;
    }
    if(eq(arg[0], "bert")) {
        AqrDiagRate rate = AqrRate10G;
        uint32_t secs = 2;
        if(n < 2 || !parse_aqr_rate(arg[1], &rate) ||
           (n >= 3 && (!num(arg[2], &secs) || secs < 1 || secs > 60))) {
            outs("Usage: aqr bert <1g|10g|2.5g|5g> [1-60]\r\n");
            return;
        }
        AqrBertStats st;
        if(!aqr_pktgen_burst(&inst.phy, rate, 100u, secs * 1000u, &st, NULL)) { outs("BERT burst failed\r\n"); return; }
        outf("BERT %s (%lu ms, echo 0x%04X):\r\n", aqr_diag_rate_name(rate),
             (unsigned long)st.duration_ms, st.active_echo);
        outf("  10G TX=%lu err=%lu | RX=%lu err=%lu\r\n", (unsigned long)st.tx_good,
             (unsigned long)st.tx_err, (unsigned long)st.rx_good, (unsigned long)st.rx_err);
        outf("  1G GbE=%lu err=%lu | PktChk good=%lu fcs_err=%lu\r\n",
             (unsigned long)st.gbe_good, (unsigned long)st.gbe_err,
             (unsigned long)st.fcs_good, (unsigned long)st.fcs_err);
        return;
    }
    outs("Unknown aqr subcommand. Type 'aqr'.\r\n");
}

/* Discover a Nuts remote peer on the <=1G bridge link for console `peer` commands,
 * automatically stepping down from multi-gig to 1G SGMII if needed. */
static bool peer_discover(uint8_t peer_mac[6], uint32_t* session_out, RflHdr* here_out) {
    static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    if(!inst.bridge_ok || !inst.mac_ok) { outs("Bridge/MAC not ready.\r\n"); return false; }
    if(!inst.module || !inst.serdes_up || !bridge_link(NULL, NULL)) {
        if(!inst_service_link_at("Peer", NP_SPD_UPTO_1G)) return false;
    }
    uint8_t tx[RFL_MIN];
    uint32_t session = hal_random();
    if(!session) session = 1;
    for(int attempt = 0; attempt < 10; attempt++) {
        (void)rfl_build(tx, sizeof(tx), bcast, inst.mac, RflHello, session, 0);
        (void)hal_mac_tx(tx, RFL_MIN);
        uint32_t tw = hal_ms();
        while(hal_ms() - tw < 250u) {
            size_t n = hal_mac_rx(inst.us.rx, US_FRAME_MAX);
            RflHdr h;
            if(n && rfl_parse(inst.us.rx, n, &h) && h.kind == RflHere && h.session == session) {
                memcpy(peer_mac, inst.us.rx + 6, 6);
                if(session_out) *session_out = session;
                if(here_out) *here_out = h;
                return true;
            }
            hal_delay_ms(5);
        }
    }
    outs("No remote nuts answered on 0x88B5.\r\n");
    return false;
}

static void dbg_peer(char** arg, int n) {
    if(n < 1) {
        outs("peer caps | peer bert [2.5g|5g|10g|auto] [s] | peer sweep <tx a-d> <rx a-d> <fext a-d>\r\n");
        return;
    }
    uint8_t pmac[6];
    uint32_t sess = 0;
    RflHdr here;
    if(!peer_discover(pmac, &sess, &here)) return;

    if(eq(arg[0], "caps")) {
        RflCmdPayload cmd;
        memset(&cmd, 0, sizeof(cmd));
        cmd.op = RflOpCaps;
        RflAckPayload ack;
        outf("Peer %02X:%02X:%02X:%02X:%02X:%02X  ctrl=v%u  caps=0x%08lX  spd=0x%04X\r\n",
             pmac[0], pmac[1], pmac[2], pmac[3], pmac[4], pmac[5], here.peer_ctrl_ver,
             (unsigned long)here.peer_caps, here.peer_speeds);
        if(peer_ctrl_send_cmd(pmac, sess, 1u, &cmd, &ack) && ack.status == RflAckOk) {
            int t = (int16_t)ack.aux16;
            outf("Live ACK: link=%uM  die=%s%d.%d C  caps=0x%08lX\r\n", ack.link_mbps,
                 t < 0 ? "-" : "", (t < 0 ? -t : t) / 10, (t < 0 ? -t : t) % 10,
                 (unsigned long)ack.caps);
        }
        return;
    }
    if(eq(arg[0], "bert")) {
        AqrDiagRate rate = AqrRateAuto;
        uint16_t smask = (uint16_t)NP_SPD_ALL;
        uint32_t secs = 2;
        if(n >= 2) {
            if(!parse_aqr_rate(arg[1], &rate)) { outs("Rate: auto|2.5g|5g|10g\r\n"); return; }
            if(rate == AqrRate10G) smask = (uint16_t)NP_SPD_10000;
            else if(rate == AqrRate5G) smask = (uint16_t)NP_SPD_5000;
            else if(rate == AqrRate2G5) smask = (uint16_t)NP_SPD_2500;
            else if(rate != AqrRateAuto) { outs("Rate: auto|2.5g|5g|10g\r\n"); return; }
        }
        if(n >= 3 && (!num(arg[2], &secs) || secs < 1 || secs > 30)) {
            outs("Duration: 1-30 s\r\n");
            return;
        }
        NpBert b;
        AqrLdpcStats l;
        bool no_1g = inst.no_1g;
        if(!peer_ctrl_run_bert(pmac, sess, 1u, smask, (uint16_t)secs, &b, &l, NULL)) {
            outs("2-board BERT failed.\r\n");
            return;
        }
        if(inst_service_link_back("Peer", no_1g) && peer_discover(pmac, &sess, &here))
            (void)peer_ctrl_bert_far(pmac, sess, 1u, &b);
        outf("2-Board BERT %s (%lu ms): out=%lu bad=%lu | back=%lu bad=%lu | LDPC broken=%lu avg=%u%s\r\n",
             nuts_phy_speed_name(b.mbps), (unsigned long)b.ms, (unsigned long)b.sent, (unsigned long)b.bad_out,
             (unsigned long)b.sent_back, (unsigned long)b.bad_back, (unsigned long)b.ldpc_uncorr,
             b.ldpc_avg_x1000, b.far_ok ? "" : " (no counts from the far end)");
        return;
    }
    if(eq(arg[0], "sweep")) {
        uint8_t txp = 0, rxp = 0, fxp = 1;
        if(n != 4 || !parse_pair(arg[1], &txp) || !parse_pair(arg[2], &rxp) || !parse_pair(arg[3], &fxp)) {
            outs("Usage: peer sweep <tx a-d> <rx a-d> <fext a-d>\r\n");
            return;
        }
        PeerDualSweep sw;
        if(!peer_ctrl_run_il_fext(pmac, sess, 1u, txp, rxp, fxp, 10, 30, 9, 1000, &sw)) {
            outs("2-board IL/FEXT sweep failed.\r\n");
            return;
        }
        outf("2-Board RF Sweep (Peer TX %c -> Local RX %c / FEXT %c):\r\n",
             'A' + txp, 'A' + rxp, 'A' + fxp);
        for(uint8_t i = 0; i < sw.count; i++) {
            const PeerDualPoint* q = &sw.pts[i];
            int t = q->thru_dbm_x2, fx = q->fext_dbm_x2, el = q->elfext_db_x2;
            outf("  %3u MHz: IL=%s%d.%d dBm  FEXT=%s%d.%d dBm  ELFEXT=%s%d.%d dB\r\n", q->mhz,
                 t < 0 ? "-" : "+", (t < 0 ? -t : t) / 2, ((t < 0 ? -t : t) & 1) * 5,
                 fx < 0 ? "-" : "+", (fx < 0 ? -fx : fx) / 2, ((fx < 0 ? -fx : fx) & 1) * 5,
                 el < 0 ? "-" : "+", (el < 0 ? -el : el) / 2, ((el < 0 ? -el : el) & 1) * 5);
        }
        return;
    }
    outs("Unknown peer subcommand. Type 'peer'.\r\n");
}

/* ---- commands ----------------------------------------------------------- */

static bool start(uint8_t task) {
    NpStart st;
    memset(&st, 0, sizeof(st));
    st.task = task;
    st.cfg = settings()->cfg;
    settings_touch(); /* the command's arguments may have changed them */
    con.shown = 0;
    con.shown_crc = 0;
    con.started = true;
    inst_start(&st);
    return true;
}

/* "ber [speed] [seconds]", either order */
static bool speed_time(char** arg, int n) {
    for(int i = 0; i < n; i++) {
        uint32_t v;
        bool found = false;
        if(num(arg[i], &v) && v >= 1 && v <= 3600) {
            settings()->cfg.ber_seconds = (uint16_t)v;
            continue;
        }
        for(size_t k = 0; k < sizeof(speeds) / sizeof(speeds[0]); k++) {
            if(eq(arg[i], speeds[k].name)) {
                settings()->cfg.ber_speeds = speeds[k].mask;
                found = true;
            }
        }
        if(!found) {
            outf("'%s'? Speed: auto 10M 100M 1G 2.5G 5G 10G; time: 1-3600 s\r\n", arg[i]);
            return false;
        }
    }
    return true;
}

static bool ip_args(char** arg, int n) {
    if(n == 0) return true;
    if(eq(arg[0], "dhcp")) {
        settings()->cfg.static_ip = 0;
        return n == 1;
    }
    int prefix;
    uint8_t ip[4], gw[4], dns[4];
    if(!ipv4(arg[0], ip, &prefix) || prefix < 0 || n > 3 || (n > 1 && !ipv4(arg[1], gw, NULL)) ||
       (n > 2 && !ipv4(arg[2], dns, NULL))) {
        outs("Usage: ip dhcp, or ip a.b.c.d/n [gateway] [dns]\r\n");
        return false;
    }
    settings()->cfg.static_ip = 1;
    memcpy(settings()->cfg.ip, ip, 4);
    prefix_mask(prefix, settings()->cfg.mask);
    if(n > 1) memcpy(settings()->cfg.gw, gw, 4);
    if(n > 2) memcpy(settings()->cfg.dns, dns, 4);
    return true;
}

static void console_llm_emit(const char* s, size_t n, void* ctx) {
    (void)ctx;
    out(s, n);
}

/* Runs a command line. True if it started a test (the prompt comes when it ends). */
static bool command(char* s) {
    static const struct {
        const char* name;
        uint8_t task;
    } plain[] = {
        {"link", NpTaskLink},
        {"switch", NpTaskNeighbor},
        {"lldp", NpTaskNeighbor},
        {"dns", NpTaskDns},
        {"extip", NpTaskExtIp},
        {"watch", NpTaskWatch},
        {"sniffer", NpTaskSniffer},
        {"remote", NpTaskRemote},
        {"sfp", NpTaskSfp},
        {"selftest", NpTaskSelfTest},
        {"bringup", NpTaskBringup},
    };
    char* tok[12];
    int n = 0;
    while(*s && n < 12) {
        while(*s == ' ') s++;
        if(!*s) break;
        tok[n++] = s;
        while(*s && *s != ' ') s++;
        if(*s) *s++ = 0;
    }
    if(n == 0) return false;
    const char* cmd = tok[0];
    char** arg = tok + 1;
    int na = n - 1;
    uint32_t v;

    for(size_t i = 0; i < sizeof(plain) / sizeof(plain[0]); i++)
        if(eq(cmd, plain[i].name)) return start(plain[i].task);
    if(eq(cmd, "ber") || eq(cmd, "loss")) {
        if(!speed_time(arg, na)) return false;
        return start(eq(cmd, "ber") ? NpTaskBer : NpTaskLoss);
    }
    if(eq(cmd, "tdr")) {
        if(na) {
            if(!num(arg[0], &v) || v < 40 || v > 99) {
                outs("NVP: the cable's velocity factor in percent, 40-99 (typically 64-72)\r\n");
                return false;
            }
            settings()->cfg.nvp_pct = (uint8_t)v;
        }
        return start(NpTaskTdr);
    }
    if(eq(cmd, "blink")) {
        if(na) {
            if(!num(arg[0], &v) || v < 1000 || v > 60000) {
                outs("Time the link stays up and down: 1000-60000 ms\r\n");
                return false;
            }
            settings()->cfg.blink_ms = (uint16_t)v;
        }
        return start(NpTaskBlink);
    }
    if(eq(cmd, "vlan")) {
        if(na != 1 || (!eq(arg[0], "off") && (!num(arg[0], &v) || v > NP_VLAN_MAX))) {
            outs("Usage: vlan off, or vlan 1-4094: the tag of the network tests\r\n");
            return false;
        }
        settings()->cfg.vlan = eq(arg[0], "off") ? 0 : (uint16_t)v;
        settings_touch();
        return false;
    }
    if(eq(cmd, "ip")) return ip_args(arg, na) ? start(NpTaskIp) : false;
    if(eq(cmd, "ping")) {
        if(na) {
            static const uint8_t gw[4] = {0, 0, 0, 0}, dns[4] = {255, 255, 255, 255};
            uint8_t ip[4];
            if(eq(arg[0], "gw"))
                memcpy(settings()->cfg.ping_dst, gw, 4);
            else if(eq(arg[0], "dns"))
                memcpy(settings()->cfg.ping_dst, dns, 4);
            else if(ipv4(arg[0], ip, NULL))
                memcpy(settings()->cfg.ping_dst, ip, 4);
            else {
                outs("Usage: ping [gw | dns | a.b.c.d]\r\n");
                return false;
            }
        }
        return start(NpTaskPing);
    }
    if(eq(cmd, "i2c")) {
        dbg_i2c(arg, na);
    } else if(eq(cmd, "mdio")) {
        dbg_mdio(arg, na);
    } else if(eq(cmd, "bridge")) {
        dbg_bridge(arg, na);
    } else if(eq(cmd, "rgmii")) {
        dbg_rgmii(arg, na);
    } else if(eq(cmd, "rs")) {
        bool rs0, rs1;
        if(na == 2 && (eq(arg[0], "0") || eq(arg[0], "1")) && (eq(arg[1], "0") || eq(arg[1], "1")))
            hal_sfp_rate_select(eq(arg[0], "1"), eq(arg[1], "1"));
        else if(na)
            outs("rs <rs0 0|1> <rs1 0|1>\r\n");
        hal_sfp_rate_get(&rs0, &rs1);
        outf("SFP rate select: RS0 %d, RS1 %d (1: 10G rate, 0: reduced)\r\n", rs0, rs1);
    } else if(eq(cmd, "pwr")) {
        if(na == 1 && eq(arg[0], "off")) {
            inst.sfp_manual_off = true;
            inst.sfp_debounce = false;
            hal_sfp_power(false);
            inst_forget_module();
        } else if(na == 1 && eq(arg[0], "on")) {
            inst.sfp_manual_off = false;
            inst.sfp_debounce = false;
            hal_sfp_tx_disable(false);
            hal_sfp_power(true);
            inst.power_ms = hal_ms();
            inst.present = hal_sfp_present();
        } else if(na == 1 && eq(arg[0], "cycle")) {
            inst.sfp_manual_off = false;
            inst.sfp_debounce = false;
            hal_sfp_power(false);
            inst_forget_module();
            hal_delay_ms(200);
            hal_sfp_tx_disable(false);
            hal_sfp_power(true);
            inst.power_ms = hal_ms();
            inst.present = hal_sfp_present();
        } else if(na != 0) {
            outs("pwr [on|off|cycle]\r\n");
        }
        outf("SFP power: %s  present: %s  U4 FAULT: %s  LOS: %d\r\n",
             hal_sfp_powered() ? "ON" : "OFF", hal_sfp_present() ? "yes" : "no",
             hal_sfp_fault() ? "TRIPPED" : "ok", hal_sfp_los() ? 1 : 0);
    } else if(eq(cmd, "bootloader")) {
        outs("Entering the ROM boot loader. Flash with: wchisp flash nuts.bin\r\n"
             "Power-cycle to come back without flashing.\r\n");
        hal_delay_ms(20);
        hal_enter_bootloader();
    } else if(eq(cmd, "rgb")) {
        uint32_t v[4];
        bool ok = na == 4;
        for(int i = 0; ok && i < 4; i++) ok = num(arg[i], &v[i]) && v[i] <= (i ? 255u : HAL_RGB_N - 1u);
        if(ok) {
            leds_override(true);
            hal_rgb((uint8_t)v[0], (uint8_t)v[1], (uint8_t)v[2], (uint8_t)v[3]);
            outf("RGB %lu: %lu %lu %lu (manual; 'led auto' to resume)\r\n", (unsigned long)v[0],
                 (unsigned long)v[1], (unsigned long)v[2], (unsigned long)v[3]);
        } else {
            outf("rgb <led 0-%d> <r> <g> <b> (0-255)\r\n", HAL_RGB_N - 1);
        }
    } else if(eq(cmd, "led")) {
        uint32_t v;
        if(na == 0) {
            static const char* const mode_name[3] = {"boot", "auto", "manual"};
            outf("LEDs: mode %s, brightness %u/255, boot %s\r\n", mode_name[leds_phase()],
                 hal_rgb_get_brightness(), leds_boot_anim_name(leds_get_boot_anim()));
        } else if(na == 2 && eq(arg[0], "bright") && num(arg[1], &v) && v <= 255u) {
            hal_rgb_brightness((uint8_t)v);
            leds_save_prefs();
            outf("LED brightness: %u/255\r\n", (unsigned)v);
        } else if(eq(arg[0], "boot")) {
            if(na == 1) {
                outf("Boot animation: %s (options:", leds_boot_anim_name(leds_get_boot_anim()));
                for(uint8_t i = 0; i < NpBootCount; i++) outf(" %u=%s", i, leds_boot_anim_name(i));
                outs(")\r\n");
            } else {
                uint8_t found = 0xFFu;
                if(num(arg[1], &v) && v < NpBootCount) {
                    found = (uint8_t)v;
                } else {
                    for(uint8_t i = 0; i < NpBootCount; i++) {
                        const char* nm = leds_boot_anim_name(i);
                        size_t k = 0;
                        while(nm[k] && arg[1][k] &&
                              ((nm[k] | 0x20) == (arg[1][k] | 0x20)))
                            k++;
                        if(!nm[k] && !arg[1][k]) {
                            found = i;
                            break;
                        }
                    }
                }
                if(found < NpBootCount) {
                    leds_set_boot_anim(found, true);
                    leds_poll();
                    outf("LED boot animation: %s (saved & previewing)\r\n",
                         leds_boot_anim_name(found));
                } else {
                    outs("Unknown animation. Try: led boot\r\n");
                }
            }
        } else if(eq(arg[0], "demo")) {
            if(na == 2) {
                uint8_t found = 0xFFu;
                if(num(arg[1], &v) && v < NpBootCount) {
                    found = (uint8_t)v;
                } else {
                    for(uint8_t i = 0; i < NpBootCount; i++) {
                        const char* nm = leds_boot_anim_name(i);
                        size_t k = 0;
                        while(nm[k] && arg[1][k] && ((nm[k] | 0x20) == (arg[1][k] | 0x20))) k++;
                        if(!nm[k] && !arg[1][k]) {
                            found = i;
                            break;
                        }
                    }
                }
                if(found < NpBootCount) {
                    leds_preview_anim(found);
                    leds_poll();
                    outf("LED boot preview: %s\r\n", leds_boot_anim_name(found));
                } else {
                    outs("Unknown animation. Try: led boot\r\n");
                }
            } else {
                leds_start_boot();
                leds_poll();
                outs("LED boot animation started.\r\n");
            }
        } else if(na == 1 && eq(arg[0], "auto")) {
            leds_override(false);
            leds_poll();
            outs("LED status mode active.\r\n");
        } else if(na == 1 && eq(arg[0], "off")) {
            leds_override(true);
            uint8_t zero[HAL_RGB_N][3] = {{0}};
            hal_rgb_frame(zero);
            outs("LEDs off ('led auto' to resume).\r\n");
        } else {
            outs("led [bright <0-255> | boot [name|0-6] | demo [name] | auto | off]\r\n");
        }
    } else if(eq(cmd, "runall")) {
        return start(NpTaskRunAll);
    } else if(eq(cmd, "llmdump")) {
        return start(NpTaskLlmDump);
    } else if(eq(cmd, "prompt")) {
        if(!suite_emit_llm_prompt(console_llm_emit, NULL))
            outs("No test results yet (run 'llmdump' or 'runall' first).\r\n");
    } else if(eq(cmd, "caps")) {
        if(hal_sfp_present() && hal_sfp_powered() && !inst.module)
            (void)inst_module_open("Caps", false);
        NpCaps c;
        nuts_phy_fill_caps(&inst.sfp, &inst.phy, hal_sfp_present(), hal_sfp_powered(), inst.module,
                           inst.phy_ok, &c);
        char sp[40];
        nuts_phy_speeds_str(c.supported_speeds, sp, sizeof(sp));
        outf("Chip: %s (%s)  Speeds: %s\r\n", c.chipset[0] ? c.chipset : "-",
             c.part[0] ? c.part : "none", sp);
        outf("Caps: 0x%08lX  Tests: 0x%08lX  RunAll: 0x%08lX\r\n", (unsigned long)c.caps,
             (unsigned long)c.allowed_tests, (unsigned long)c.default_run_all);
    } else if(eq(cmd, "aqr")) {
        dbg_aqr(arg, na);
    } else if(eq(cmd, "peer")) {
        dbg_peer(arg, na);
    } else if(eq(cmd, "tui")) {
        tui_enter();
        return true; /* suppress CLI prompt while in TUI */
    } else if(eq(cmd, "show")) {
        show();
    } else if(eq(cmd, "ansi") && na == 1 && (eq(arg[0], "on") || eq(arg[0], "off"))) {
        con.ansi = eq(arg[0], "on");
    } else if(eq(cmd, "help") || eq(cmd, "?")) {
        help();
    } else if(!eq(cmd, "stop")) {
        outf("Unknown command '%s'. Type help.\r\n", cmd);
    }
    return false;
}

/* ---- input -------------------------------------------------------------- */

static void erase_line(void) {
    for(; con.len; con.len--) outs("\b \b");
}

static void enter(void) {
    char buf[CON_LINE + 1];
    outs("\r\n");
    con.line[con.len] = 0;
    memcpy(buf, con.line, (size_t)con.len + 1);
    if(con.len) memcpy(con.last, buf, (size_t)con.len + 1);
    con.len = 0;
    if(!command(buf)) prompt();
}

static void input(uint8_t b) {
    if(inst.task != NpTaskNone || inst.pending) {
        if(b == 0x03 || b == 'q' || b == 'Q') inst_stop(); /* Ctrl-C */
        return;
    }
    if(con.esc == 1) {
        con.esc = b == '[' ? 2 : 0;
        return;
    }
    if(con.esc == 2) {
        if(b < 0x40 || b > 0x7E) return; /* parameters of the sequence */
        con.esc = 0;
        if(b == 'A' && con.last[0]) { /* Up: the last command again */
            erase_line();
            con.len = (uint8_t)strlen(con.last);
            memcpy(con.line, con.last, con.len);
            out(con.line, con.len);
        }
        return;
    }
    bool after_cr = con.cr;
    con.cr = b == '\r';
    switch(b) {
    case 0x1B:
        con.esc = 1;
        break;
    case '\r':
        enter();
        break;
    case '\n':
        if(!after_cr) enter();
        break;
    case 0x03: /* Ctrl-C: drop the line */
        outs("^C\r\n");
        con.len = 0;
        prompt();
        break;
    case 0x08:
    case 0x7F:
        if(con.len) {
            con.len--;
            outs("\b \b");
        }
        break;
    case 0x15: /* Ctrl-U */
        erase_line();
        break;
    default:
        if(b >= 0x20 && b < 0x7F && con.len < CON_LINE) {
            con.line[con.len++] = (char)b;
            out((const char*)&b, 1);
        }
        break;
    }
}

/* ---- the console's side of the instrument ------------------------------- */

void console_reset(void) {
    memset(&con, 0, sizeof(con));
    tui_reset();
    con.ansi = true;
}

bool console_on(void) {
    return con.on;
}

bool console_on_host(HalHost h) {
    return con.on && con.host == h;
}

static void open_terminal(HalHost from, bool menus) {
    con.on = true;
    con.host = from;
    con.len = 0;
    con.esc = 0;
    con.cr = false;
    con.started = false;
    inst.host[from - 1].framed = false;
    inst_host_spoke();
    if(menus) {
        tui_enter();
        return;
    }
    outs("\r\nnuts " NUTS_FW_VERSION ". Type help, or tui for the menus.\r\n");
    if(inst.task == NpTaskNone && !inst.pending) prompt();
}

void console_poll(void) {
    bool open = hal_host_attached();
    if(open != con.port_open) {
        con.port_open = open;
        con.port_ms = hal_ms();
        if(!open) {
            inst.host[HalHostUsb - 1].framed = false;
            if(console_on_host(HalHostUsb)) { /* the terminal was closed: fresh for the next */
                tui_reset();
                con.on = false;
                inst.host_ms = hal_ms();
            }
        }
    }
    /* a terminal says nothing by itself; a program would have by now */
    if(open && !console_on_host(HalHostUsb) && !inst.host[HalHostUsb - 1].framed &&
       hal_ms() - con.port_ms >= 500u) {
        if(con.on) tui_reset();
        open_terminal(HalHostUsb, true);
    }
    if(tui_active() && !tui_poll()) prompt();
}

bool console_take(HalHost from, uint8_t b) {
    if(b == 0xC0) { /* SLIP END: a program speaking the wire protocol */
        if(console_on_host(from)) {
            tui_reset();
            con.on = false;
        }
        return false;
    }
    if(con.on && con.host != from) { /* one terminal at a time, and USB comes first */
        if(from != HalHostUsb) return false;
        tui_reset();
        con.on = false;
    }
    if(!con.on) {
        /* the header's UART: with no app using it, the Flipper sends its own log there, which
         * looks like typing. Only Ctrl-] opens a terminal on it. */
        if(from != HalHostUsb && (b != 0x1D || con.port_open)) return false;
        const NpDecoder* d = &inst.host[from - 1].dec;
        bool text = b == '\r' || b == '\n' || b == 0x1D || (b >= 0x20 && b < 0x7F);
        if(!text || d->len || d->esc) return false;
        open_terminal(from, b != 0x1D); /* the key only woke us */
        return true;
    }
    inst_host_spoke();
    if(tui_active()) {
        if(b == '\n' && con.cr) {
            con.cr = false;
            return true;
        }
        con.cr = b == '\r';
        if(!tui_take(b)) prompt();
        return true;
    }
    if(b != 0x1D) input(b);
    return true;
}

static void report(const char* t, size_t len) {
    uint16_t crc = np_crc16((const uint8_t*)t, len) | 1u;
    if(crc == con.shown_crc) return; /* the same again: nothing to redraw */
    if(con.shown) {
        if(con.ansi)
            outf("\x1b[%uA\r\x1b[J", con.shown); /* back to the report's first line, clear below */
        else
            outs("\r\n");
    }
    con.shown = out_text(t, len);
    con.shown_crc = crc;
}

static void tdr(const NpTdr* t) {
    static const char* const pair[4] = {"1,2", "3,6", "4,5", "7,8"};
    static const char* const name[] = {"OK, terminated", "open", "short", "test failed", "unknown",
                                       "low impedance", "high impedance", "shorted to 1,2",
                                       "shorted to 3,6", "shorted to 4,5", "shorted to 7,8",
                                       "split with 1,2", "split with 3,6", "split with 4,5", "split with 7,8",
                                       "split with or shorted to 1,2", "split with or shorted to 3,6",
                                       "split with or shorted to 4,5", "split with or shorted to 7,8"};
    char b[380];
    int n;
    if(!t->valid) {
        n = snprintf(b, sizeof(b), "TDR\n%.28s\n", t->msg[0] ? t->msg : t->busy ? "Testing..." : "No result");
    } else {
        if(t->msg[0])
            n = snprintf(b, sizeof(b), "TDR (%.28s)\n", t->msg);
        else
            n = snprintf(b, sizeof(b), "TDR (NVP %u %%)\n", settings()->cfg.nvp_pct);
        for(int i = 0; i < 4 && n > 0 && (size_t)n < sizeof(b); i++) {
            const NpTdrPair* p = &t->pair[i];
            const char* s = p->status < sizeof(name) / sizeof(name[0]) ? name[p->status] : "?";
            if(p->status == NpTdrOk && p->distance_dm)
                n += snprintf(
                    b + n, sizeof(b) - (size_t)n, "Pair %s: %s, %u.%u m\n", pair[i], s,
                    p->distance_dm / 10u, p->distance_dm % 10u);
            else if(p->status != NpTdrOk && p->status != NpTdrFail && p->status != NpTdrUnknown) {
                char d[16];
                np_fmt_dist(d, sizeof(d), p->distance_dm, false);
                n += snprintf(b + n, sizeof(b) - (size_t)n, "Pair %s: %s at %s\n", pair[i], s, d);
            } else
                n += snprintf(b + n, sizeof(b) - (size_t)n, "Pair %s: %s\n", pair[i], s);
        }
    }
    if(n > 0) report(b, (size_t)n < sizeof(b) ? (size_t)n : sizeof(b) - 1);
}

void console_event(uint8_t type, const void* payload, size_t len) {
    static const char* const result[] = {"done", "pass", "fail", "stopped"};
    if(tui_active()) {
        tui_event(type, payload, len);
        return;
    }
    switch(type) {
    case NP_EVT_REPORT:
    case NP_EVT_TEXT:
        report(payload, len);
        break;
    case NP_EVT_TDR:
        if(len == sizeof(NpTdr)) tdr(payload);
        break;
    case NP_EVT_DONE:
        if(len == sizeof(NpDone)) {
            const NpDone* d = payload;
            if(d->task == NpTaskLlmDump && d->result != NpResultStopped) {
                outs("\r\n");
                (void)suite_emit_llm_prompt(console_llm_emit, NULL);
            }
            if(con.started) outf("[%s]\r\n", d->result < 4 ? result[d->result] : "?");
            con.started = false;
            con.shown = 0;
            con.shown_crc = 0;
            prompt();
        }
        break;
    default: /* HELLO: for programs */
        break;
    }
}
