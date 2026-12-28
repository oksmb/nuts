/* The tests. Each one is a blocking routine that builds text reports (or a
 * TDR result) and returns when finished or when inst_yield() says stop. */
#include "inst.h"
#include "fmt.h"
#include "suite.h"
#include "../nuts/proto/nuts_options.h"
#include "../nuts/proto/nuts_results.h"
#include "peer_ctrl.h"
#include "watch.h"

#include <stdio.h>
#include <string.h>

static void add_ip(const char* label, const uint8_t ip[4]) {
    rep_add("%s%u.%u.%u.%u\n", label, ip[0], ip[1], ip[2], ip[3]);
}

static void add_dbm(const char* label, int16_t dbm_x10) {
    if(dbm_x10 == INT16_MIN) {
        rep_add("%s: no light\n", label);
        return;
    }
    int a = dbm_x10 < 0 ? -dbm_x10 : dbm_x10;
    rep_add("%s: %s%d.%d dBm\n", label, dbm_x10 < 0 ? "-" : "", a / 10, a % 10);
}

static const char* mdio_name(SfpMdio m) {
    static const char* const names[] = {"-", "C22 @0x56", "C45 @0x56", "C45-b5 @0x56", "RollBall"};
    return (size_t)m < sizeof(names) / sizeof(names[0]) ? names[m] : "?";
}

/* ======================= self test ====================================== */

static void selftest_board(void) {
    rep_reset();
    rep_add("Nuts board fw %s\n", NUTS_FW_VERSION);
    rep_add("Bridge PHY: %s\n", inst.bridge_ok ? "OK" : "FAULT");
    if(!inst.bridge_ok) rep_add(" ID %08lX\n", (unsigned long)bridge_id());
    rep_add("MAC: %s\n", inst.mac_ok ? "OK" : "FAULT");
    if(inst.bridge_ok && inst.mac_ok) {
        rep_add("RGMII timing: %s", inst.rgmii.tx_ok ? "OK" : "FAIL\n run bringup");
        if(inst.cal_tries > 1) rep_add(" (try %u)", inst.cal_tries);
        rep_add("\n");
        /* a board that only manages 100M is still a tester: not a failure here */
        rep_add("Data path: %s\n", inst.data_mbps >= 1000 ? "1G" : inst.data_force ? "100M (set)" :
                                                                                "100M\n (1G receive fails)");
    }
    uint16_t flash_kb, ram_kb;
    hal_mem_split(&flash_kb, &ram_kb);
    rep_add("Memory: %uK + %uK RAM\n", flash_kb, ram_kb);
    if(hal_usb_power()) {
        uint16_t ma = hal_usb_current_ma();
        rep_add("Power: USB-C, %u.%u A\n", ma / 1000u, (ma % 1000u) / 100u);
    } else {
        rep_add("Power: Flipper 5 V\n");
    }
}

static void task_selftest(void) {
    selftest_board();
    rep_send();
    bool ok = inst.bridge_ok && inst.mac_ok && inst.rgmii.tx_ok;

    if(!hal_sfp_present()) {
        rep_add("SFP: empty\n");
    } else if(inst_module_open("Self Test", false)) {
        selftest_board(); /* again: the module's start-up screens replaced it */
        rep_add("SFP: %s\n %s\n", inst.sfp.vendor, inst.sfp.part);
        if(inst.phy_ok)
            rep_add("PHY: %s\n via %s\n", inst.phy.name, mdio_name(inst.phy.mdio));
        else
            rep_add("PHY: %s\n", inst.sfp.copper ? "not reachable" : "none (optical)");
    } else {
        return;
    }
    rep_add(
        "MAC addr:\n %02X:%02X:%02X:%02X:%02X:%02X\n",
        inst.mac[0],
        inst.mac[1],
        inst.mac[2],
        inst.mac[3],
        inst.mac[4],
        inst.mac[5]);
    rep_send();
    inst.result = ok ? NpResultPass : NpResultFail;
}

/* ======================= bring-up ======================================= */
/* A checklist for a newly built board, part by part, each with a verdict. The RGMII
 * loopback is the one that matters most: frames go out over the RGMII lines, the bridge
 * returns them inside itself, and every byte must come back intact at 1 Gbit/s. */

#define LOOP_TYPE 0x88B5 /* IEEE 802 local experimental EtherType */
#define LOOP_FRAMES 48

/* the IP stack's frame buffers: scratch while no IP test runs, and the board's RAM is
 * tight (the 32 KB option) */
#define loop_tx inst.us.tx
#define loop_rx inst.us.rx

/* a frame to ourselves; the payload toggles every RGMII data line both ways: 0x55/0xAA,
 * 0x00/0xFF, a walking one, and pseudo-random bytes, by turns */
static void loop_fill(uint16_t seq, uint16_t len) {
    memcpy(loop_tx, inst.mac, 6);
    memcpy(loop_tx + 6, inst.mac, 6);
    loop_tx[12] = LOOP_TYPE >> 8;
    loop_tx[13] = LOOP_TYPE & 0xFF;
    loop_tx[14] = (uint8_t)(seq >> 8);
    loop_tx[15] = (uint8_t)seq;
    uint32_t r = 0x12345678u ^ seq;
    for(uint16_t i = 16; i < len; i++) {
        switch(seq % 4) {
        case 0:
            loop_tx[i] = i & 1 ? 0xAA : 0x55;
            break;
        case 1:
            loop_tx[i] = i & 1 ? 0xFF : 0x00;
            break;
        case 2:
            loop_tx[i] = (uint8_t)(1u << (i % 8));
            break;
        default:
            r = r * 1103515245u + 12345u;
            loop_tx[i] = (uint8_t)(r >> 16);
        }
    }
}

static uint16_t rgmii_loop(uint16_t* lost, uint16_t* bad) {
    static const uint16_t sizes[] = {60, 128, 333, 512, 1024, 1514};
    uint16_t ok = 0;
    *lost = *bad = 0;
    while(hal_mac_rx(loop_rx, US_FRAME_MAX)) {
    }
    for(uint16_t seq = 0; seq < LOOP_FRAMES; seq++) {
        uint16_t len = sizes[seq % (sizeof(sizes) / sizeof(sizes[0]))];
        loop_fill(seq, len);
        if(!hal_mac_tx(loop_tx, len)) {
            (*lost)++;
            continue;
        }
        bool got = false;
        uint32_t t0 = hal_ms();
        while(!got && hal_ms() - t0 < 20) {
            size_t n = hal_mac_rx(loop_rx, US_FRAME_MAX);
            if(!n) {
                hal_delay_ms(1);
                continue;
            }
            if(n < 16 || loop_rx[12] != (LOOP_TYPE >> 8) || loop_rx[13] != (LOOP_TYPE & 0xFF)) continue;
            got = true;
            if(n >= len && memcmp(loop_rx, loop_tx, len) == 0)
                ok++;
            else
                (*bad)++;
        }
        if(!got) (*lost)++;
    }
    return ok;
}

/* the calibration's grid: o = every frame reached the bridge intact */
static void rep_rgmii_cal(const RgmiiCal* c) {
    char t[640];
    rgmii_text(c, t, sizeof(t));
    rep_add("%s", t);
}

static void task_bringup(void) {
    unsigned fails = 0;
    rep_reset();
    rep_add("Bring-up, fw %s\n", NUTS_FW_VERSION);

    bool xtal = hal_crystal_ok();
    rep_add("Crystal 25 MHz: %s\n", xtal ? "OK" : "FAIL\n on the internal oscillator:\n check Y1, C22, C23");
    fails += !xtal;
    rep_send();

    /* bridge PHY: reset pulse, MDIO, ID */
    inst.bridge_ok = bridge_init();
    uint32_t id = bridge_id();
    rep_add("Bridge PHY: %s\n ID %08lX\n", inst.bridge_ok ? "OK" : "FAIL", (unsigned long)id);
    if(!inst.bridge_ok)
        rep_add(id == 0 || id == 0xFFFFFFFFu ? " no MDIO answer: check\n U2 supply, reset, MDC/MDIO\n" :
                                                " want 4F51E91A\n (YT8531SH)\n");
    fails += !inst.bridge_ok;
    rep_send();

    /* RGMII: measure the timing again (as at boot), then frames out to the bridge and back */
    if(inst.bridge_ok && inst.mac_ok) {
        rep_add("MCU rev %08lX\n", (unsigned long)hal_chip_id());
        rgmii_calibrate(&inst.rgmii);
        inst_data_path();
        rep_rgmii_cal(&inst.rgmii);
        rep_add("Data path: %s\n", inst.data_mbps >= 1000 ? "1G" : "100M");
        if(!inst.rgmii.tx_ok) fails++; /* the receive side: the loop below */
        rep_send();
        hal_mac_set_speed(1000, true);
        rep_add("RGMII 1G loop: testing\n");
        rep_send();
        inst.rep_len -= sizeof("RGMII 1G loop: testing\n") - 1;
        inst.rep[inst.rep_len] = 0;
        if(bridge_loopback(true, 1000)) {
            HalMacStats s0, s1;
            uint16_t to_bridge = 0, to_bad = 0;
            bool chk = bridge_rgmii_checker_start();
            hal_mac_stats(&s0);
            uint16_t lost, bad, ok = rgmii_loop(&lost, &bad);
            hal_mac_stats(&s1);
            chk = chk && bridge_rgmii_checker_read(&to_bridge, &to_bad);
            bridge_loopback(false, 1000);
            rep_add("RGMII 1G loop: %u/%u\n", ok, LOOP_FRAMES);
            if(ok != LOOP_FRAMES) {
                /* The MAC drops damaged frames, so its counters tell "damaged on the way"
                 * from "never came back"; the bridge's own checker tells whether the frames
                 * reached it intact, which leaves the way back for the rest. */
                uint32_t sent = s1.tx_frames - s0.tx_frames, back = s1.rx_frames - s0.rx_frames;
                uint32_t dmg = s1.rx_bad - s0.rx_bad;
                rep_add(" %u lost, %u corrupted\n", lost, bad);
                rep_add(" MAC: sent %lu, back %lu,\n damaged %lu\n", (unsigned long)sent,
                        (unsigned long)back, (unsigned long)dmg);
                if(chk) rep_add(" to bridge: %u/%lu,\n damaged %u\n", to_bridge, (unsigned long)sent, to_bad);
                if(sent == 0)
                    rep_add(" fault: MAC sends\n nothing: MCU PLL\n or MAC setup\n");
                else if(chk && to_bridge == 0 && to_bad == 0)
                    rep_add(" fault: MCU->bridge\n (TXC PA2, TX_CTL PA3,\n TXD)\n");
                else if(chk && to_bridge < sent)
                    rep_add(" fault: MCU->bridge\n timing or a TXD line\n");
                else if(!chk)
                    rep_add(" the bridge's checker\n did not answer\n");
                else if(back == 0 && dmg == 0)
                    rep_add(" fault: bridge->MCU\n (RXC PC0, RX_CTL PC1,\n RXD)\n");
                else
                    rep_add(" fault: bridge->MCU\n timing or an RXD line\n");
                fails++;
            }
        } else {
            rep_add("RGMII 1G loop: FAIL\n bridge refused loopback\n");
            fails++;
        }
        inst.bridge_ok = bridge_init(); /* back to its normal state */
    } else {
        rep_add("RGMII 1G loop: skipped\n (%s)\n", inst.mac_ok ? "bridge fault" : "MAC fault");
        fails++;
    }
    rep_send();

    /* SFP cage: presence pin, module supply, I2C */
    if(!hal_sfp_present()) {
        rep_add("SFP: empty, skipped\n insert a module to test\n the cage's I2C and supply\n");
    } else {
        if(!hal_sfp_powered()) {
            hal_sfp_tx_disable(false);
            hal_sfp_power(true);
            inst.power_ms = hal_ms();
            inst.present = true;
        }
        while(hal_ms() - inst.power_ms < 300) /* the module's own start-up */
            if(!inst_sleep(20)) return;
        SfpInfo info;
        if(sfp_read_info(&info)) {
            rep_add("SFP: OK\n %s\n %s\n", info.vendor, info.part);
        } else if(hal_sfp_fault()) {
            rep_add("SFP: FAIL, overcurrent\n U4 TPS2553 FAULT low\n");
            fails++;
        } else {
            rep_add("SFP: FAIL, no I2C answer:\n check SCL/SDA, pull-ups,\n module supply (U4)\n");
            fails++;
        }
    }

    /* power and USB: information, no verdict */
    if(hal_usb_power()) {
        uint16_t ma = hal_usb_current_ma();
        rep_add("USB power: %u.%u A offered\n", ma / 1000u, (ma % 1000u) / 100u);
    } else {
        rep_add("USB power: none\n");
    }
    uint16_t usb = hal_usb_data();
    rep_add("USB data: %s\n", usb == 480 ? "high speed" : usb == 12 ? "full speed" : "not connected");
    rep_send();

    /* LEDs: by eye. Each RGB LED red, green, blue in turn along the chain: a colour that
     * never lights is a dead die, an LED that stays dark (and the ones after it) a broken
     * data line */
    rep_add("LEDs: red, green, blue\n on each in turn: check\n all %u light\n", (unsigned)(HAL_RGB_N * 3));
    rep_send();
    leds_override(true);
    bool stopped = false;
    for(int i = 0; i < HAL_RGB_N * 3 && !stopped; i++) {
        for(int k = 0; k < HAL_RGB_N; k++) {
            uint8_t on = k == i / 3 ? 255 : 0;
            hal_rgb((uint8_t)k, i % 3 == 0 ? on : 0, i % 3 == 1 ? on : 0, i % 3 == 2 ? on : 0);
        }
        stopped = !inst_sleep(300);
    }
    for(int k = 0; k < HAL_RGB_N; k++)
        hal_rgb((uint8_t)k, 0, 0, 0);
    leds_override(false);
    if(stopped) return;

    if(fails)
        rep_add("FAIL: %u check%s\n", fails, fails == 1 ? "" : "s");
    else
        rep_add("PASS\n");
    rep_send();
    inst.result = fails ? NpResultFail : NpResultPass;
}

