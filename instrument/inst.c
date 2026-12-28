#include "inst.h"
#include "console.h"
#include "settings.h"
#include "suite.h"
#include "tui.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

Inst inst;

static uint8_t tx_frame[NP_MAX_ENCODED];

/* ---- protocol ----------------------------------------------------------- */

static void send_to(HalHost h, uint8_t type, const void* payload, size_t len) {
    if(console_on_host(h)) { /* a person at a terminal */
        console_event(type, payload, len);
        return;
    }
    /* a Flipper is always on the UART; the USB port may have a person who has not typed yet */
    if(h == HalHostUsb && !inst.host[1].framed) return;
    size_t n = np_encode(tx_frame, sizeof(tx_frame), type, payload, len);
    if(n) hal_host_write(h, tx_frame, n);
}

void inst_send_all(uint8_t type, const void* payload, size_t len) {
    send_to(HalHostFlipper, type, payload, len);
    send_to(HalHostUsb, type, payload, len);
}

void inst_send(uint8_t type, const void* payload, size_t len) {
    if(inst.owner == HalHostNone)
        inst_send_all(type, payload, len);
    else
        send_to(inst.owner, type, payload, len);
}

static void send_hello(void) {
    NpHello h;
    memset(&h, 0, sizeof(h));
    h.proto = NP_VERSION;
    strncpy(h.fw, NUTS_FW_VERSION, sizeof(h.fw) - 1);
    if(inst.from == HalHostNone)
        inst_send_all(NP_EVT_HELLO, &h, sizeof(h));
    else
        send_to(inst.from, NP_EVT_HELLO, &h, sizeof(h));
}

void inst_host_spoke(void) {
    /* someone is talking to us: a remote-peer run we started ourselves ends */
    inst.host_ms = hal_ms();
    if(inst.remote_auto) inst.stop = true;
}

void inst_start(const NpStart* st) {
    memcpy(&inst.next, st, sizeof(NpStart));
    inst.pending = true;
    inst.next_owner = inst.from;
    inst.remote_auto = false;
    inst.stop = true; /* ends the running test, if any */
}

void inst_stop(void) {
    /* somebody else's test is not this host's to stop (a Flipper sends STOP on every way out) */
    HalHost whose = inst.pending ? inst.next_owner : inst.owner;
    if(inst.from != HalHostNone && whose != HalHostNone && whose != inst.from) return;
    inst.stop = true;
    inst.pending = false;
}

static void handle_frame(uint8_t type, const uint8_t* payload, size_t len) {
    inst_host_spoke();
    switch(type) {
    case NP_CMD_HELLO:
        send_hello();
        break;
    case NP_CMD_STOP:
        inst_stop();
        break;
    case NP_CMD_START: {
        size_t min_len = offsetof(NpStart, cfg) + offsetof(NpConfig, run_all_mask);
        if(len < min_len) break;
        NpStart st;
        memset(&st, 0, sizeof(st));
        memcpy(&st, payload, len < sizeof(st) ? len : sizeof(st));
        inst_start(&st);
        break;
    }
    case NP_CMD_CAPS:
        suite_send_caps();
        break;
    case NP_CMD_PAGE:
        if(len >= 1) suite_send_page(payload[0]);
        break;
    case NP_CMD_GET_SETTINGS:
        send_to(inst.from, NP_EVT_SETTINGS, settings(), sizeof(NpSettings));
        break;
    case NP_CMD_SET_SETTINGS:
        if(len == sizeof(NpSettings)) {
            NpSettings ns;
            memcpy(&ns, payload, sizeof(ns));
            settings_set(&ns);
        }
        break;
    case NP_CMD_LED_CFG:
        if(len >= sizeof(NpLedCfg)) {
            NpLedCfg lc;
            memcpy(&lc, payload, sizeof(lc));
            if(lc.flags & NP_LED_FLAG_BRIGHT) {
                settings()->led_bright = lc.brightness;
                settings_touch();
            }
            if(lc.boot_anim < NpBootCount) {
                leds_set_boot_anim(lc.boot_anim, (lc.flags & NP_LED_FLAG_PREVIEW) != 0);
            } else if(lc.flags & NP_LED_FLAG_PREVIEW) {
                leds_start_boot();
            }
            leds_poll();
        }
        break;
    default:
        break;
    }
}

static void host_poll(HalHost h) {
    InstHost* st = &inst.host[h - 1];
    HalHost was = inst.from; /* a console command may poll from within itself */
    uint8_t buf[64];
    size_t n;
    while((n = hal_host_read(h, buf, sizeof(buf))) > 0) {
        uint32_t now = hal_ms();
        /* Half a frame, then a second of silence: its host went away part way (a
         * Flipper unplugged, line noise). Drop it, so that it cannot swallow what a
         * person types next. */
        if((st->dec.len || st->dec.esc) && now - st->rx_ms > 1000u) np_decoder_init(&st->dec);
        st->rx_ms = now;
        inst.from = h;
        for(size_t i = 0; i < n; i++) {
            uint8_t type;
            const uint8_t* payload;
            size_t len;
            if(console_take(h, buf[i])) continue; /* typed at a terminal */
            if(np_decode(&st->dec, buf[i], &type, &payload, &len)) {
                st->framed = true;
                handle_frame(type, payload, len);
            }
        }
        inst.from = was;
    }
}