/* ======================= SFP info ======================================= */

static void task_sfp(void) {
    while(inst_yield()) {
        if(!inst_module_open("SFP Info", false)) {
            if(!inst_sleep(500)) return;
            continue;
        }
        const SfpInfo* i = &inst.sfp;
        rep_reset();
        rep_add("%s\n%s", i->vendor, i->part);
        if(i->rev[0]) rep_add(" rev %s", i->rev);
        rep_add("\nS/N %s\n", i->serial);
        rep_add(
            "%s, %u.%u Gbit/s\n",
            i->copper ? "Copper" : "Optical",
            i->bitrate_mbps / 1000,
            i->bitrate_mbps % 1000 / 100);
        if(i->copper) {
            if(inst.phy_ok) {
                char speeds[40];
                nuts_phy_speeds_str(inst.phy.supported, speeds, sizeof(speeds));
                rep_add(
                    "PHY: %s\nID %08lX\nAccess: %s\nSpeeds: %s\n",
                    inst.phy.name,
                    (unsigned long)inst.phy.id,
                    mdio_name(inst.phy.mdio),
                    speeds);
                if(nuts_phy_is_c45(&inst.phy))
                    rep_add(
                        "IP tests: %s\n",
                        !(inst.phy.caps & NP_CAP_HOST_SGMII) ? "PHY only (XFI host)" :
                        inst.data_mbps >= 1000               ? "up to 1G (SGMII)" :
                                                               "at 100M (SGMII)");
            } else if(i->bitrate_mbps >= 10000u) {
                rep_add("PHY: not reachable.\nOpaque 10G module: no\nPHY diag or 1G host.\n");
                /* what detection saw: for a bug report */
                rep_add("Probe:%s\n", sfp_probe_trace());
                if(inst.phy.mdio != SfpMdioNone)
                    rep_add("Took %s, ID %08lX\n", mdio_name(inst.phy.mdio), (unsigned long)inst.phy.id);
            } else {
                rep_add("PHY: not reachable.\nNo TDR/BER diag\n(1G link/loss/IP OK).\n");
                /* what detection saw: for a bug report */
                rep_add("Probe:%s\n", sfp_probe_trace());
            }
            rep_send();
            inst.result = (inst.phy_ok || i->bitrate_mbps < 10000u) ? NpResultPass : NpResultFail;
            return;
        }
        SfpDom dom;
        if(i->has_dom && sfp_read_dom(&dom)) {
            rep_add(
                "Temp: %d.%d C  %u.%02u V\n",
                dom.temp_c_x10 / 10,
                dom.temp_c_x10 < 0 ? -(dom.temp_c_x10 % 10) : dom.temp_c_x10 % 10,
                dom.vcc_mv / 1000,
                dom.vcc_mv % 1000 / 10);
            add_dbm("TX", dom.tx_dbm_x10);
            add_dbm("RX", dom.rx_dbm_x10);
            add_dbm("RX needed", i->rx_fair_x10);
        } else {
            rep_add("No diagnostics (DOM).\n");
        }
        rep_add("Signal: %s\n", hal_sfp_los() ? "LOST" : "present");
        rep_send();
        /* optical levels are live: keep refreshing */
        if(!inst_sleep(1000)) return;
    }
}

/* ======================= link =========================================== */

static void task_link(void) {
    rep_say("Link\nReading PHY...");
    if(!inst_module_open("Link", false)) return;
    char speeds[40];

    if(!inst.phy_ok) {
        /* Optical (or opaque) module: all we can see is the 1000BASE-X link. */
        bridge_set_mode(BridgeMode1000X);
        inst.serdes_bypass = false;
        while(inst_yield()) {
            uint16_t speed = 0;
            bool fdx = true;
            bool up = inst.bridge_ok && bridge_link(&speed, &fdx);
            inst.serdes_up = up;
            inst.ext_mbps = up ? (speed ? speed : 1000u) : 0;
            rep_reset();
            rep_add("Link (%s)\n", inst.sfp.copper ? "copper, no PHY access" : "optical");
            bool hidden = !up && inst_link_hidden(); /* nor does its signal pin mean anything */
            rep_add("%s\n", up ? "1000BASE-X link up" : hidden ? "Link unknown: this\nmodule does not show it" : "no 1G link");
            if(!hidden) rep_add("Signal: %s\n", hal_sfp_los() ? "LOST" : "present");
            SfpDom dom;
            bool lit = !inst.sfp.copper && inst.sfp.has_dom && sfp_read_dom(&dom);
            if(lit) {
                add_dbm("TX", dom.tx_dbm_x10);
                add_dbm("RX", dom.rx_dbm_x10);
            }
            if(!up && inst_fast_optics()) rep_add("(10G module: this board\nlinks at 1G only)\n");
            NutsPhyStatus st;
            memset(&st, 0, sizeof(st));
            st.link = st.an_done = up;
            st.speed = inst.ext_mbps;
            st.full_duplex = fdx;
            st.master = st.mdix = st.length_class = -1;
            NpMetrics m;
            suite_link_metrics(&st, &m);
            m.negotiating = false;
            if(!inst.sfp.copper) suite_optics_metrics(lit ? &dom : NULL, &m);
            inst_send(NP_EVT_METRICS, &m, sizeof(m));
            rep_send_text();
            inst_link_state(up); /* stays up for the next test */
            if(!inst_sleep(500)) return;
        }
        return;
    }

    inst_phy_advertise(NP_SPD_ALL);
    while(inst_yield()) {
        NutsPhyStatus st;
        NpMetrics m;
        memset(&m, 0, sizeof(m));
        rep_reset();
        if(!nuts_phy_status(&inst.phy, &st)) {
            if(inst.stop) return;
            inst.ext_mbps = 0;
            inst.serdes_up = false;
            rep_add("Link\nPHY read error\n");
        } else {
            inst.ext_mbps = st.link ? st.speed : 0;
            inst.serdes_bypass = st.link && st.speed > 1000u;
            inst.serdes_up =
                st.link && st.speed <= 1000u && inst.bridge_ok && bridge_link(NULL, NULL);
            if(st.link)
                rep_add("Link: %s %s\n", nuts_phy_speed_name(st.speed), st.full_duplex ? "Full" : "Half");
            else
                rep_add("Link: %s\n", st.an_done ? "down" : "negotiating");
            if(st.lp_valid) {
                nuts_phy_speeds_str(st.lp_adv, speeds, sizeof(speeds));
                rep_add("Partner: %s\n", speeds);
            }
            nuts_phy_speeds_str(inst.phy.supported, speeds, sizeof(speeds));
            rep_add("Tester: %s\n", speeds);
            if(st.link) {
                if(st.mdix >= 0) rep_add("%s", st.mdix ? "MDI-X" : "MDI");
                if(st.master >= 0)
                    rep_add("%s%s", st.mdix >= 0 ? " " : "", st.master ? "Master" : "Slave");
                if(st.mdix >= 0 || st.master >= 0) rep_add("\n");
                if(st.downshift) rep_add("DOWNSHIFT: 1G failed,\ncheck pairs 4,5 / 7,8\n");
                if(st.length_class >= 0) {
                    char len[16];
                    np_fmt_cable_length(len, sizeof(len), (uint8_t)(NP_LEN_CLASS + (uint8_t)st.length_class),
                                        (inst.cfg.tdr_always & NP_CFG_FEET) != 0);
                    rep_add("Cable: %s\n", len);
                }
                if(st.pairs_valid) {
                    static const char* const pair[4] = {"1,2", "3,6", "4,5", "7,8"};
                    if(st.polarity_rev) {
                        rep_add("Polarity rev:");
                        for(int i = 0; i < 4; i++)
                            if(st.polarity_rev & (1u << i)) rep_add(" %s", pair[i]);
                        rep_add("\n");
                    }
                    rep_add(
                        "Skew ns: %u %u %u %u\n",
                        st.skew_ns[0],
                        st.skew_ns[1],
                        st.skew_ns[2],
                        st.skew_ns[3]);
                }
                if(st.snr_valid) {
                    rep_add("SNR margin dB:\n");
                    for(int i = 0; i < 4; i++) {
                        int v = st.snr_db_x10[i];
                        rep_add(" %s%d.%d", v < 0 ? "-" : "", (v < 0 ? -v : v) / 10, (v < 0 ? -v : v) % 10);
                    }
                    rep_add("\n");
                } else if(st.abs_snr_valid) {
                    rep_add("SNR dB:\n");
                    for(int i = 0; i < 4; i++) {
                        int v = st.abs_snr_db_x10[i];
                        rep_add(" %s%d.%d", v < 0 ? "-" : "", (v < 0 ? -v : v) / 10, (v < 0 ? -v : v) % 10);
                    }
                    rep_add("\n");
                }
                if(st.die_temp_valid) {
                    int t = st.die_temp_c_x10;
                    rep_add("Temp: %d.%d C\n", t / 10, (t < 0 ? -t : t) % 10);
                }
            }
            rep_add("(%s)\n", inst.phy.name);
            if(nuts_phy_is_c45(&inst.phy)) {
                /* multi-gig: what the module's data side runs (SGMII only at 1G and below,
                 * and only after a traffic test has set it up) */
                const char* host = nuts_phy_host_name(&inst.phy);
                if(host) rep_add("Data side: %s\n", host);
            }
            inst_link_state(st.link);
            suite_link_metrics(&st, &m);
        }
        if(m.supported) {
            inst_send(NP_EVT_METRICS, &m, sizeof(m));
            rep_send_text();
        } else {
            rep_send();
        }
        if(!inst_sleep(nuts_phy_is_c45(&inst.phy) ? 1000 : 500)) return;
    }
}