bool inst_yield(void) {
    host_poll(HalHostFlipper);
    host_poll(HalHostUsb);
    console_poll();
    /* a program opened the USB serial port: a remote-peer run the board started itself ends */
    if(inst.remote_auto && hal_host_attached()) inst.stop = true;

    /* Safe hot-plug SFP power sequencing: keep U4 (TPS2553) OFF while the cage is empty
     * so inserting a high-capacitance 10G SFP+ module never slams onto a live 3.39 V rail.
     * On removal, cut power immediately; on insertion, debounce 150 ms for all 20 pins to
     * seat cleanly, then enable U4 so its built-in 3 ms soft-start ramps the module gently. */
    bool sfp_in = hal_sfp_present();
    if(!sfp_in) {
        inst.sfp_debounce = false;
        inst.sfp_manual_off = false;
        if(hal_sfp_powered()) hal_sfp_power(false);
        if(inst.present || inst.module) {
            inst_forget_module();
            suite_send_caps();
        }
    } else if(!hal_sfp_powered() && !inst.sfp_manual_off) {
        uint32_t now = hal_ms();
        if(!inst.sfp_debounce) {
            inst.sfp_debounce = true;
            inst.insert_ms = now;
        } else if(now - inst.insert_ms >= 150u) {
            inst.sfp_debounce = false;
            hal_sfp_tx_disable(false);
            hal_sfp_power(true);
            inst.present = true;
            inst.power_ms = hal_ms();
        }
    }

    leds_poll();
    return !inst.stop;
}

bool inst_sleep(uint32_t ms) {
    uint32_t t0 = hal_ms();
    while(inst_yield()) {
        if(hal_ms() - t0 >= ms) return true;
        hal_delay_ms(1);
    }
    return false;
}

/* ---- report ------------------------------------------------------------- */

void rep_reset(void) {
    inst.rep_len = 0;
    inst.rep[0] = 0;
}

static void rep_vadd(const char* fmt, va_list ap) {
    if(inst.rep_len >= NP_REPORT_MAX) return;
    int n = vsnprintf(inst.rep + inst.rep_len, NP_REPORT_MAX + 1 - inst.rep_len, fmt, ap);
    if(n < 0) return;
    inst.rep_len += (size_t)n;
    if(inst.rep_len > NP_REPORT_MAX) inst.rep_len = NP_REPORT_MAX;
}

void rep_add(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    rep_vadd(fmt, ap);
    va_end(ap);
}

void rep_say(const char* fmt, ...) {
    va_list ap;
    rep_reset();
    va_start(ap, fmt);
    rep_vadd(fmt, ap);
    va_end(ap);
    rep_send();
}

void rep_send(void) {
    inst_send(NP_EVT_REPORT, inst.rep, inst.rep_len);
}

void rep_send_text(void) {
    inst_send(NP_EVT_TEXT, inst.rep, inst.rep_len);
}

/* ---- network plumbing --------------------------------------------------- */

static bool drv_tx(void* ctx, const uint8_t* frame, size_t len) {
    (void)ctx;
    return hal_mac_tx(frame, len);
}
static size_t drv_rx(void* ctx, uint8_t* buf, size_t max) {
    (void)ctx;
    return hal_mac_rx(buf, max);
}
static uint32_t drv_now(void* ctx) {
    (void)ctx;
    return hal_ms();
}
static uint32_t drv_cycles(void* ctx) {
    (void)ctx;
    return hal_cycles();
}
static void drv_idle(void* ctx, uint32_t ms) {
    (void)ctx;
    hal_delay_ms(ms);
}
static bool drv_should_stop(void* ctx) {
    (void)ctx;
    return !inst_yield();
}
void inst_frame(const uint8_t* frame, size_t len) {
    if(len >= 12 && memcmp(frame + 6, inst.mac, 6) == 0) return; /* our own */
    if(port_login_frame(frame, len)) inst.port_login = true;
    PortFrame p = port_frame(frame, len, inst.us.vlan);
    bool tagged = len >= 14 && ((frame[12] == 0x81 && frame[13] == 0) || (frame[12] == 0x88 && frame[13] == 0xA8));
    if(tagged) inst.heard_tagged = true;
    else if(p == PortFrameOpen) inst.heard_untagged = true;
    if(p == PortFrameOpen) inst.port_open = true;
    else if(p == PortFrameStp) inst.port_stp = true;
    Neighbor n;
    if(!neighbor_parse_frame(frame, len, &n)) return;
    const Neighbor *lldp = &inst.heard[0], *cdp = &inst.heard[1];
    inst.heard[n.proto == NeighborProtoCdp] = n;
    inst.neighbor = lldp->proto ? *lldp : *cdp;
    if(lldp->proto && cdp->proto) neighbor_merge(&inst.neighbor, cdp);
    inst.neighbor_valid = true;
    inst.neighbor_ms = hal_ms();
}