/* ======================= TDR ============================================ */

static NpTdr tdr;

const NpTdr* inst_last_tdr(void) {
    return &tdr;
}

static void tdr_send(const char* msg, bool busy) {
    tdr.busy = busy;
    snprintf(tdr.msg, sizeof(tdr.msg), "%s", msg ? msg : "");
    inst_send(NP_EVT_TDR, &tdr, sizeof(tdr));
}

/* the waveform of one more pair */
static void tdr_wave_step(const NpTdr* w) {
    aqr_tdr_merge(&tdr, w);
    tdr_send("TDR Waveform", true);
}

/* Two pairs coupled: does the cable link all the same, with four pairs? Asked of this cable
 * now, as the link seen before may have been another one's. */
static bool tdr_links(void) {
    tdr_send("Link check", true);
    inst_link_gone();
    if(!inst_phy_advertise(NP_SPD_ALL)) return false;
    for(uint32_t t0 = hal_ms(); hal_ms() - t0 < 10000u;) {
        bool up = false;
        uint16_t sp = 0;
        if(nuts_phy_link_quick(&inst.phy, &up, &sp) && up && sp >= 1000u) return true;
        if(!inst_sleep(250)) return false;
    }
    return false;
}

static void task_tdr(void) {
    memset(&tdr, 0, sizeof(tdr));
    tdr_send("Testing", true);
    /* inst_module_open reports problems as text; mirror them in the view */
    if(!inst_module_open("TDR", true)) {
        const char* why = !hal_sfp_present()              ? "No module in SFP cage" :
                          !inst.module                    ? "Module does not answer I2C" :
                          !inst.sfp.copper                ? "Needs a copper module" :
                                                            "Module has no PHY access";
        tdr_send(why, false);
        inst.result = NpResultFail;
        return;
    }
    /* Snapshot active cable length before TDR drops the link so long terminated cables
     * select the right 200 MSPS capture span (0..32 m / 0..64 m / 0..126 m). */
    uint16_t pre_len_dm = 0;
    bool linked = false;
    if(inst.phy.kind == NutsPhyAqr) {
        NutsPhyStatus pst;
        if(nuts_phy_status(&inst.phy, &pst)) {
            linked = pst.link && pst.speed >= 1000u;
            if(pst.active_len_valid && pst.active_len_m > 0) pre_len_dm = (uint16_t)(pst.active_len_m * 10u);
        }
    }

    inst_phy_advertise(NP_SPD_ALL);
    inst.ext_mbps = 0;
    inst.serdes_up = false;
    leds_poll();
    if(!inst_sleep(200)) return;

    if(nuts_phy_tdr(&inst.phy, &tdr, inst.cfg.nvp_pct)) {
        char note[sizeof(tdr.msg)]; /* the PHY's */
        snprintf(note, sizeof(note), "%s", tdr.msg);
        /* On AQR113C, also capture 200 MSPS echo waveform for the visual TDR graph and
         * 0.1 m distance refinement without overwriting authoritative OK/Crossed status. */
        if(inst_yield() && inst.phy.kind == NutsPhyAqr &&
           (inst.phy.caps & NP_CAP_TDR_WAVE)) {
            uint8_t nvp = inst.cfg.nvp_pct ? inst.cfg.nvp_pct : 66u;
            uint16_t hint_dm = aqr_tdr_hint(&tdr, pre_len_dm);
            tdr_send("TDR Waveform", true);
            NpTdr wave;
            if(aqr_tdr_wave_ex(&inst.phy, nvp, hint_dm, &tdr, &wave, NULL, tdr_wave_step)) {
                aqr_tdr_merge(&tdr, &wave);
            } else {
                tdr.trace_len = 0; /* it stopped half way */
            }
        }
        np_tdr_split(&tdr, np_tdr_may_split(&tdr) && (linked || tdr_links()));
        snprintf(tdr.msg, sizeof(tdr.msg), "%s", note);
        tdr.busy = false;
        inst_send(NP_EVT_TDR, &tdr, sizeof(tdr));
        inst.result = np_tdr_fault(&tdr) ? NpResultFail : NpResultPass;
    } else {
        char why[sizeof(tdr.msg)]; /* the PHY code's reason, if it gave one */
        snprintf(why, sizeof(why), "%s", tdr.msg);
        memset(&tdr, 0, sizeof(tdr));
        tdr_send(why[0] ? why :
                 inst.phy.kind == NutsPhyM88E1111 || inst.phy.kind == NutsPhyAqr ? "Cable test failed" :
                                                                                   "No TDR for this PHY yet",
                 false);
        inst.result = NpResultFail;
    }
    inst_link_gone(); /* the cable test ended it */
}

/* ======================= BER ============================================ */

/* At 100M and above an Ethernet link transmits continuously, also when no
 * frames are sent, so the receiver always knows what it should see and
 * counts every symbol or block that is wrong. Sampling that counter gives a
 * bit error estimate on a live link, against any partner. */
static void task_ber(void) {
    if(!inst_module_open("BER", true)) {
        inst.result = NpResultFail;
        return;
    }
    char want[40];
    uint32_t adv = inst.cfg.ber_speeds & inst.phy.supported;
    nuts_phy_speeds_str(inst.cfg.ber_speeds, want, sizeof(want));
    if(!adv) {
        rep_say("BER\nThis module can not do\n%s.", want);
        inst.result = NpResultFail;
        return;
    }
    bool any = (inst.cfg.ber_speeds & NP_SPD_ALL) == NP_SPD_ALL;
    inst_phy_advertise(adv);

    NutsPhyStatus st;
    memset(&st, 0, sizeof(st));
    uint32_t t0 = hal_ms();
    for(;;) {
        bool up = false;
        uint16_t sp = 0;
        if(nuts_phy_link_quick(&inst.phy, &up, &sp) && up && sp) {
            st.link = true;
            st.speed = sp;
            inst.ext_mbps = sp;
            inst.serdes_bypass = sp > 1000u;
            inst.serdes_up = false;
            leds_poll();
            break;
        }
        uint32_t waited = hal_ms() - t0;
        if(waited > 25000) {
            rep_say("BER (%s)\nNo link at this speed.\nPartner or cable can\nnot do it.", any ? "auto" : want);
            inst.result = NpResultFail;
            goto out;
        }
        rep_say("BER (%s)\nNegotiating... %lu s", any ? "auto" : want, (unsigned long)(waited / 1000));
        if(!inst_sleep(250)) goto out;
    }

    uint32_t dummy;
    if(!nuts_phy_read_errors(&inst.phy, &st, &dummy)) {
        NpBer none;
        memset(&none, 0, sizeof(none));
        none.done = 1;
        none.mbps = st.speed;
        inst_send(NP_EVT_BER, &none, sizeof(none));
        rep_say("BER\nLink: %s\n\nThe module counts no\nbit errors at %s.", nuts_phy_speed_name(st.speed),
                nuts_phy_speed_name(st.speed));
        inst.result = NpResultInfo; /* not measured is not a fault */
        goto out;
    }
    /* let the receiver settle, then start from a clean counter */
    if(!inst_sleep(500)) goto out;
    nuts_phy_read_errors(&inst.phy, &st, &dummy);

    NpBer r;
    memset(&r, 0, sizeof(r));
    r.mbps = st.speed;
    r.total_s = inst.cfg.ber_seconds;
    bool ldpc = (inst.phy.caps & NP_CAP_LDPC_HIST) && st.speed >= 2500u;
    uint64_t iter[8] = {0}, frames = 0;
    AqrLdpcStats w;
    if(ldpc) (void)aqr_ldpc_read(&inst.phy, &w); /* the counters clear when read */
    uint32_t duration = (uint32_t)inst.cfg.ber_seconds * 1000u;
    uint32_t step = duration / NP_LOG_N > 500u ? duration / NP_LOG_N : 500u; /* one point of the log */
    uint32_t next = step, in_step = 0;
    char ber[16];
    t0 = hal_ms();
    while(!r.done) {
        uint32_t ms = hal_ms() - t0;
        if(ms >= duration) r.done = 1;
        bool up = false;
        uint16_t sp = 0;
        if(nuts_phy_link_quick(&inst.phy, &up, &sp)) {
            inst.ext_mbps = up ? sp : 0;
            inst.serdes_bypass = up && sp > 1000u;
            if(!up || sp != r.mbps) {
                r.drops++;
                inst_link_state(false);
            } else {
                uint32_t e = 0;
                st.link = true;
                st.speed = sp;
                if(nuts_phy_read_errors(&inst.phy, &st, &e)) in_step += e;
            }
        }
        if(r.done || ms >= next) {
            next += step;
            if(ldpc && up && aqr_ldpc_read(&inst.phy, &w)) {
                for(int i = 0; i < 8; i++) iter[i] += w.iter[i];
                frames += w.good_frames;
                /* the same events as the PCS counter sees, by another count */
                if(w.uncorr + w.crc8 > in_step) in_step = w.uncorr + w.crc8;
                uint64_t sum = 0;
                for(int i = 0; i < 8; i++) sum += iter[i] * (uint64_t)(i + 1);
                if(frames) {
                    r.ldpc_avg_x1000 = (uint16_t)(sum * 1000u / frames);
                    memset(r.ldpc_ppm, 0, sizeof(r.ldpc_ppm));
                    for(int i = 1; i < 8; i++)
                        r.ldpc_ppm[i < 4 ? i - 1 : 3] += (uint32_t)(iter[i] * 1000000u / frames);
                }
            }
            NutsPhyStatus full;
            if(up && nuts_phy_status(&inst.phy, &full) && full.snr_valid) {
                r.snr_valid = 1;
                memcpy(r.snr_db_x10, full.snr_db_x10, sizeof(r.snr_db_x10));
            }
            r.errors += in_step;
            if(r.log_n == NP_LOG_N) memmove(r.log, r.log + 1, NP_LOG_N - 1u);
            else r.log_n++;
            r.log[r.log_n - 1u] = in_step > 255u ? 255u : (uint8_t)in_step;
            in_step = 0;
            r.elapsed_s = (uint16_t)(ms / 1000u);
            inst_send(NP_EVT_BER, &r, sizeof(r));

            nuts_fmt_ber(ber, sizeof(ber), r.errors, (uint64_t)r.mbps * 1000ULL * ms);
            rep_reset();
            rep_add("BER  %s\n", nuts_phy_speed_name(r.mbps));
            rep_add("%u / %u s\n", r.elapsed_s, r.total_s);
            rep_add("Errors: %lu\n", (unsigned long)r.errors);
            rep_add("BER: %s\n", ber);
            if(r.ldpc_avg_x1000)
                rep_add("LDPC avg: %u.%03u\n", r.ldpc_avg_x1000 / 1000u, r.ldpc_avg_x1000 % 1000u);
            if(r.drops) rep_add("Link drops: %lu\n", (unsigned long)r.drops);
            if(r.done) rep_add((r.errors == 0 && r.drops == 0) ? "PASS\n" : "FAIL\n");
            rep_send_text();
        }
        if(!r.done && !inst_sleep(100)) goto out;
    }
    inst.result = (r.errors == 0 && r.drops == 0) ? NpResultPass : NpResultFail;

out:
    inst_link_state(inst.ext_mbps != 0); /* stays up for the next test for a while */
}