static void drv_tap(void* ctx, const uint8_t* frame, size_t len) {
    (void)ctx;
    inst_frame(frame, len);
    if(inst.sniffing) talkers_feed(&inst.talkers, frame, len);
}

void inst_net_drain(uint16_t max_frames) {
    while(max_frames-- && us_poll(&inst.us)) {
    }
}

/* Whatever we knew about the network belongs to a link that is gone. */
static void forget_network(void) {
    if(inst.us.cfg.from_dhcp) inst.us.cfg.valid = false;
    inst.neighbor_valid = false;
    memset(inst.heard, 0, sizeof(inst.heard));
}

void inst_link_new(void) {
    inst_net_drain(32); /* what is left from before says nothing about this link */
    inst.link_ms = hal_ms();
    inst.port_stp = inst.port_open = inst.port_login = false;
    inst.heard_tagged = inst.heard_untagged = false;
}

void inst_link_state(bool up) {
    if(up && !inst.link_seen) inst_link_new();
    if(!up && inst.link_seen) forget_network();
    inst.link_seen = up;
}

void inst_data_path(void) {
    if(inst.data_force)
        inst.data_mbps = inst.data_force;
    else
        inst.data_mbps = inst.rgmii.tx_ok && inst.rgmii.rx_long >= RGMII_LONG_FRAMES ? 1000 : 100;
}

void inst_calibrate(uint8_t tries) {
    /* a supply dip while it runs (a module starting) spoils the whole measurement */
    do {
        if(inst.cal_tries) hal_delay_ms(100);
        rgmii_calibrate(&inst.rgmii);
        inst.cal_tries++;
    } while(--tries && !(inst.rgmii.tx_ok && inst.rgmii.rx_long >= RGMII_LONG_FRAMES));
    inst_data_path();
}

void inst_data_recheck(void) {
    if(inst.data_mbps >= 1000 || inst.data_force || inst.cal_tries >= 6 || !inst.bridge_ok || !inst.mac_ok) return;
    inst_calibrate(1);
    if(inst.data_mbps >= 1000) inst_link_gone(); /* the link was made for 100M */
}

void inst_forget_module(void) {
    inst.module = false;
    inst.present = false;
    inst.sfp_probed = false;
    inst.phy_ok = false;
    inst.phy_sleeping = false;
    inst.adv_valid = false;
    inst.link_seen = false;
    inst.module_booting = false;
    inst.module_fault = false;
    inst.serdes_up = false;
    inst.serdes_bypass = false;
    inst.ext_mbps = 0;
    memset(&inst.phy, 0, sizeof(inst.phy));
    forget_network();
}

static void inst_phy_wake(void) {
    if(!inst.phy_sleeping) return;
    if(inst.phy_ok && (inst.phy.caps & NP_CAP_POWER_DOWN)) {
        nuts_phy_power_down(&inst.phy, false);
        hal_delay_ms(50);
    } else if(inst.module && !inst.sfp.copper) {
        hal_sfp_tx_disable(false);
        hal_delay_ms(100);
    }
    inst.phy_sleeping = false;
    inst.adv_valid = false;
}

static void inst_phy_standby(void) {
    if(!inst.module || !hal_sfp_powered() || inst.phy_sleeping) return;
    if(inst.phy_ok && (inst.phy.caps & NP_CAP_POWER_DOWN)) {
        nuts_phy_power_down(&inst.phy, true);
    } else if(!inst.sfp.copper) {
        hal_sfp_tx_disable(true);
    }
    bridge_serdes_off();
    inst.phy_sleeping = true;
    inst.adv_valid = false;
    inst.link_seen = false;
    inst.ext_mbps = 0;
    inst.serdes_up = false;
    inst.serdes_bypass = false;
    forget_network();
    leds_poll();
}

void inst_link_gone(void) {
    inst.adv_valid = false;
    inst.link_seen = false;
    inst.ext_mbps = 0;
    inst.serdes_up = false;
    inst.serdes_bypass = false;
    forget_network();
}

/* How long the module may sit idle before it sleeps. */
static uint32_t idle_limit_ms(void) {
    bool slow = inst.link_seen && inst.ext_mbps && inst.ext_mbps <= 1000u;
    uint32_t hold = (uint32_t)settings()->hold_min * 60000u;
    return slow && hold > INST_IDLE_MS ? hold : INST_IDLE_MS;
}

static bool task_keeps_brief_link(uint8_t task) {
    return task == NpTaskIp || task == NpTaskPing || task == NpTaskNeighbor ||
           task == NpTaskExtIp || task == NpTaskDns || task == NpTaskSniffer || task == NpTaskSfp ||
           task == NpTaskSelfTest || task == NpTaskBringup;
}

/* ---- module ------------------------------------------------------------- */