/* ======================= port blinker =================================== */

static void task_blink(void) {
    if(!inst_module_open("Port Blinker", false)) return;
    uint32_t count = 0;
    uint16_t hold = inst.cfg.blink_ms ? inst.cfg.blink_ms : 3500;
    if(inst.phy_ok) { /* 1G at most where the module can: the light comes on sooner */
        uint32_t slow = inst.phy.supported & NP_SPD_UPTO_1G;
        inst_phy_advertise(slow ? slow : NP_SPD_ALL);
    } else {
        bridge_set_mode(BridgeMode1000X); /* light alone is no link to the switch */
    }

    while(inst_yield()) {
        for(int up = 0; up < 2 && inst_yield(); up++) {
            /* a copper module's PHY has a power-down bit; an optical module
             * is blinked by switching its laser */
            if(inst.phy_ok)
                nuts_phy_power_down(&inst.phy, !up);
            else
                hal_sfp_tx_disable(!up);
            if(up) {
                count++;
            }
            inst.ext_mbps = 0;
            inst.serdes_up = false;
            inst.serdes_bypass = false;
            leds_poll();
            rep_say(
                "Port Blinker\n\nLink: %s\nCycles: %lu\n",
                up ? "Starting" : "Off",
                (unsigned long)count);
            if(!up) {
                inst_sleep(1500);
                continue;
            }
            /* on for the chosen time, and at least a second of it with the light really lit */
            uint32_t t0 = hal_ms(), lit = 0;
            while(inst_sleep(200)) {
                uint32_t now = hal_ms();
                NutsPhyStatus st = {0};
                if(!lit && !inst.phy_ok) {
                    st.link = inst.bridge_ok && bridge_link(&st.speed, &st.full_duplex);
                    if(!st.speed) st.speed = 1000u;
                    inst.serdes_up = st.link;
                } else if(!lit && !nuts_phy_status(&inst.phy, &st)) {
                    st.link = false;
                }
                if(!lit && st.link) {
                    lit = now;
                    inst.ext_mbps = st.speed;
                    inst.serdes_bypass = st.speed > 1000u;
                    leds_poll();
                    rep_say("Port Blinker\n\nLink: %s\nCycles: %lu\n", np_speed_name(st.speed), (unsigned long)count);
                }
                if(now - t0 >= hold && (lit ? now - lit >= 1000u : now - t0 >= 10000u)) break;
            }
        }
    }
    if(inst.phy_ok)
        nuts_phy_power_down(&inst.phy, false);
    else
        hal_sfp_tx_disable(false);
    inst_link_gone();
}

/* ======================= LLDP / CDP ===================================== */

static void neighbor_render(const Neighbor* n, uint32_t age_s) {
    rep_reset();
    rep_add("%s  (%lu s ago)\n", neighbor_proto_name(n), (unsigned long)age_s);
    if(n->sys_name[0]) rep_add("Switch: %s\n", n->sys_name);
    if(n->port_id[0]) rep_add("Port: %s\n", n->port_id);
    if(n->port_desc[0] && strcmp(n->port_desc, n->port_id) != 0) rep_add("Descr: %s\n", n->port_desc);
    if(n->vlan) {
        rep_add("VLAN: %u", n->vlan);
        if(n->vlan_name[0]) rep_add(" %s", n->vlan_name);
        rep_add("\n");
    }
    if(n->voice_vlan) rep_add("Voice VLAN: %u\n", n->voice_vlan);
    if(n->has_mgmt_ip) add_ip("Mgmt: ", n->mgmt_ip);
    if(n->has_macphy) {
        const char* mau = neighbor_mau_str(n->mau_type);
        if(mau)
            rep_add("Speed: %s\n", mau);
        else
            rep_add("MAU type: %u\n", n->mau_type);
    } else if(n->duplex >= 0) {
        rep_add("Duplex: %s\n", n->duplex ? "Full" : "Half");
    }
    if(n->has_poe) {
        if(n->poe_available_mw) {
            rep_add(
                "PoE: %lu.%lu W avail\n",
                (unsigned long)(n->poe_available_mw / 1000),
                (unsigned long)(n->poe_available_mw % 1000 / 100));
        } else {
            rep_add("PoE: %s", n->poe_enabled ? "on" : "off");
            if(n->poe_type) rep_add(" T%u", n->poe_type);
            if(n->poe_class != 0xFF) rep_add(" cl%u", n->poe_class);
            if(n->poe_enabled && n->poe_allocated_dw) rep_add(" %u.%uW", n->poe_allocated_dw / 10, n->poe_allocated_dw % 10);
            rep_add("\n");
        }
    }
    if(n->platform[0]) rep_add("%s\n", n->platform);
    if(n->software[0]) rep_add("%s\n", n->software);
    if(n->chassis[0]) rep_add("Chassis: %s\n", n->chassis);
    if(inst.port_login) rep_add("Login: 802.1X\n");
    rep_add(
        "MAC: %02X:%02X:%02X:%02X:%02X:%02X\n",
        n->src_mac[0],
        n->src_mac[1],
        n->src_mac[2],
        n->src_mac[3],
        n->src_mac[4],
        n->src_mac[5]);
    rep_send_text();
}

static void task_neighbor(void) {
    if(!inst_service_link("Switch Info")) {
        inst.result = NpResultFail;
        return;
    }
    uint32_t t0 = hal_ms();
    uint32_t shown = 0, last_ui = 0;
    bool announced = false, login = false;

    while(inst_yield()) {
        inst_net_drain(32);
        uint32_t now = hal_ms();
        if(inst.neighbor_valid) {
            /* Re-send only when a new announcement arrived, so the screen
             * does not jump back to the top while the user scrolls. */
            if(inst.neighbor_ms != shown || !announced || login != inst.port_login) {
                login = inst.port_login;
                shown = inst.neighbor_ms;
                NpSwitch sw;
                suite_switch_info(&inst.neighbor, 0, &sw);
                inst_send(NP_EVT_SWITCH, &sw, sizeof(sw));
                neighbor_render(&inst.neighbor, (now - inst.neighbor_ms) / 1000);
                announced = true;
                inst.result = NpResultPass;
            }
        } else if(now - last_ui >= 500) {
            last_ui = now;
            NpSwitch sw;
            suite_switch_info(NULL, (uint16_t)((now - t0) / 1000), &sw);
            inst_send(NP_EVT_SWITCH, &sw, sizeof(sw));
            rep_reset();
            rep_add(
                "Switch Info\nListening %lu s\n\n"
                "LLDP comes every 30 s,\nCDP every 60 s.\n",
                (unsigned long)((now - t0) / 1000));
            if(inst.port_login) rep_add("The port asks for an\n802.1X login\n");
            rep_send_text();
        }
        hal_delay_ms(2);
    }
}

/* ======================= IP config ====================================== */

static void ip_render(void) {
    const UsIpConfig* c = &inst.us.cfg;
    if(inst.us.vlan) rep_add("VLAN: %u\n", inst.us.vlan);
    rep_add("IP: %u.%u.%u.%u/%u\n", c->ip[0], c->ip[1], c->ip[2], c->ip[3], nuts_mask_to_prefix(c->mask));
    add_ip("GW: ", c->gw);
    add_ip("DNS: ", c->dns[0]);
    if(c->dns[1][0]) add_ip("DNS: ", c->dns[1]);
    if(c->from_dhcp) {
        add_ip("Server: ", c->server);
        if(c->lease_s >= 3600)
            rep_add("Lease: %lu h\n", (unsigned long)(c->lease_s / 3600));
        else
            rep_add("Lease: %lu min\n", (unsigned long)(c->lease_s / 60));
        if(c->domain[0]) rep_add("Domain: %s\n", c->domain);
    }
}

static NpNet net;

static void net_fill(void) {
    const UsIpConfig* c = &inst.us.cfg;
    net.ok = 1;
    net.is_static = !c->from_dhcp;
    memcpy(net.ip, c->ip, 4);
    memcpy(net.mask, c->mask, 4);
    memcpy(net.gw, c->gw, 4);
    memcpy(net.dns, c->dns, sizeof(net.dns));
    memcpy(net.server, c->server, 4);
    net.lease_s = c->from_dhcp ? c->lease_s : 0;
    net.vlan = inst.us.vlan;
    net.login = inst.port_login;
    snprintf(net.domain, sizeof(net.domain), "%.23s", c->domain);
}

static void net_send(bool done) {
    net.done = done;
    inst_send(NP_EVT_NET, &net, sizeof(net));
    rep_send_text();
}

static void task_ip(void) {
    const char* title = "IP Config";
    memset(&net, 0, sizeof(net));
    UStack* us = &inst.us;
    inst.result = NpResultFail;
    if(!inst_service_link(title)) return;
    bool ok = true;

    if(inst.cfg.static_ip) {
        us_set_static(us, inst.cfg.ip, inst.cfg.mask, inst.cfg.gw, inst.cfg.dns);
        if(!inst_port_wait(title)) return;
        rep_reset();
        rep_add("Static IP\n");
        ip_render();
        net_fill();
        net_send(false);
        uint8_t other[6];
        if(us_ip_in_use(us, us->cfg.ip, other, 600)) {
            rep_add(
                "CONFLICT! In use by\n%02X:%02X:%02X:%02X:%02X:%02X\n",
                other[0],
                other[1],
                other[2],
                other[3],
                other[4],
                other[5]);
            net.conflict = 1;
            memcpy(net.conflict_mac, other, 6);
            ok = false;
        }
    } else {
        rep_say("IP Config\nAsking for an address");
        us->cfg.valid = false; /* always ask again: that is the test */
        uint32_t ms = 0;
        UsStatus st = inst_dhcp(title, 12000, &ms);
        if(st == UsStopped) return;
        if(st != UsOk) {
            rep_reset();
            if(!inst_port_login() && inst.stop) return;
            rep_add("DHCP\nFailed: %s\n", inst_net_error(st));
            if(inst.us.vlan) rep_add("VLAN: %u\n", inst.us.vlan);
            inst_rep_host_frames();
            snprintf(net.error, sizeof(net.error), "%s", inst_net_error(st));
            net.vlan = inst.us.vlan;
            net.login = inst.port_login;
            net_send(true);
            return;
        }
        rep_reset();
        rep_add("DHCP OK  %lu ms\n", (unsigned long)ms);
        ip_render();
        net.dhcp_ms = (uint16_t)ms;
        net_fill();
    }
    net_send(false);

    /* quick reachability check of the gateway */
    static const uint8_t zero[4] = {0, 0, 0, 0};
    if(memcmp(us->cfg.gw, zero, 4) != 0 && inst_yield()) {
        uint32_t rtt = 0;
        UsStatus st = us_ping(us, us->cfg.gw, 1, 32, 1000, &rtt, NULL);
        if(st == UsOk) {
            char buf[16];
            nuts_fmt_rtt(buf, sizeof(buf), rtt);
            rep_add("GW ping: %s\n", buf);
            net.gw_rtt_us = rtt;
        } else if(st != UsStopped) {
            rep_add("GW ping: %s\n", us_status_str(st));
            if(np_gw_outside(&net)) rep_add("GW is not in this\nnetwork: check settings\n");
            net.gw_rtt_us = UINT32_MAX;
            net.login = inst_port_login();
            if(net.login) rep_add("The port asks for an\n802.1X login\n");
            ok = false;
        }
    }
    net_send(true);
    inst.result = ok ? NpResultPass : NpResultFail;
}

/* ======================= ping =========================================== */

#define PING_LINES 4

static void task_ping(void) {
    if(!inst_service_ip("Ping")) {
        inst.result = NpResultFail;
        return;
    }
    UStack* us = &inst.us;
    static const uint8_t zero[4] = {0, 0, 0, 0};
    static const uint8_t use_dns[4] = {255, 255, 255, 255};
    uint8_t dst[4];
    /* 0.0.0.0 and 255.255.255.255 are placeholders from the Ping menu */
    if(memcmp(inst.cfg.ping_dst, zero, 4) == 0)
        memcpy(dst, us->cfg.gw, 4);
    else if(memcmp(inst.cfg.ping_dst, use_dns, 4) == 0)
        memcpy(dst, us->cfg.dns[0], 4);
    else
        memcpy(dst, inst.cfg.ping_dst, 4);

    static char lines[PING_LINES][40];
    memset(lines, 0, sizeof(lines));
    uint32_t sent = 0, recv = 0, min = UINT32_MAX, max = 0;
    uint64_t sum = 0, jsum = 0;
    uint32_t prev = 0;
    NpPing r;
    memset(&r, 0, sizeof(r));
    memcpy(r.dst, dst, 4);
    r.vlan = us->vlan;
    r.last_us = UINT32_MAX;
    char b1[16], b2[16], b3[16];

    while(inst_yield()) {
        uint32_t rtt = 0;
        uint8_t ttl = 0;
        uint32_t t0 = hal_ms();
        UsStatus st = us_ping(us, dst, (uint16_t)(sent + 1), 56, 1000, &rtt, &ttl);
        if(st == UsStopped) break;
        sent++;
        memmove(lines[0], lines[1], sizeof(lines[0]) * (PING_LINES - 1));
        char* line = lines[PING_LINES - 1];
        if(st == UsOk) {
            recv++;
            sum += rtt;
            if(rtt < min) min = rtt;
            if(rtt > max) max = rtt;
            if(recv > 1) jsum += rtt > prev ? rtt - prev : prev - rtt;
            prev = rtt;
            nuts_fmt_rtt(b1, sizeof(b1), rtt);
            snprintf(line, sizeof(lines[0]), "#%lu %s ttl %u", (unsigned long)sent, b1, ttl);
        } else {
            snprintf(line, sizeof(lines[0]), "#%lu %s", (unsigned long)sent, us_status_str(st));
        }
        r.sent = sent;
        r.received = recv;
        r.last_us = st == UsOk ? rtt : UINT32_MAX;
        r.min_us = recv ? min : 0;
        r.avg_us = recv ? (uint32_t)(sum / recv) : 0;
        r.max_us = max;
        r.jitter_us = recv > 1 ? (uint32_t)(jsum / (recv - 1u)) : 0;
        if(st == UsOk) r.ttl = ttl;
        if(r.log_n == NP_LOG_N) memmove(r.log, r.log + 1, sizeof(r.log) - sizeof(r.log[0]));
        else r.log_n++;
        uint32_t tens = (rtt + 5u) / 10u;
        r.log[r.log_n - 1u] = st != UsOk ? NP_PING_LOST : tens < NP_PING_LOST ? (uint16_t)tens : NP_PING_LOST - 1u;
        inst_send(NP_EVT_PING, &r, sizeof(r));
        rep_reset();
        rep_add("Ping %u.%u.%u.%u\n", dst[0], dst[1], dst[2], dst[3]);
        rep_add(
            "%lu/%lu ok, %lu%% loss\n",
            (unsigned long)recv,
            (unsigned long)sent,
            (unsigned long)((sent - recv) * 100 / sent));
        if(recv) {
            nuts_fmt_rtt(b1, sizeof(b1), min);
            nuts_fmt_rtt(b2, sizeof(b2), (uint32_t)(sum / recv));
            nuts_fmt_rtt(b3, sizeof(b3), max);
            rep_add("%s/%s/%s\n", b1, b2, b3);
        } else {
            rep_add("-\n");
        }
        for(int i = 0; i < PING_LINES; i++)
            if(lines[i][0]) rep_add("%s\n", lines[i]);
        rep_send_text();
        inst.result = recv ? NpResultPass : NpResultFail;

        /* one ping per second; keep the receive queue drained meanwhile */
        while(hal_ms() - t0 < 1000 && inst_yield()) {
            inst_net_drain(16);
            hal_delay_ms(5);
        }
    }
}

/* ======================= DNS ============================================ */

static void task_dns(void) {
    inst.result = NpResultFail;
    if(!inst_service_ip("DNS")) return;
    UStack* us = &inst.us;
    NpDns r;
    memset(&r, 0, sizeof(r));
    r.vlan = us->vlan;
    for(int i = 0; i < 2; i++)
        if(us->cfg.dns[i][0] && !(r.n && memcmp(r.row[0].ip, us->cfg.dns[i], 4) == 0))
            memcpy(r.row[r.n++].ip, us->cfg.dns[i], 4);
    if(!r.n) {
        rep_say("DNS\nThe network names no\nDNS server.");
        return;
    }
    inst_send(NP_EVT_DNS, &r, sizeof(r));
    uint8_t worst = NpDnsOk;
    char b[16];
    rep_reset();
    rep_add("DNS  " NP_DNS_NAME "\n");
    for(uint8_t i = 0; i < r.n; i++) {
        uint8_t state;
        uint32_t rtt;
        UsStatus st = suite_dns(r.row[i].ip, r.row[i].answer, &state, &rtt);
        if(st == UsStopped) return;
        r.row[i].state = state;
        r.row[i].rtt_us = rtt;
        if(state > worst) worst = state;
        r.done = i + 1u == r.n;
        inst_send(NP_EVT_DNS, &r, sizeof(r));
        add_ip("Server: ", r.row[i].ip);
        rep_add(" %s", np_dns_text(state));
        if(state != NpDnsNoAnswer) {
            nuts_fmt_rtt(b, sizeof(b), rtt);
            rep_add(", %s", b);
        }
        rep_add("\n");
        if(state == NpDnsOk) add_ip(" ", r.row[i].answer);
    }
    rep_send_text();
    /* a server of a closed network answers without knowing the name: neither good nor bad */
    inst.result = worst == NpDnsOk ? NpResultPass : worst == NpDnsNoName ? NpResultInfo : NpResultFail;
}

/* ======================= external IP ==================================== */

static void task_extip(void) {
    inst.result = NpResultFail;
    if(!inst_service_ip("External IP")) return;
    memset(&net, 0, sizeof(net));
    net_fill();
    net.ext_state = 1;
    rep_reset();
    rep_add("External IP\nAsking");
    net_send(false);
    uint8_t ip[4] = {0, 0, 0, 0};
    const char* how = "";
    UsStatus st = us_external_ip(&inst.us, ip, &how);
    if(st == UsStopped) return;
    rep_reset();
    if(st == UsOk)
        rep_add("External IP\n%u.%u.%u.%u\nvia %s\n\n", ip[0], ip[1], ip[2], ip[3], how);
    else
        rep_add("External IP\nFailed: %s\nNo Internet access, or\nUDP 53/19302 blocked.\n\n", us_status_str(st));
    add_ip("Local: ", inst.us.cfg.ip);
    add_ip("GW: ", inst.us.cfg.gw);
    net.ext_state = st == UsOk ? 2 : 3;
    memcpy(net.ext_ip, ip, 4);
    net_send(true);
    if(st == UsOk) inst.result = NpResultPass;
}

/* ======================= sniffer ======================================== */

static void task_sniffer(void) {
    if(!inst_service_link("Sniffer")) {
        inst.result = NpResultFail;
        return;
    }
    talkers_reset(&inst.talkers);
    inst.sniffing = true;
    uint32_t t0 = hal_ms();
    uint32_t last = 0;
    bool first = true;
    char b[12];
    uint32_t prev_bytes = 0;
    static NpTalkers r;
    memset(&r, 0, sizeof(r));

    while(inst_yield()) {
        inst_net_drain(64);
        uint32_t now = hal_ms();
        if(first || now - last >= 1000) {
            first = false;
            last = now;
            const Talkers* t = &inst.talkers;
            r.elapsed_s = (now - t0) / 1000u;
            r.frames = t->frames;
            r.bytes = t->bytes;
            r.ipv4 = t->ipv4;
            r.ipv6 = t->ipv6;
            r.arp = t->arp;
            r.broadcast = t->broadcast;
            r.multicast = t->multicast;
            r.stp = t->stp;
            r.lldp_cdp = t->lldp_cdp;
            r.other = t->other;
            r.vlan_count = t->vlan_count;
            memcpy(r.vlan, t->vlan, sizeof(r.vlan));
            if(r.log_n == 30u) memmove(r.log, r.log + 1, sizeof(r.log) - sizeof(r.log[0]));
            else r.log_n++;
            r.log[r.log_n - 1u] = t->bytes - prev_bytes;
            prev_bytes = t->bytes;
            nuts_fmt_bytes(b, sizeof(b), t->bytes);
            rep_reset();
            rep_add("%lu s  %lu frames  %s\n", (unsigned long)((now - t0) / 1000), (unsigned long)t->frames, b);
            Talker top[NP_TALKER_ROWS];
            size_t n = talkers_top(t, top, NP_TALKER_ROWS);
            r.rows = (uint8_t)n;
            for(size_t i = 0; i < n; i++) {
                memcpy(r.row[i].ip, top[i].ip, 4);
                r.row[i].packets = top[i].packets;
                r.row[i].bytes = top[i].bytes;
            }
            inst_send(NP_EVT_TALKERS, &r, sizeof(r));
            for(size_t i = 0; i < n; i++) {
                nuts_fmt_bytes(b, sizeof(b), top[i].bytes);
                rep_add("%u.%u.%u.%u  %s\n", top[i].ip[0], top[i].ip[1], top[i].ip[2], top[i].ip[3], b);
            }
            if(n == 0) rep_add("(no IPv4 traffic yet)\n");
            rep_add("IPv4 %lu  ARP %lu  IPv6 %lu\n", (unsigned long)t->ipv4, (unsigned long)t->arp, (unsigned long)t->ipv6);
            rep_add(
                "Bcast %lu  Mcast %lu\nSTP %lu  LLDP/CDP %lu\n",
                (unsigned long)t->broadcast,
                (unsigned long)t->multicast,
                (unsigned long)t->stp,
                (unsigned long)t->lldp_cdp);
            if(t->vlan_count) {
                rep_add("VLAN tags:");
                for(uint8_t i = 0; i < t->vlan_count; i++) rep_add(" %u", t->vlan[i]);
                rep_add("\n");
            }
            rep_send_text();
        }
    }
    inst.sniffing = false;
}