bool inst_module_open(const char* title, bool need_phy) {
    bool present = hal_sfp_present();
    if(!present) {
        if(hal_sfp_powered()) hal_sfp_power(false);
        inst_forget_module();
        rep_say("%s\nNo module in the\nSFP cage.", title);
        return false;
    }
    if(!hal_sfp_powered()) {
        /* Freshly inserted (or manually powered off): settle 150 ms then soft-start U4. */
        inst.sfp_manual_off = false;
        if(!inst.sfp_debounce) {
            inst.sfp_debounce = true;
            inst.insert_ms = hal_ms();
        }
        uint32_t dt = hal_ms() - inst.insert_ms;
        if(dt < 150u && !inst_sleep(150u - dt)) return false;
        if(!hal_sfp_present()) {
            inst_forget_module();
            return false;
        }
        inst.sfp_debounce = false;
        hal_sfp_tx_disable(false);
        hal_sfp_power(true);
        inst.power_ms = hal_ms();
        inst.present = true;
    } else if(!inst.present) {
        inst.power_ms = hal_ms();
        inst.present = true;
    }
    if(!inst.module) {
        hal_sfp_tx_disable(false);
        if(!sfp_read_info(&inst.sfp)) {
            /* EEPROM not answering yet: give a freshly inserted module a moment */
            if(!inst_sleep(300)) return false;
            if(!sfp_read_info(&inst.sfp)) {
                inst.module_fault = true;
                if(hal_sfp_fault())
                    rep_say("%s\nSFP overcurrent fault\n(U4 TPS2553 tripped).", title);
                else
                    rep_say("%s\nModule does not answer\non I2C.", title);
                return false;
            }
        }
        inst.module_fault = false;
        inst.module = true;
        inst.phy_ok = false;
    }
    if(!inst.phy_ok && inst.sfp.copper) {
        /* The PHY may still be booting behind the module's own controller. */
        inst.module_booting = true;
        for(;;) {
            uint32_t up = hal_ms() - inst.power_ms;
            if(up >= INST_PHY_SETTLE_MS && nuts_phy_probe(&inst.phy)) {
                inst.phy_ok = true;
                break;
            }
            if(up >= INST_MODULE_BOOT_MS) break;
            rep_say(
                "%s\nModule is starting...\n%lu s",
                title,
                (unsigned long)(((up < INST_PHY_SETTLE_MS ? INST_PHY_SETTLE_MS : INST_MODULE_BOOT_MS) - up + 999) / 1000));
            if(!inst_sleep(up < INST_PHY_SETTLE_MS ? 250 : 500)) {
                inst.module_booting = false;
                return false;
            }
            if(!hal_sfp_present()) {
                inst_forget_module();
                return false;
            }
        }
        inst.module_booting = false;
    }
    inst.sfp_probed = true;
    inst_phy_wake();
    suite_send_caps();
    if(need_phy && !inst.phy_ok) {
        rep_say(
            "%s\n%s",
            title,
            inst.sfp.copper ? "This module does not\nexpose its PHY.\nSee SFP Info." :
                              "Needs a copper module.");
        return false;
    }
    if(inst.bridge_ok) bridge_recover(); /* resets while the module started do not count */
    return true;
}

/* After a test: did the module pull the supply down (see bridge_recover)? Its PHY has then
 * restarted as well and may not come back by itself, and what was measured means nothing. */
bool inst_supply_restart(void) {
    if(!inst.phy_ok || !inst.bridge_ok || !hal_sfp_powered() || !bridge_recover()) return false;
    inst.supply_dip = true;
    hal_sfp_power(false);
    inst_forget_module();
    hal_delay_ms(500);
    hal_sfp_tx_disable(false);
    hal_sfp_power(true);
    inst.power_ms = hal_ms();
    inst.present = true;
    return true;
}

static void check_supply(const char* name) {
    if(!inst_supply_restart()) return;
    /* seen with the board and the Flipper both on USB; either alone carries a 10G module */
    rep_say("%s\nThe supply dipped: the\nmodule restarted.%s", name,
            hal_usb_power() ? "\nIf the Flipper is on USB\ntoo, unplug one of them." : "");
    inst.result = NpResultFail;
}

bool inst_phy_advertise(uint32_t speeds) {
    inst_phy_wake();
    speeds &= inst.phy.supported;
    if(inst.adv_valid && inst.adv_req == speeds) return true;
    inst.adv_req = speeds;
    inst.no_1g = false;
    inst.far_heard = false;
    /* Multi-gig link tests: the module's data side runs at 10G and cannot
     * talk to the bridge, so keep the bridge's serial transmitter quiet
     * (bridge_set_mode powers it up again for IP tests). */
    if(nuts_phy_is_c45(&inst.phy) && (speeds & ~(uint32_t)NP_SPD_UPTO_1G)) {
        bridge_serdes_off();
        inst.serdes_up = false;
        inst.serdes_bypass = true;
    } else {
        inst.serdes_bypass = false;
    }
    inst.adv_valid = nuts_phy_start(&inst.phy, speeds);
    /* we dropped the link ourselves: not a sign that the cable was moved */
    inst.link_seen = false;
    inst.ext_mbps = 0;
    return inst.adv_valid;
}

/* the serial link between the bridge and the module, for a report when it stays down */
static void rep_serdes(void) {
    BridgeSerdes b = {0};
    uint16_t ifs, c100, c1g;
    static const char* const xmit[8] = {"-", "idle", "config", "?", "data", "?", "?", "?"};
    bridge_serdes_state(&b);
    rep_add("Bridge serial: %s, %s,\n sending %s\n", b.status & 0x0001 ? "sync" : "no sync",
            b.status & 0x0400 ? "link" : "no link", xmit[(b.status >> 1) & 7]);
    bool rs0, rs1;
    hal_sfp_rate_get(&rs0, &rs1);
    rep_add(" SSR %04X LP %04X\n BMCR %04X errors %u\n RS0 %d RS1 %d\n", b.status, b.partner, b.control,
            b.rx_errors, rs0, rs1);
    if(inst.phy_ok && nuts_phy_host_regs(&inst.phy, &ifs, &c100, &c1g))
        rep_add("Module host: %04X\n 100M %04X 1G %04X\n", ifs, c100, c1g);
}

bool inst_fast_optics(void) {
    return !inst.phy_ok && !inst.sfp.copper && inst.sfp.bitrate_mbps > 2000u;
}

bool inst_link_hidden(void) {
    return !inst.phy_ok && inst.sfp.copper && inst.sfp.bitrate_mbps > 2000u;
}

/* A PHY whose training fails starts over, and hears nobody in between: one look can miss it. */
bool inst_hears_far(void) {
    if(inst.phy_ok && !inst.far_heard) inst.far_heard = nuts_phy_hears_partner(&inst.phy);
    return inst.phy_ok && inst.far_heard;
}

/* 1G can fail where 10G and 100M link: measured with AQR113C on a cable with 2 ft of split
 * pairs. When 1G does not come up although the far end is heard, go on at 100M, if `speeds`
 * has both. */
bool inst_fall_to_100(uint32_t speeds) {
    if(!inst.phy_ok || inst.no_1g || !(speeds & NP_SPD_1000F) || !(speeds & NP_SPD_100F) ||
       !inst_hears_far() || !inst_phy_advertise(speeds & NP_SPD_UPTO_100))
        return false;
    inst.no_1g = true;
    return true;
}

void inst_say_no_link(const char* title) {
    SfpDom dom;
    if(inst_link_hidden()) {
        rep_say("%s\nThis module does not\nshow its link.", title);
    } else if(inst_hears_far()) {
        rep_say("%s\nFar end found, but\nno link%s.\nCheck the cable.", title,
                inst.adv_req & ~(uint32_t)NP_SPD_UPTO_1G ? "" : " up to 1G");
    } else if(inst.phy_ok || inst.sfp.copper) {
        rep_say("%s\nNo link.\nCheck the cable.", title);
    } else if(inst.sfp.has_dom && sfp_read_dom(&dom) ? dom.rx_dbm_x10 == INT16_MIN : hal_sfp_los()) {
        rep_say("%s\nNo light comes in.\nCheck the fiber.", title);
    } else if(inst_fast_optics()) {
        rep_say("%s\nLight comes in, but this\nboard links at 1G only,\nnot at 10G.", title);
    } else {
        rep_say("%s\nLight comes in, but no\nlink. Is the far end\nset to 1G?", title);
    }
}

bool inst_service_link(const char* title) {
    return inst_service_link_at(title, NP_SPD_ALL);
}

/* no_1g: what inst.no_1g said before the multi-gig test, so as not to wait for 1G again */
bool inst_service_link_back(const char* title, bool no_1g) {
    if(!inst_service_link_at(title, no_1g ? NP_SPD_UPTO_100 : NP_SPD_UPTO_1G)) return false;
    if(no_1g) inst.no_1g = true;
    return true;
}