/* ======================= loss test ====================================== */
/* Frames out to a Nuts remote peer at the far end of the cable and back again. The far
 * end counts what it receives and writes the count into every frame it returns, so each
 * lost frame is put down to the right direction. At most LOSS_WINDOW frames are in
 * flight, fewer than either board's receive buffers: neither board can be overrun, and
 * every loss is the cable's (or a module's). */

#define LOSS_FRAME      1514
#define LOSS_WINDOW     4
#define LOSS_TIMEOUT_MS 250

/* the IP stack's frame buffers again: no IP test runs meanwhile */
#define loss_tx inst.us.tx
#define loss_rx inst.us.rx

static struct {
    uint8_t peer[6];
    uint32_t session;
    uint32_t sent, back, bad, odd; /* odd: duplicates, or answers to nothing we sent */
    uint32_t oldest; /* oldest frame still in flight */
    uint32_t next_back; /* the next sequence number that may come back */
    uint32_t sent_ms[LOSS_WINDOW], sent_cyc[LOSS_WINDOW];
    uint32_t rtt_max, rtt_n; /* microseconds */
    uint64_t rtt_sum;
    RflHdr far; /* the far end's latest counts */
    bool far_valid;
} loss;

/* One frame from the wire, if any: returns the kind of answer it was (0: none, or not
 * for this run) and its header in `out`. Echoes are counted here. */
static uint8_t loss_take(RflHdr* out) {
    size_t n = hal_mac_rx(loss_rx, US_FRAME_MAX);
    RflHdr h;
    if(!n || !rfl_parse(loss_rx, n, &h) || h.session != loss.session || memcmp(loss_rx, inst.mac, 6) != 0)
        return 0;
    if(h.kind == RflHere) {
        memcpy(loss.peer, loss_rx + 6, 6);
    } else if(memcmp(loss_rx + 6, loss.peer, 6) != 0) {
        return 0;
    } else if(h.kind == RflEcho) {
        loss.far = h;
        loss.far_valid = true;
        if(h.seq >= loss.sent || h.seq < loss.next_back) {
            loss.odd++; /* a point-to-point link does not reorder or duplicate */
            return 0;
        }
        loss.back++;
        if(n != LOSS_FRAME || !rfl_payload_ok(loss_rx, loss_tx, LOSS_FRAME)) loss.bad++;
        if(h.seq >= loss.oldest) { /* still in the window: a round trip */
            uint32_t us = (hal_cycles() - loss.sent_cyc[h.seq % LOSS_WINDOW]) / hal_cycles_per_us();
            if(us > loss.rtt_max) loss.rtt_max = us;
            loss.rtt_sum += us;
            loss.rtt_n++;
            loss.oldest = h.seq + 1; /* anything older is not coming back */
        }
        loss.next_back = h.seq + 1;
    }
    if(out) *out = h;
    return h.kind;
}

/* The oldest frame in flight has had its time: free its place in the window. */
static void loss_expire(void) {
    if(loss.oldest < loss.sent && hal_ms() - loss.sent_ms[loss.oldest % LOSS_WINDOW] > LOSS_TIMEOUT_MS)
        loss.oldest++;
}

static void loss_rate_rtt(uint32_t ms) {
    uint64_t kbit = (uint64_t)loss.back * LOSS_FRAME * 8u / 1000u;
    rep_add("Rate: %lu Mbit/s\n", (unsigned long)(ms ? kbit / ms : 0));
    if(loss.rtt_n) { /* mostly the two boards' own time: not a cable length */
        char avg[12], max[12];
        nuts_fmt_rtt(avg, sizeof(avg), (uint32_t)(loss.rtt_sum / loss.rtt_n));
        nuts_fmt_rtt(max, sizeof(max), loss.rtt_max);
        rep_add("RTT avg: %s\nRTT max: %s\n", avg, max);
    }
}

/* the counts so far; `end` has the final ones only the far end knows */
static void loss_send(uint16_t mbps, uint32_t ms, uint32_t duration, const NpLoss* end) {
    NpLoss r;
    memset(&r, 0, sizeof(r));
    if(end) {
        r = *end;
    } else {
        r.lost_out = loss.oldest - loss.back; /* either way: not known yet */
        r.err_here = r.err_far = -1;
    }
    r.mbps = mbps;
    r.elapsed_s = (uint16_t)(ms / 1000u);
    r.total_s = (uint16_t)(duration / 1000u);
    r.sent = loss.sent;
    r.back = loss.back;
    r.corrupted = loss.bad;
    r.rate_mbit = ms ? (uint32_t)((uint64_t)loss.back * LOSS_FRAME * 8u / 1000u / ms) : 0;
    r.rtt_avg_us = loss.rtt_n ? (uint32_t)(loss.rtt_sum / loss.rtt_n) : 0;
    r.rtt_max_us = loss.rtt_max;
    inst_send(NP_EVT_LOSS, &r, sizeof(r));
    rep_send_text();
}

static void task_loss(void) {
    static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    const char* title = "Packet Loss";
    uint8_t small[RFL_MIN];
    inst.result = NpResultFail;
    if(!inst_module_open(title, false)) return;

    /* the BER settings choose speed and duration; 1G at most (the MAC's speed) */
    uint32_t speeds = inst.cfg.ber_speeds & NP_SPD_UPTO_1G;
    if(!speeds) speeds = NP_SPD_UPTO_1G;
    if(inst.phy_ok && !(speeds & inst.phy.supported)) {
        char want[40];
        nuts_phy_speeds_str(speeds, want, sizeof(want));
        rep_say("%s\nThis module can not do\n%s.", title, want);
        return;
    }
    if(!inst_service_link_at(title, speeds)) goto out;
    uint16_t mbps = inst.link_mbps;
    const char* spd = nuts_phy_speed_name(mbps);

    memset(&loss, 0, sizeof(loss));
    loss.session = hal_random() ^ hal_cycles() ^ hal_ms();

    /* find the far end */
    bool found = false;
    for(int i = 0; i < 10 && !found; i++) {
        rep_say("%s\nLooking for the far end at %s", title, spd);
        rfl_build(small, RFL_MIN, bcast, inst.mac, RflHello, loss.session, 0);
        hal_mac_tx(small, RFL_MIN);
        uint32_t t0 = hal_ms();
        while(!found && hal_ms() - t0 < 300) {
            if(!inst_yield()) goto out;
            found = loss_take(NULL) == RflHere;
        }
    }
    if(!found) {
        rep_reset();
        rep_add(
            "%s  %s\nNo answer from a nuts\nat the far end. Run one\nthere as a remote peer:\non USB-C power, no\nFlipper.\n",
            title,
            spd);
        inst_rep_host_frames();
        rep_send();
        goto out;
    }

    /* our own PHY's error counter, from zero */
    NutsPhyStatus st;
    memset(&st, 0, sizeof(st));
    st.speed = mbps;
    uint32_t e = 0, here_err = 0, drops = 0;
    bool here_valid = inst.phy_ok && nuts_phy_read_errors(&inst.phy, &st, &e);

    rfl_build(loss_tx, LOSS_FRAME, loss.peer, inst.mac, RflTest, loss.session, 0);
    uint32_t duration = (inst.cfg.ber_seconds ? inst.cfg.ber_seconds : 10u) * 1000u;
    uint32_t t0 = hal_ms(), ms = 0, last_ui = 0, last_look = 0, last_yield = 0;
    for(;;) {
        ms = hal_ms() - t0;
        if(ms >= duration) break;
        while(loss.sent - loss.oldest < LOSS_WINDOW) {
            rfl_set_seq(loss_tx, loss.sent);
            if(!hal_mac_tx(loss_tx, LOSS_FRAME)) break;
            loss.sent_ms[loss.sent % LOSS_WINDOW] = hal_ms();
            loss.sent_cyc[loss.sent % LOSS_WINDOW] = hal_cycles();
            loss.sent++;
        }
        if(!loss_take(NULL)) loss_expire();
        if(ms - last_look >= 1000u) {
            last_look = ms;
            uint16_t s = 0;
            if(!bridge_link(&s, NULL) || s != mbps) drops++;
            if(here_valid && nuts_phy_read_errors(&inst.phy, &st, &e)) here_err += e;
        }
        if(ms - last_ui >= 500u) {
            last_ui = ms;
            rep_reset();
            rep_add("%s  %s\n%lu / %lu s\n", title, spd, (unsigned long)(ms / 1000), (unsigned long)(duration / 1000));
            rep_add("Sent: %lu\nBack: %lu\n", (unsigned long)loss.sent, (unsigned long)loss.back);
            rep_add("Lost: %lu\n", (unsigned long)(loss.oldest - loss.back)); /* frames not in flight */
            loss_rate_rtt(ms);
            loss_send(mbps, ms, duration, NULL);
        }
        if(ms - last_yield >= 10u) {
            last_yield = ms;
            if(!inst_yield()) goto out;
        }
    }

    /* the last frames' way back, then the far end's totals */
    uint32_t td = hal_ms();
    while(loss.oldest < loss.sent && hal_ms() - td < 2 * LOSS_TIMEOUT_MS)
        if(!loss_take(NULL)) loss_expire();
    RflHdr tot;
    memset(&tot, 0, sizeof(tot));
    bool have_tot = false;
    for(int i = 0; i < 3 && !have_tot; i++) {
        rfl_build(small, RFL_MIN, loss.peer, inst.mac, RflStatusReq, loss.session, 0);
        hal_mac_tx(small, RFL_MIN);
        uint32_t t1 = hal_ms();
        while(!have_tot && hal_ms() - t1 < 200) have_tot = loss_take(&tot) == RflStatus;
    }
    if(!have_tot && loss.far_valid) tot = loss.far; /* the last echo's counts */

    uint32_t far_rx = tot.far_rx;
    uint32_t lost_out = loss.sent > far_rx ? loss.sent - far_rx : 0;
    uint32_t returned = far_rx > tot.far_txfail ? far_rx - tot.far_txfail : 0;
    uint32_t lost_back = returned > loss.back ? returned - loss.back : 0;
    bool far_err_valid = (tot.flags & RFL_FLAG_ERR_VALID) != 0;

    rep_reset();
    rep_add("%s  %s\n%lu s, %u-byte frames\n", title, spd, (unsigned long)(ms / 1000), LOSS_FRAME);
    rep_add("Sent: %lu\nBack: %lu\n", (unsigned long)loss.sent, (unsigned long)loss.back);
    rep_add("Lost out: %lu\nLost back: %lu\n", (unsigned long)lost_out, (unsigned long)lost_back);
    if(loss.bad) rep_add("Corrupted: %lu\n", (unsigned long)loss.bad);
    if(tot.far_txfail) rep_add("Far send fails: %lu\n", (unsigned long)tot.far_txfail);
    loss_rate_rtt(ms);
    if(here_valid)
        rep_add("PHY errors here: %lu\n", (unsigned long)here_err);
    else
        rep_add("PHY errors here: n/a\n");
    if(far_err_valid)
        rep_add("PHY errors far: %lu\n", (unsigned long)tot.far_err);
    else
        rep_add("PHY errors far: n/a\n");
    if(drops) rep_add("Link drops: %lu\n", (unsigned long)drops);
    if(!have_tot) rep_add("(no totals from the far\nend: from its last echo)\n");
    bool pass = loss.sent && !lost_out && !lost_back && !loss.bad && !drops && !tot.far_txfail &&
                !(here_valid && here_err) && !(far_err_valid && tot.far_err);
    rep_add(pass ? "PASS\n" : "FAIL\n");
    NpLoss r;
    memset(&r, 0, sizeof(r));
    r.done = 1;
    r.lost_out = lost_out;
    r.lost_back = lost_back;
    r.err_here = here_valid ? (int32_t)here_err : -1;
    r.err_far = far_err_valid ? (int32_t)tot.far_err : -1;
    r.drops = drops;
    loss_send(mbps, ms, duration, &r);
    inst.result = pass ? NpResultPass : NpResultFail;

out:
    return; /* the link stays up for the next test */
}

/* ======================= remote peer ==================================== */

/* LEDs say what the far end is doing, in a 2 s cycle:
 *   no module      status: one short flash        link: off
 *   no link        status: on 1 s, off 1 s        link: off
 *   link up        status: 1-4 flashes (1G or less, 2.5G, 5G, 10G)   link: on, and
 *                  flickering while a loss test sends frames through */
static void remote_leds(bool module, bool link, uint16_t mbps, bool busy) {
    uint32_t t = hal_ms() % 2000u;
    bool on;
    if(!module) {
        on = t < 100;
    } else if(!link) {
        on = t < 1000;
    } else {
        uint32_t n = mbps >= 10000 ? 4 : mbps >= 5000 ? 3 : mbps >= 2500 ? 2 : 1;
        on = t < n * 300u && t % 300u < 150u;
    }
    hal_led_status(on);
    hal_led_link(module && link && !(busy && t % 250u < 80u));
}

/* The far end of a loss test (net/reflect.h): frames from the cable go straight back. */
static Reflector rfl;
static PeerSlaveJob slave_job;
static bool remote_path; /* bridge and MAC carry the link (1G or slower) */
static uint16_t remote_mac_mbps;
static bool remote_mac_fdx;
static uint32_t remote_frame_ms; /* last loss-test frame answered */

/* The module PHY's receive errors during a loss test; `zero` starts the count afresh. */
static void remote_errors(bool zero) {
    NutsPhyStatus st;
    memset(&st, 0, sizeof(st));
    st.speed = rfl.mbps;
    uint32_t e = 0;
    rfl.phy_err_valid = inst.phy_ok && nuts_phy_read_errors(&inst.phy, &st, &e);
    if(rfl.phy_err_valid && !zero) rfl.phy_err += e;
}

/* Bridge and MAC follow a link of 1G or slower. A multi-gig link has no path to the
 * MAC: the bridge's serial side stays off then, as in link tests. A multi-gig module
 * only gets one at 1G and below if it switches its data side to SGMII. */
static bool remote_data_path(bool link, uint16_t mbps) {
    if(!link || !inst.bridge_ok || !inst.mac_ok) return false;
    /* faster than this board's own data path: no answers rather than lossy ones, so a
     * loss test from the other end does not count this board's faults as the cable's */
    if(mbps > inst.data_mbps) return false;
    if(inst.phy_ok) {
        if(mbps > 1000) {
            if(nuts_phy_is_c45(&inst.phy)) bridge_serdes_off();
            return false;
        }
        if(!bridge_set_mode(BridgeModeSgmii)) return false;
    }
    uint16_t s = 0;
    bool fdx = true;
    bool up = bridge_link(&s, &fdx) && s != 0;
    if(!up) {
        /* Give YT8531SH SGMII AN a brief window to lock right after mode switch
         * instead of waiting an entire idle poll interval. */
        for(int i = 0; i < 15 && !up; i++) {
            hal_delay_ms(10);
            up = bridge_link(&s, &fdx) && s != 0;
        }
    }
    if(!up) return false;
    if(s != remote_mac_mbps || fdx != remote_mac_fdx) {
        hal_mac_set_speed(s, fdx);
        remote_mac_mbps = s;
        remote_mac_fdx = fdx;
    }
    rfl.mbps = s;
    return true;
}

/* Wait `ms`, answering loss-test frames and Phase 3 peer commands meanwhile. */
static bool remote_serve(uint32_t ms) {
    uint32_t t0 = hal_ms();
    while(inst_yield()) {
        for(int i = 0; remote_path && i < 16; i++) {
            size_t n = hal_mac_rx(inst.us.rx, US_FRAME_MAX);
            if(!n) break;
            size_t a = rfl_answer(&rfl, inst.mac, inst.us.rx, n);
            if(a) {
                if(rfl.fresh) { /* a new session: count PHY errors from here on */
                    rfl.fresh = false;
                    remote_errors(true);
                }
                if(!hal_mac_tx(inst.us.rx, a)) rfl.tx_fail++;
                remote_frame_ms = hal_ms();
                continue;
            }
            /* Not a basic loss frame: check for a Phase 3 RflCmd */
            uint8_t ack[RFL_MIN];
            size_t alen = peer_ctrl_slave_handle(&rfl, inst.us.rx, n, ack, sizeof(ack), &slave_job);
            if(alen) {
                if(!hal_mac_tx(ack, alen)) rfl.tx_fail++;
                remote_frame_ms = hal_ms();
                if(slave_job.pending) return true;
            }
        }
        if(hal_ms() - t0 >= ms) return true;
        if(!remote_path) hal_delay_ms(1);
    }
    return false;
}

static void task_remote(void) {
    bool link = false, renegotiated = false, rfl_inited = false;
    uint32_t down_since = hal_ms();
    uint16_t mbps = 0;
    uint32_t last_look = hal_ms() - 1000u;
    uint8_t host_tries = 0;
    char speeds[40];

    memset(&rfl, 0, sizeof(rfl));
    memset(&slave_job, 0, sizeof(slave_job));
    rfl.ctrl_ver = RFL_CTRL_VER;
    remote_path = false;
    remote_mac_mbps = 0;
    while(inst_yield()) {
        bool module = hal_sfp_present();
        if(module && (!inst.module || !inst.sfp_probed || inst.phy_sleeping)) {
            hal_led_status(true); /* steady while a slow module starts */
            hal_led_link(false);
            link = false;
            remote_path = false;
            rfl_inited = false;
            if(!inst_module_open("Remote", false)) {
                if(!inst_sleep(2000)) break;
                continue;
            }
        }
        if(module && inst.module && !rfl_inited) {
            rfl_inited = true;
            if(inst.phy_ok) {
                /* a multi-gig module: SGMII at 1G and below if it can, for loss tests
                 * and 0x88B5 peer control; multi-gig speeds keep their own data-side setting */
                if(nuts_phy_is_c45(&inst.phy) && nuts_phy_host_sgmii(&inst.phy)) inst.adv_valid = false;
                inst_phy_advertise(NP_SPD_ALL);
                rfl.caps = inst.phy.caps;
                rfl.speeds = (uint16_t)inst.phy.supported;
                rfl.phy_kind = (uint8_t)inst.phy.kind;
            } else {
                bridge_set_mode(BridgeMode1000X);
                rfl.caps = NP_CAP_LINK_OPTICAL | (inst.sfp.has_dom ? NP_CAP_DOM : 0u);
                rfl.speeds = (uint16_t)NP_SPD_1000F;
                rfl.phy_kind = (uint8_t)NutsPhyOptical;
            }
        }
        if(!module && inst.module) {
            inst_forget_module();
            remote_path = false;
            rfl_inited = false;
        }

        bool busy = remote_path && rfl.active && hal_ms() - remote_frame_ms < 1500u;
        uint32_t look_ms = (!link || (mbps <= 1000u && !remote_path)) ? 250u : 1000u;
        if(hal_ms() - last_look >= 1000u && busy) {
            /* a loss test is running: keep the look short (a module's PHY can be slow
             * to read over I2C), just its error counter and the bridge's link */
            last_look = hal_ms();
            remote_errors(false);
            remote_path = bridge_link(NULL, NULL);
            rep_say(
                "Remote\nLink: %s\nLoss test: %lu frames\n",
                nuts_phy_speed_name(rfl.mbps),
                (unsigned long)rfl.rx);
        } else if(hal_ms() - last_look >= look_ms) {
            last_look = hal_ms();
            rep_reset();
            rep_add("Remote\n");
            NutsPhyStatus st;
            memset(&st, 0, sizeof(st));
            bool st_ok = false;
            if(!module) {
                link = false;
                rep_add("No module\n");
            } else if(inst.phy_ok) {
                st_ok = nuts_phy_status(&inst.phy, &st);
                link = st_ok && st.link;
                mbps = link ? st.speed : 0;
            } else {
                bool fdx = true;
                link = inst.bridge_ok && bridge_link(&mbps, &fdx);
            }
            /* the cable link down for 3 s (a cable moved): negotiate afresh once, so the
             * next cable starts from every speed rather than a downshifted one */
            if(link) {
                down_since = hal_ms();
                renegotiated = false;
            } else if(module && inst.module && inst.phy_ok && !renegotiated && hal_ms() - down_since >= 3000u) {
                inst.adv_valid = false;
                inst_phy_advertise(NP_SPD_ALL);
                renegotiated = true;
            }
            remote_path = module && inst.module && remote_data_path(link, mbps);
            /* A module that restarted by itself has lost its data side's setting: links at 1G
             * would come up from then on, but nothing got through. Not without end: a module
             * can have a controller which undoes the setting. */
            if(remote_path) {
                host_tries = 0;
            } else if(module && inst.module && inst.phy_ok && (!link || mbps <= 1000u) && host_tries < 3u &&
                      nuts_phy_host_forgot(&inst.phy)) {
                host_tries++;
                (void)nuts_phy_host_sgmii(&inst.phy);
                inst.adv_valid = false; /* the PHY reads it when a link comes up */
                inst_phy_advertise(NP_SPD_ALL);
                link = false;
            }
            if(module) {
                if(link)
                    rep_add("Link: %s\n", nuts_phy_speed_name(mbps));
                if(link && mbps <= 1000 && mbps > inst.data_mbps) rep_add("Loss tests: 100M only\n");
                if(!link)
                    rep_add("Link: %s\n", st_ok && !st.an_done ? "negotiating" : "down");
                if(st_ok && st.lp_valid) {
                    nuts_phy_speeds_str(st.lp_adv, speeds, sizeof(speeds));
                    rep_add("Partner: %s\n", speeds);
                }
                if(st_ok && link && st.snr_valid) {
                    rep_add("SNR margin dB:\n");
                    for(int i = 0; i < 4; i++) {
                        int v = st.snr_db_x10[i];
                        rep_add(" %s%d.%d", v < 0 ? "-" : "", (v < 0 ? -v : v) / 10, (v < 0 ? -v : v) % 10);
                    }
                    rep_add("\n");
                }
                if(remote_path) {
                    if(rfl.active)
                        rep_add("Loss test: %lu frames\n", (unsigned long)rfl.rx);
                    else
                        rep_add("Loss test: ready\n");
                }
            }
            rep_add(
                hal_usb_power() ? "USB powered: unplug the\nFlipper, it keeps going\n" :
                                  "Needs USB-C power to\nrun without the Flipper\n");
            rep_send();
        }
        remote_leds(module && inst.module, link, mbps, busy);
        inst.ext_mbps = (module && inst.module && link) ? mbps : 0;
        inst.serdes_up = remote_path;
        inst.serdes_bypass = module && inst.module && link && mbps > 1000;
        inst.peer_synced = inst.remote_auto && busy;
        if(!remote_serve(50)) break;
        if(slave_job.pending) {
            peer_ctrl_slave_exec(&slave_job);
            remote_path = false;
            last_look = hal_ms() - 1000u;
        }
    }
    inst.peer_synced = false;
    hal_led_link(false);
    hal_led_status(false);
}