bool inst_service_link_at(const char* title, uint32_t speeds) {
    if(!inst.bridge_ok || !inst.mac_ok) {
        rep_say("%s\nBoard fault: %s\nRun Self Test.", title, inst.bridge_ok ? "MAC" : "bridge PHY");
        return false;
    }
    if(!inst_module_open(title, false)) return false;
    inst_data_recheck();
    /* the data path's speed caps the cable side's */
    speeds &= inst.data_mbps >= 1000 ? NP_SPD_UPTO_1G : NP_SPD_UPTO_100;
    if(!speeds) {
        rep_say("%s\nThis board's data path\nruns at 100M at most\n(see Self Test).", title);
        return false;
    }
    if(!inst.phy_ok && inst.data_mbps < 1000) {
        /* 1000BASE-X is 1G or nothing */
        rep_say(
            "%s\n%s modules need\nthe 1G data path, which\nthis board does not\nhave (see Self Test).\nUse a copper module.",
            title,
            inst.sfp.copper ? "These" : "Optical");
        return false;
    }

    BridgeMode mode = BridgeMode1000X;
    if(inst.phy_ok) {
        mode = BridgeModeSgmii;
        uint32_t want = speeds & NP_SPD_UPTO_1G & inst.phy.supported;
        if(inst.no_1g && (want & NP_SPD_1000F)) want &= NP_SPD_UPTO_100;
        if(nuts_phy_is_c45(&inst.phy) && inst.link_seen && inst.adv_valid && inst.adv_req == want &&
           nuts_phy_host_is_sgmii(&inst.phy) != 0) {
            /* the last test left exactly this link up: use it */
        } else if(nuts_phy_is_c45(&inst.phy)) {
            /* Multi-gig module: its data side must drop to SGMII, and the
             * cable side must not negotiate faster than the MAC can go. */
            if(!nuts_phy_host_sgmii(&inst.phy)) {
                rep_say(
                    "%s\nThe module's PHY (%s)\nis not ready.\nTry again.",
                    title,
                    inst.phy.name);
                return false;
            }
            /* the PHY reads its host-side provisioning when a link comes up:
             * always renegotiate after writing it */
            inst.adv_valid = false;
            inst_phy_advertise(speeds & NP_SPD_UPTO_1G);
        } else {
            inst_phy_advertise(speeds);
        }
    }
    if(!bridge_set_mode(mode)) {
        rep_say("%s\nBridge PHY error.", title);
        return false;
    }
    inst.serdes_bypass = false;

    /* Wait for the cable side (if we can see it) and the serial side. */
    uint32_t t0 = hal_ms();
    uint16_t speed = 0;
    bool fdx = true;
    for(;;) {
        bool line = true;
        uint16_t phy_mbps = 0;
        if(inst.phy_ok) {
            NutsPhyStatus st;
            line = nuts_phy_status(&inst.phy, &st) && st.link;
            if(!line && inst.stop) return false; /* cut short, says nothing about the link */
            if(line) phy_mbps = st.speed;
        }
        bool sds = bridge_link(&speed, &fdx) && speed != 0;
        inst.serdes_up = sds;
        inst.ext_mbps = line ? (phy_mbps ? phy_mbps : speed) : 0;
        if(line && sds) break;
        if(inst.link_seen) {
            /* it was up before and we did not take it down: cable moved */
            forget_network();
            inst.link_seen = false;
        }
        uint32_t waited = hal_ms() - t0;
        if(!line) (void)inst_hears_far();
        if(!line && waited > 10000u && inst_fall_to_100(speeds)) {
            t0 = hal_ms();
            waited = 0;
        }
        if(waited > (inst_fast_optics() || inst_link_hidden() ? 5000u : 15000u)) {
            if(line && inst.phy_ok && nuts_phy_host_is_sgmii(&inst.phy) == 0) {
                const char* host = nuts_phy_host_name(&inst.phy);
                rep_reset();
                rep_add(
                    "%s\nLink is up, but the\nmodule's data side is\n%s, not SGMII.\nA 1G module works.\n",
                    title,
                    host ? host : "?");
                inst_rep_host_frames();
                rep_serdes();
                rep_send();
            } else if(line && inst.phy_ok) {
                rep_reset();
                rep_add("%s\nCable link is up, but\nno link to the module's\ndata side.\n", title);
                inst_rep_host_frames();
                rep_serdes();
                rep_send();
            } else {
                inst_say_no_link(title);
            }
            return false;
        }
        rep_say("%s\n%s... %lu s", title, inst.no_1g ? "1G fails, now 100M" : "Waiting for link",
                (unsigned long)(waited / 1000));
        if(!inst_sleep(250)) return false;
    }
    if(speed != inst.link_mbps) forget_network();
    if(!inst.link_seen) inst_link_new();
    inst.link_seen = true;
    inst.link_mbps = speed;
    inst.serdes_up = true;
    inst.ext_mbps = speed;
    hal_mac_set_speed(speed, fdx);
    NutsHostFrames f; /* zero the module's host-side counters (they clear when read) */
    if(inst.phy_ok) nuts_phy_host_frames(&inst.phy, &f);
    return true;
}

void inst_rep_host_frames(void) {
    NutsHostFrames f;
    if(!inst.phy_ok || !nuts_phy_host_frames(&inst.phy, &f)) return;
    rep_add(
        "Module data side:\n from board %lu (bad %lu)\n to board %lu (bad %lu)\n",
        (unsigned long)f.in_good,
        (unsigned long)f.in_bad,
        (unsigned long)f.out_good,
        (unsigned long)f.out_bad);
}

/* ---- a switch port that is not passing traffic yet ----------------------- */

/* Spanning tree frames come every 2 s, but a switch takes a few seconds to send the first.
 * Only a network where the gateway does not answer either waits this long. */
#define PORT_LOOK_MS   8000u
#define PORT_LISTEN_MS 2500u /* and nobody listened before this test: hear at least one interval */
#define PORT_START_MS 40000u /* two forward delays of 15 s, and some more */

bool inst_port_starting(void) {
    return !inst.port_open && !inst.port_login && inst.port_stp && hal_ms() - inst.link_ms < PORT_START_MS;
}

static void port_say(const char* title) {
    if(title)
        rep_say("%s\nSwitch port is starting\n(spanning tree), %lu s", title,
                (unsigned long)((hal_ms() - inst.link_ms) / 1000u));
}

bool inst_port_wait(const char* title) {
    for(uint32_t t0 = hal_ms();;) {
        uint32_t up = hal_ms() - inst.link_ms;
        inst_net_drain(32);
        if(inst_port_starting()) port_say(title);
        else if(inst.port_open || inst.port_login || inst.port_stp || up >= PORT_START_MS ||
                (up >= PORT_LOOK_MS && hal_ms() - t0 >= PORT_LISTEN_MS)) return true;
        /* a quiet network shows nothing by itself: its gateway's answer opens the port, too */
        if(inst.cfg.gw[0]) (void)us_ip_in_use(&inst.us, inst.cfg.gw, NULL, 400);
        if(!inst_sleep(20)) return false;
    }
}

UsStatus inst_dhcp(const char* title, uint32_t timeout_ms, uint32_t* ms) {
    const uint32_t part = 4000u;
    uint32_t t0 = hal_ms();
    UsStatus st = us_dhcp(&inst.us, timeout_ms < part ? timeout_ms : part);
    if(st == UsTimeout && timeout_ms > part && !inst_port_starting())
        st = us_dhcp(&inst.us, timeout_ms - part);
    if(st == UsTimeout && inst_port_starting()) {
        while(st == UsTimeout && inst_port_starting()) {
            port_say(title);
            t0 = hal_ms();
            st = us_dhcp(&inst.us, part);
        }
        /* the last request may have gone out before the port opened: ask once more in full */
        if(st == UsTimeout) {
            if(title) rep_say("%s\nAsking for an address", title);
            t0 = hal_ms();
            st = us_dhcp(&inst.us, timeout_ms);
        }
    }
    if(ms) *ms = hal_ms() - t0;
    return st;
}

bool inst_port_login(void) {
    for(int i = 0; i < 2 && !inst.port_login; i++) {
        uint8_t f[60];
        hal_mac_tx(f, port_login_ask(f, inst.mac));
        for(uint32_t t0 = hal_ms(); !inst.port_login && hal_ms() - t0 < 1000u;) {
            inst_net_drain(32);
            if(!inst_sleep(10)) return inst.port_login;
        }
    }
    return inst.port_login;
}

const char* inst_net_error(UsStatus st) {
    /* some ports ask for a login and let traffic through all the same */
    if(inst.port_login && !inst.port_open) return "802.1X login required";
    if(st != UsTimeout) return us_status_str(st);
    if(inst.us.vlan && inst.neighbor_valid && inst.neighbor.vlan == inst.us.vlan) return "VLAN is untagged here";
    if(inst.us.vlan && inst.heard_untagged && !inst.heard_tagged) return "All traffic is untagged";
    return "No DHCP answer";
}

bool inst_service_ip(const char* title) {
    if(!inst_service_link(title)) return false;
    UStack* us = &inst.us;
    bool want_static = inst.cfg.static_ip != 0;
    if(us->cfg.valid && us->cfg.from_dhcp && !want_static) return true;
    if(want_static) {
        us_set_static(us, inst.cfg.ip, inst.cfg.mask, inst.cfg.gw, inst.cfg.dns);
        return inst_port_wait(title);
    }
    rep_say("%s\nRequesting DHCP...", title);
    UsStatus st = inst_dhcp(title, 12000, NULL);
    if(st == UsOk) return true;
    if(st == UsStopped) return false;
    (void)inst_port_login();
    if(inst.us.vlan) rep_say("%s\nNo address in VLAN %u:\n%s", title, inst.us.vlan, inst_net_error(st));
    else rep_say("%s\nNo address:\n%s", title, inst_net_error(st));
    return false;
}

/* ---- main loop ---------------------------------------------------------- */

void inst_init(void) {
    memset(&inst, 0, sizeof(inst));
    np_decoder_init(&inst.host[0].dec);
    np_decoder_init(&inst.host[1].dec);
    settings_load();
    console_reset();

    inst.mac[0] = 0x02; /* locally administered */
    inst.mac[1] = 0x4E;
    inst.mac[2] = 0x55;
    hal_uid(inst.mac + 3);

    inst.bridge_ok = bridge_init();
    inst.mac_ok = hal_mac_init(inst.mac);
    /* measure the RGMII timing on this board (see rgmii.h), before the module gets power:
     * one that starts can pull the supply low enough to reset the bridge */
    if(inst.bridge_ok && inst.mac_ok) inst_calibrate(3);
    else inst_data_path();

    /* Power the module ONLY if one is already seated at boot; leave U4 (TPS2553) off on an
     * empty cage so hot-plugs always soft-start cleanly. */
    hal_sfp_tx_disable(false);
    inst.present = hal_sfp_present();
    hal_sfp_power(inst.present);
    inst.power_ms = hal_ms();

    UsDriver drv = {
        .tx = drv_tx,
        .rx = drv_rx,
        .now_ms = drv_now,
        .cycles = drv_cycles,
        .cycles_per_us = hal_cycles_per_us(),
        .idle = drv_idle,
        .should_stop = drv_should_stop,
        .tap = drv_tap,
        .ctx = NULL,
    };
    us_init(&inst.us, &drv, inst.mac, hal_random());
    inst.host_ms = hal_ms();
    leds_init();
    leds_poll();
    send_hello();
}