/* ======================= AQR113C advanced Run 1 tasks =================== */

static bool discover_peer_1g(uint8_t peer_mac[6], uint32_t* session_out, RflHdr* here_out, uint32_t wait_ms) {
    static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    uint8_t tx[RFL_MIN];
    uint32_t sess = hal_random() ^ hal_cycles() ^ hal_ms();
    if(!sess) sess = 1u;
    uint32_t t0 = hal_ms(), last_tx = t0 - 300u;
    while(hal_ms() - t0 < wait_ms) {
        if(!inst_yield()) return false;
        uint32_t now = hal_ms();
        if(now - last_tx >= 250u) {
            last_tx = now;
            size_t fn = rfl_build(tx, RFL_MIN, bcast, inst.mac, RflHello, sess, 0);
            if(fn) hal_mac_tx(tx, fn);
        }
        size_t n = hal_mac_rx(inst.us.rx, US_FRAME_MAX);
        if(n) {
            RflHdr h;
            if(rfl_parse(inst.us.rx, n, &h) && h.kind == RflHere && h.session == sess &&
               memcmp(inst.us.rx, inst.mac, 6) == 0) {
                memcpy(peer_mac, inst.us.rx + 6, 6);
                *session_out = sess;
                if(here_out) *here_out = h;
                return true;
            }
        }
        hal_delay_ms(5);
    }
    return false;
}

static void bert_step(const NpBert* so_far) {
    inst_send(NP_EVT_BERT, so_far, sizeof(*so_far));
}

static void task_bert10g(void) {
    const char* title = "10G BERT";
    inst.result = NpResultFail;
    if(!inst_module_open(title, true)) return;
    if(!(inst.phy.caps & NP_CAP_PKTGEN)) {
        rep_say("%s\nRequires an AQR113C\nmodule.", title);
        return;
    }
    if(!inst_service_link_at(title, NP_SPD_UPTO_1G)) return;

    rep_say("%s\nLooking for the far nuts", title);
    uint8_t pmac[6];
    uint32_t sess = 0;
    RflHdr here;
    memset(&here, 0, sizeof(here));
    if(!discover_peer_1g(pmac, &sess, &here, 2500u)) {
        rep_say("%s\nNo remote nuts peer\nfound on 0x88B5.", title);
        return;
    }
    if(!(here.peer_caps & NP_CAP_PKTGEN)) {
        rep_say("%s\nThe far nuts needs an\nAQR113C module too.", title);
        return;
    }
    if(here.peer_ctrl_ver < 2u) {
        rep_say("%s\nThe far nuts needs this\nfirmware version too.", title);
        return;
    }

    bool no_1g = inst.no_1g;
    uint16_t secs = inst.cfg.ber_seconds ? inst.cfg.ber_seconds : 2u;
    uint16_t spds = inst.cfg.ber_speeds ? inst.cfg.ber_speeds : NP_SPD_ALL;
    rep_say("%s\nLinking at top speed", title);

    NpBert r;
    AqrLdpcStats ldpc;
    memset(&ldpc, 0, sizeof(ldpc));
    if(!peer_ctrl_run_bert(pmac, sess, 1u, spds, secs, &r, &ldpc, bert_step)) {
        rep_say("%s\nNo link above 1G.", title);
        return;
    }
    /* what left here is only known at the far end, which can answer at 1G or below */
    rep_say("%s\nAsking the far end", title);
    if(inst_service_link_back(title, no_1g) && discover_peer_1g(pmac, &sess, &here, 5000u))
        (void)peer_ctrl_bert_far(pmac, sess, 1u, &r);
    if(inst.stop) return;

    bool ok = r.sent > 0 && r.sent_back > 0 && np_bert_bad(&r) == 0;
    rep_reset();
    rep_add("%s (%s, %lu ms)\n", title, nuts_phy_speed_name(r.mbps), (unsigned long)r.ms);
    if(r.far_ok) rep_add("Out : %lu  bad: %lu\n", (unsigned long)r.sent, (unsigned long)r.bad_out);
    else rep_add("Out : the far end did not tell\n");
    rep_add("Back: %lu  bad: %lu\n", (unsigned long)r.sent_back, (unsigned long)r.bad_back);
    if(ldpc.good_frames > 0) {
        rep_add("LDPC: %lu good, %lu broken\n", (unsigned long)ldpc.good_frames, (unsigned long)r.ldpc_uncorr);
        rep_add("Avg iter: %u.%03u  >=2: %u.%u%%\n",
                (unsigned)(ldpc.avg_iter_x1000 / 1000u), (unsigned)(ldpc.avg_iter_x1000 % 1000u),
                (unsigned)(ldpc.iter2_pct_x10 / 10u), (unsigned)(ldpc.iter2_pct_x10 % 10u));
    }
    inst.result = !ok ? NpResultFail : r.far_ok ? NpResultPass : NpResultInfo;
    rep_add("%s\n", !ok ? "FAIL" : r.far_ok ? "PASS" : "One way only");
    r.done = 1;
    inst_send(NP_EVT_BERT, &r, sizeof(r));
    rep_send_text();
}

static void xtalk_step(const NpXtalk* x) {
    inst_send(NP_EVT_XTALK, x, sizeof(*x));
}

static void task_rf_sweep(void) {
    const char* title = "Crosstalk";
    inst.result = NpResultFail;
    if(!inst_module_open(title, true)) return;
    if(!(inst.phy.caps & NP_CAP_RF_TONE)) {
        rep_say("%s\nRequires an AQR113C\nmodule.", title);
        return;
    }

    rep_say("%s\nStarting the sweep", title);
    inst_link_gone();
    leds_poll();
    static const uint16_t mhz[NP_XTALK_FREQS] = {10, 25, 50, 75, 100, 150, 200, 250};
    NpXtalk x;
    if(!aqr_next_scan(&inst.phy, mhz, NP_XTALK_FREQS, &x, xtalk_step)) {
        rep_say("%s\nSweep failed.", title);
        return;
    }
    rep_reset();
    rep_add("Crosstalk\n");
    inst.rep_len += suite_xtalk_text(&x, inst.rep + inst.rep_len, sizeof(inst.rep) - inst.rep_len);
    rep_send_text();
    inst.result = NpResultInfo;
}

static void noise_step(const NpNoise* n) {
    inst_send(NP_EVT_NOISE, n, sizeof(*n));
}

static void task_noise_psd(void) {
    const char* title = "Noise";
    inst.result = NpResultFail;
    if(!inst_module_open(title, true)) return;
    if(!(inst.phy.caps & NP_CAP_NOISE_PSD)) {
        rep_say("%s\nRequires an AQR113C\nmodule.", title);
        return;
    }

    rep_say("%s\nListening on 4 pairs", title);
    inst_link_gone();
    leds_poll();
    AqrNoisePsd psd;
    NpNoise view;
    if(!aqr_noise_psd(&inst.phy, false, &psd, &view, noise_step)) {
        rep_say("%s\nNoise read failed.", title);
        return;
    }

    rep_reset();
    rep_add("Noise (transmitter off)\n");
    for(int i = 0; i < 4; i++) {
        rep_add("%c: %u.%u [%d..%d]\n", 'A' + i,
                (unsigned)(psd.rms_x10[i] / 10u), (unsigned)(psd.rms_x10[i] % 10u),
                (int)psd.min_val[i], (int)psd.max_val[i]);
    }
    inst_send(NP_EVT_NOISE, &view, sizeof(view));
    rep_send_text();
    inst.result = NpResultInfo;
}

/* ======================= dispatch ======================================= */

void inst_run_task(uint8_t task) {
    switch(task) {
    case NpTaskSelfTest:
        task_selftest();
        break;
    case NpTaskSfp:
        task_sfp();
        break;
    case NpTaskLink:
        task_link();
        break;
    case NpTaskTdr:
        task_tdr();
        break;
    case NpTaskBer:
        task_ber();
        break;
    case NpTaskBlink:
        task_blink();
        break;
    case NpTaskNeighbor:
        task_neighbor();
        break;
    case NpTaskIp:
        task_ip();
        break;
    case NpTaskPing:
        task_ping();
        break;
    case NpTaskExtIp:
        task_extip();
        break;
    case NpTaskDns:
        task_dns();
        break;
    case NpTaskWatch:
        watch_run();
        break;
    case NpTaskSniffer:
        task_sniffer();
        break;
    case NpTaskBringup:
        task_bringup();
        break;
    case NpTaskRemote:
        task_remote();
        break;
    case NpTaskLoss:
        task_loss();
        break;
    case NpTaskRunAll:
        suite_run_all();
        break;
    case NpTaskBert10g:
        task_bert10g();
        break;
    case NpTaskRfSweep:
        task_rf_sweep();
        break;
    case NpTaskNoisePsd:
        task_noise_psd();
        break;
    case NpTaskLlmDump:
        suite_run_deep();
        break;
    default:
        rep_say("Unknown test %u.\nFirmware too old?", task);
        break;
    }
}