void inst_poll(void) {
    static uint32_t last_watch;
    inst_yield();

    /* Alone on USB power (a power bank at the far end of a cable): be the
     * link partner for whoever tests from the other end. A Flipper powers the
     * board itself, so without USB there is always a host. Not while a program has
     * the USB serial port open, nor after a terminal session (until power is cycled):
     * a person at a terminal may simply be reading. */
    if(!inst.pending && hal_usb_power() && !hal_host_attached() && !console_on() &&
       hal_ms() - inst.host_ms >= INST_ALONE_MS) {
        memset(&inst.next, 0, sizeof(inst.next));
        inst.next.task = NpTaskRemote;
        inst.next.cfg = settings()->cfg;
        inst.next_owner = HalHostNone;
        inst.pending = true;
        inst.remote_auto = true;
    }

    if(inst.pending) {
        inst.pending = false;
        inst.stop = false;
        inst.cfg = inst.next.cfg;
        inst.task = inst.next.task;
        inst.owner = inst.next_owner;
        inst.result = NpResultInfo;
        rep_reset();
        inst.supply_dip = false;
        us_set_vlan(&inst.us, inst.cfg.vlan);
        inst_run_task(inst.task);
        check_supply(np_task_name(inst.task));
        uint8_t finished = inst.task;
        NpDone done = {.task = finished, .result = inst.stop ? NpResultStopped : inst.result};
        inst.task = NpTaskNone;
        inst.sniffing = false;
        inst.remote_auto = false;
        inst.peer_synced = false;
        inst.idle_since_ms = hal_ms();
        /* A link that is up stays for the next test (idle_limit_ms). Without one, copper PHYs
         * and lasers sleep at once, except after tests likely to be repeated. */
        if(!inst.pending && !inst.link_seen && !task_keeps_brief_link(finished)) {
            inst_phy_standby();
        }
        inst_send(NP_EVT_DONE, &done, sizeof(done));
        inst.owner = HalHostNone;
        /* inst.stop stays set if a new start arrived; pending handles it */
        return;
    }
    inst.stop = false;

    /* Idle housekeeping: notice a pulled/inserted module or an unplugged cable, so
     * hot-plugged SFP modules show up automatically on the Flipper Home screen. */
    settings_poll();
    uint32_t now = hal_ms();
    if(now - last_watch >= 500u) {
        last_watch = now;
        if(!hal_sfp_present()) {
            if(inst.present || inst.module) {
                inst_forget_module();
                suite_send_caps();
            }
        } else if(hal_sfp_powered() && !inst.sfp_probed) {
            uint32_t up = now - inst.power_ms;
            if(!inst.module && up >= 250u) {
                hal_sfp_tx_disable(false);
                if(sfp_read_info(&inst.sfp)) {
                    inst.module = true;
                    inst.module_fault = false;
                    inst.phy_ok = false;
                    if(!inst.sfp.copper) {
                        inst.sfp_probed = true;
                        inst.idle_since_ms = now;
                    }
                    suite_send_caps();
                } else if(up >= 1500u) {
                    inst.module_fault = true;
                    inst.sfp_probed = true;
                    inst.idle_since_ms = now;
                    suite_send_caps();
                }
            }
            if(inst.module && inst.sfp.copper && !inst.phy_ok && up >= INST_PHY_SETTLE_MS) {
                if(nuts_phy_probe(&inst.phy)) {
                    inst.phy_ok = true;
                    inst.sfp_probed = true;
                    inst.idle_since_ms = now;
                    suite_send_caps();
                } else if(up >= INST_MODULE_BOOT_MS) {
                    inst.sfp_probed = true;
                    inst.idle_since_ms = now;
                    suite_send_caps();
                }
            }
        } else if(inst.module && hal_sfp_powered() && inst.sfp_probed && !inst.phy_sleeping &&
                  now - inst.idle_since_ms >= idle_limit_ms()) {
            inst_phy_standby();
        } else if(inst.link_seen) {
            bool up;
            if(inst.phy_ok) {
                NutsPhyStatus st;
                up = (nuts_phy_status(&inst.phy, &st) && st.link) || inst.stop; /* cut short by a new test */
            } else {
                up = bridge_link(NULL, NULL);
            }
            if(!up) {
                inst.link_seen = false;
                inst.ext_mbps = 0;
                inst.serdes_up = false;
                inst.idle_since_ms = now; /* the next cable is probably on its way */
                forget_network();
            }
        }
    }
}
