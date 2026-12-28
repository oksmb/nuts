/* Host-side unit tests for the hardware independent parts of Nuts.
 * Build and run with `make -C tests`. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef SIM_STDIO
#include <fcntl.h>
#include <unistd.h>
#endif

#include "../instrument/inst.h"
#include "../instrument/suite.h"
#include "../instrument/aqr_diag.h"
#include "../nuts/proto/nuts_results.h"
#include "../instrument/peer_ctrl.h"
#include "../instrument/tui.h"
#include "../instrument/watch.h"
#include "../nuts/proto/nuts_report.h"
#include "../nuts/proto/nuts_ranges.h"
#include "../nuts/proto/nuts_options.h"
#include "../instrument/settings.h"
#include "../instrument/term.h"
#include "../instrument/fmt.h"
#include "../instrument/console.h"
#include "../nuts/wch_isp.h"

static int g_fail = 0, g_checks = 0;
#define CHECK(cond)                                                      \
    do {                                                                 \
        g_checks++;                                                      \
        if(!(cond)) {                                                    \
            g_fail++;                                                    \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
        }                                                                \
    } while(0)
#define CHECK_STR(a, b)                                                           \
    do {                                                                          \
        g_checks++;                                                               \
        if(strcmp((a), (b)) != 0) {                                               \
            g_fail++;                                                             \
            printf("  FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); \
        }                                                                         \
    } while(0)
/* `test_main 2/5`: only every fifth test, from the second; the parts can run side by side */
#define RUN(f)                                       \
    do {                                             \
        if(g_test++ % g_parts == g_part - 1) {       \
            inst.stop = false; /* nothing left over from the test before */ \
            inst.remote_auto = false;                \
            printf("%s\n", #f);                      \
            f();                                     \
        }                                            \
    } while(0)

/* ======================= LLDP / CDP ===================================== */

static size_t put_tlv(uint8_t* b, uint8_t type, const void* v, size_t len) {
    b[0] = (uint8_t)((type << 1) | (len >> 8));
    b[1] = (uint8_t)len;
    memcpy(b + 2, v, len);
    return len + 2;
}

/* Cisco's per-VLAN spanning tree frame */
static size_t pvst_frame(uint8_t f[64], bool rapid_forwarding) {
    static const uint8_t h[] = {0x01, 0x00, 0x0C, 0xCC, 0xCC, 0xCD, 0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x00, 0x32,
                                0xAA, 0xAA, 0x03, 0x00, 0x00, 0x0C, 0x01, 0x0B, 0x00, 0x00, 0x00, 0x00, 0x00};
    memset(f, 0, 64);
    memcpy(f, h, sizeof(h));
    if(rapid_forwarding) f[24] = f[25] = 2, f[26] = 0x3C;
    return 64;
}

/* a switch port with everything LLDP can say; returns the frame's length */
static size_t lldp_frame(uint8_t f[400]) {
    size_t n = 0;
    static const uint8_t dst[6] = {0x01, 0x80, 0xC2, 0x00, 0x00, 0x0E};
    static const uint8_t src[6] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55};
    memcpy(f, dst, 6);
    memcpy(f + 6, src, 6);
    f[12] = 0x88;
    f[13] = 0xCC;
    n = 14;
    static const uint8_t chassis[] = {4, 0x00, 0x11, 0x22, 0x33, 0x44, 0x00};
    n += put_tlv(f + n, 1, chassis, sizeof(chassis));
    n += put_tlv(f + n, 2, "\x05Gi1/0/24", 9);
    n += put_tlv(f + n, 3, "\x00\x78", 2);
    n += put_tlv(f + n, 4, "Desk 4-17", 9);
    n += put_tlv(f + n, 5, "sw-floor2.example", 17);
    n += put_tlv(f + n, 6, "Acme OS 15.2\nline two", 21);
    static const uint8_t mgmt[] = {5, 1, 10, 20, 30, 2, 2, 0, 0, 0, 1, 0};
    n += put_tlv(f + n, 8, mgmt, sizeof(mgmt));
    static const uint8_t pvid[] = {0x00, 0x80, 0xC2, 1, 0x00, 0x2A};
    n += put_tlv(f + n, 127, pvid, sizeof(pvid));
    static const uint8_t vname[] = {0x00, 0x80, 0xC2, 3, 0x00, 0x2A, 5, 'U', 's', 'e', 'r', 's'};
    n += put_tlv(f + n, 127, vname, sizeof(vname));
    static const uint8_t macphy[] = {0x00, 0x12, 0x0F, 1, 0x03, 0x6C, 0x01, 0x00, 0x1E};
    n += put_tlv(f + n, 127, macphy, sizeof(macphy));
    static const uint8_t poe[] = {0x00, 0x12, 0x0F, 2, 0x07, 0x01, 0x05, 0x00, 0x00, 0xFF, 0x01, 0x2C};
    n += put_tlv(f + n, 127, poe, sizeof(poe));
    static const uint8_t med[] = {0x00, 0x12, 0xBB, 2, 1, 0x40, 0xC8 << 1 & 0xFF, 0x00};
    (void)med;
    /* voice policy: tagged, VLAN 200, prio 5, dscp 46 */
    uint32_t pol = (1u << 22) | (200u << 9) | (5u << 6) | 46u;
    uint8_t medp[] = {0x00, 0x12, 0xBB, 2, 1, (uint8_t)(pol >> 16), (uint8_t)(pol >> 8), (uint8_t)pol};
    n += put_tlv(f + n, 127, medp, sizeof(medp));
    n += put_tlv(f + n, 0, "", 0);
    return n;
}

static void test_lldp(void) {
    uint8_t f[400];
    size_t n = lldp_frame(f);
    Neighbor nb;
    CHECK(neighbor_parse_frame(f, n, &nb));
    CHECK(nb.proto == NeighborProtoLldp);
    CHECK_STR(nb.chassis, "00:11:22:33:44:00");
    CHECK_STR(nb.port_id, "Gi1/0/24");
    CHECK_STR(nb.port_desc, "Desk 4-17");
    CHECK_STR(nb.sys_name, "sw-floor2.example");
    CHECK_STR(nb.platform, "Acme OS 15.2");
    CHECK(nb.has_mgmt_ip && nb.mgmt_ip[0] == 10 && nb.mgmt_ip[3] == 2);
    CHECK(nb.vlan == 42);
    CHECK_STR(nb.vlan_name, "Users");
    /* a switch that names only some other VLAN (seen on an H3C) and has power set aside for
     * a port whose supply is off */
    for(size_t i = 14; i + 12 < n; i++) {
        if(f[i] == 0x80 && f[i + 1] == 0xC2 && f[i + 2] == 3) f[i + 4] = 1;
        if(f[i] == 0x12 && f[i + 1] == 0x0F && f[i + 2] == 2) f[i + 3] = 0x03;
    }
    Neighbor other;
    CHECK(neighbor_parse_frame(f, n, &other) && other.vlan == 42 && other.vlan_name[0] == 0);
    CHECK(other.has_poe && !other.poe_enabled && other.poe_allocated_dw == 300);
    n = lldp_frame(f);
    CHECK(nb.voice_vlan == 200);
    CHECK(nb.ttl == 120);
    CHECK(nb.has_macphy && nb.autoneg_enabled && nb.mau_type == 30);
    CHECK_STR(neighbor_mau_str(nb.mau_type), "1000BASE-T FD");
    CHECK(nb.has_poe && nb.poe_pse && nb.poe_enabled && nb.poe_class == 4);
    CHECK(nb.poe_type == 2 && nb.poe_allocated_dw == 300);

    /* truncated frame must not crash and must not be accepted as complete */
    for(size_t cut = 14; cut < n; cut += 3) {
        Neighbor tmp;
        neighbor_parse_frame(f, cut, &tmp);
    }
    CHECK(!neighbor_parse_frame(f, 20, &nb));

    /* same frame with an 802.1Q tag in front */
    uint8_t tagged[404];
    memcpy(tagged, f, 12);
    tagged[12] = 0x81;
    tagged[13] = 0x00;
    tagged[14] = 0x00;
    tagged[15] = 0x07;
    memcpy(tagged + 16, f + 12, n - 12);
    CHECK(neighbor_parse_frame(tagged, n + 4, &nb));
    CHECK_STR(nb.port_id, "Gi1/0/24");
}

static size_t put_cdp(uint8_t* b, uint16_t type, const void* v, size_t len) {
    b[0] = (uint8_t)(type >> 8);
    b[1] = (uint8_t)type;
    b[2] = (uint8_t)((len + 4) >> 8);
    b[3] = (uint8_t)(len + 4);
    memcpy(b + 4, v, len);
    return len + 4;
}

static void test_cdp(void) {
    uint8_t f[400];
    static const uint8_t hdr[] = {0x01, 0x00, 0x0C, 0xCC, 0xCC, 0xCC, 0x00, 0x1B, 0x54, 0x01,
                                  0x02, 0x03, 0x00, 0x00, 0xAA, 0xAA, 0x03, 0x00, 0x00, 0x0C,
                                  0x20, 0x00};
    memcpy(f, hdr, sizeof(hdr));
    size_t n = sizeof(hdr);
    f[n++] = 2; /* version */
    f[n++] = 180; /* ttl */
    f[n++] = 0;
    f[n++] = 0;
    n += put_cdp(f + n, 0x0001, "core-sw1.lab", 12);
    static const uint8_t addr[] = {0, 0, 0, 1, 1, 1, 0xCC, 0, 4, 192, 168, 10, 1};
    n += put_cdp(f + n, 0x0002, addr, sizeof(addr));
    n += put_cdp(f + n, 0x0003, "GigabitEthernet1/0/7", 20);
    n += put_cdp(f + n, 0x0005, "Cisco IOS Software, C2960X\nmore", 31);
    n += put_cdp(f + n, 0x0006, "cisco WS-C2960X-24PS-L", 22);
    n += put_cdp(f + n, 0x000A, "\x00\x64", 2);
    n += put_cdp(f + n, 0x000B, "\x01", 1);
    n += put_cdp(f + n, 0x000E, "\x01\x00\x96", 3);
    static const uint8_t pwr[] = {0, 1, 0, 1, 0x00, 0x00, 0x3C, 0x28};
    n += put_cdp(f + n, 0x001A, pwr, sizeof(pwr));
    /* 802.3 length field */
    f[12] = (uint8_t)((n - 14) >> 8);
    f[13] = (uint8_t)(n - 14);

    Neighbor nb;
    CHECK(neighbor_parse_frame(f, n, &nb));
    CHECK(nb.proto == NeighborProtoCdp);
    CHECK_STR(nb.sys_name, "core-sw1.lab");
    CHECK_STR(nb.port_id, "GigabitEthernet1/0/7");
    CHECK_STR(nb.platform, "cisco WS-C2960X-24PS-L");
    CHECK_STR(nb.software, "Cisco IOS Software, C2960X");
    CHECK(nb.vlan == 100);
    CHECK(nb.voice_vlan == 150);
    CHECK(nb.duplex == 1);
    CHECK(nb.has_mgmt_ip && nb.mgmt_ip[0] == 192 && nb.mgmt_ip[3] == 1);
    CHECK(nb.has_poe && nb.poe_available_mw == 15400);
    CHECK(nb.ttl == 180);
    /* a switch that speaks both: LLDP first, the model from CDP */
    uint8_t lf[400];
    Neighbor two;
    CHECK(neighbor_parse_frame(lf, lldp_frame(lf), &two));
    two.voice_vlan = 0;
    neighbor_merge(&two, &nb);
    CHECK_STR(neighbor_proto_name(&two), "LLDP + CDP");
    CHECK_STR(neighbor_proto_name(&nb), "CDP");
    CHECK_STR(two.sys_name, "sw-floor2.example");
    CHECK_STR(two.platform, "cisco WS-C2960X-24PS-L");
    CHECK_STR(two.software, "Acme OS 15.2");
    CHECK(two.vlan == 42 && two.voice_vlan == 150 && two.duplex == 1 && two.poe_allocated_dw == 300);

    for(size_t cut = 14; cut < n; cut += 5) {
        Neighbor tmp;
        neighbor_parse_frame(f, cut, &tmp);
    }

    /* an ordinary IP frame is neither */
    uint8_t ipf[60] = {0};
    ipf[12] = 0x08;
    CHECK(!neighbor_parse_frame(ipf, sizeof(ipf), &nb));
}

/* ======================= talkers ======================================== */

static size_t mk_ip_frame(uint8_t* f, const uint8_t src[4], const uint8_t dst[4], size_t len) {
    memset(f, 0, len);
    f[0] = 0x02;
    f[12] = 0x08;
    f[13] = 0x00;
    f[14] = 0x45;
    memcpy(f + 26, src, 4);
    memcpy(f + 30, dst, 4);
    return len;
}

static void test_talkers(void) {
    Talkers t;
    talkers_reset(&t);
    uint8_t f[1514];
    uint8_t a[4] = {10, 0, 0, 5}, b[4] = {10, 0, 0, 1}, bc[4] = {255, 255, 255, 255};

    for(int i = 0; i < 50; i++) talkers_feed(&t, f, mk_ip_frame(f, a, b, 1000));
    for(int i = 0; i < 10; i++) talkers_feed(&t, f, mk_ip_frame(f, b, bc, 100));
    /* a crowd of one-packet hosts must not push out the heavy hitters */
    for(int i = 0; i < 200; i++) {
        uint8_t s[4] = {172, 16, (uint8_t)(i / 200), (uint8_t)(i + 1)};
        talkers_feed(&t, f, mk_ip_frame(f, s, bc, 64));
    }
    Talker top[4];
    size_t n = talkers_top(&t, top, 4);
    CHECK(n == 4);
    /* 10.0.0.1 took part in both flows, so it leads on bytes */
    CHECK(memcmp(top[0].ip, b, 4) == 0);
    CHECK(memcmp(top[1].ip, a, 4) == 0);
    CHECK(top[1].packets == 50 && top[1].bytes == 50000);
    CHECK(t.ipv4 == 260);
    CHECK(t.frames == 260);

    /* ARP broadcast, tagged frame, STP */
    uint8_t arp[60] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    arp[12] = 0x08;
    arp[13] = 0x06;
    talkers_feed(&t, arp, 60);
    CHECK(t.arp == 1 && t.broadcast == 1);
    uint8_t tag[64] = {0};
    tag[12] = 0x81;
    tag[14] = 0x00;
    tag[15] = 0x2A;
    tag[16] = 0x86;
    tag[17] = 0xDD;
    talkers_feed(&t, tag, 64);
    talkers_feed(&t, tag, 64);
    CHECK(t.vlan_count == 1 && t.vlan[0] == 42 && t.ipv6 == 2);
    uint8_t stp[60] = {0x01, 0x80, 0xC2, 0, 0, 0};
    stp[13] = 38;
    stp[14] = 0x42;
    stp[15] = 0x42;
    talkers_feed(&t, stp, 60);
    CHECK(t.stp == 1 && t.multicast == 1);
    uint8_t pv[64];
    size_t pn = pvst_frame(pv, false);
    talkers_feed(&t, pv, pn); /* the per-VLAN kind counts as well */
    CHECK(t.stp == 2 && t.other == 0 && t.lldp_cdp == 0);

    /* what a frame says about the switch port */
    CHECK(port_frame(pv, pn, 0) == PortFrameStp && port_frame(stp, 60, 0) == PortFrameStp);
    pn = pvst_frame(pv, true);
    CHECK(port_frame(pv, pn, 0) == PortFrameOpen);
    CHECK(port_frame(arp, 60, 0) == PortFrameOpen && port_frame(tag, 64, 0) == PortFrameNone);
    uint8_t keep[60] = {0};
    keep[12] = 0x90; /* the switch's loop check */
    CHECK(port_frame(keep, 60, 0) == PortFrameNone && port_frame(arp, 10, 0) == PortFrameNone);
    uint8_t lf[400];
    CHECK(port_frame(lf, lldp_frame(lf), 0) == PortFrameNone);

    /* the subnet's own broadcast address is nobody */
    talkers_reset(&t);
    uint8_t net[4] = {10, 0, 0, 255};
    size_t len = mk_ip_frame(f, a, net, 100);
    memset(f, 0xFF, 6);
    talkers_feed(&t, f, len);
    CHECK(talkers_top(&t, top, 4) == 1 && memcmp(top[0].ip, a, 4) == 0 && t.broadcast == 1);
}

/* ======================= micro stack ==================================== */

/* A tiny simulated LAN: gateway 192.168.7.1 that is DHCP server, answers ARP
 * and ping, and forwards DNS/STUN to canned Internet hosts. */
typedef struct {
    uint8_t q[8][1600];
    size_t qlen[8];
    int head, tail;
    uint32_t now;
    uint32_t now_calls;
    uint32_t cycles;
    uint8_t client_mac[6];
    int discover_seen, request_seen, arp_seen, tap_frames;
    bool drop_opendns;
    bool nak;
    bool silent;
    uint16_t vlan; /* the network lives in this tagged VLAN; untagged frames get nothing */
    uint8_t dns_rcode; /* how the resolvers answer, 0: with an address */
    bool dns_dead;
    bool login; /* the port wants an 802.1X login: nothing passes, EAPOL-Start is answered */
    int login_asks;
    /* a Nuts remote peer at the far end of the cable (loss test), running the real
     * reflector code; every n-th test frame lost on the way out / back, every n-th
     * one corrupted on the way back, a far PHY error every n-th frame */
    bool peer;
    Reflector peer_r;
    uint32_t peer_drop_out, peer_drop_back, peer_corrupt, peer_err_every;
    uint32_t peer_out_n, peer_back_n, peer_dropped_out, peer_dropped_back, peer_corrupted;
    uint32_t peer_cmds;
    RflCmdPayload peer_last_cmd;
    uint8_t peer_tag; /* of its last BERT */
    uint32_t peer_count[RflCounts]; /* and what it counted */
    bool peer_no_count;
    /* reflector frames the board sent with no peer simulated (the board as the far end) */
    uint8_t rfl_out[8][128];
    size_t rfl_out_len[8];
    int rfl_out_n;
} Sim;

static const uint8_t sim_gw_mac[6] = {0x00, 0xAA, 0xBB, 0xCC, 0xDD, 0x01};
static const uint8_t sim_gw_ip[4] = {192, 168, 7, 1};
static const uint8_t sim_lease_ip[4] = {192, 168, 7, 50};
static const uint8_t sim_public_ip[4] = {203, 0, 113, 77};
static const uint8_t sim_peer_mac[6] = {0x02, 0x4E, 0x55, 0x77, 0x77, 0x01};

static void w16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}
static uint16_t r16(const uint8_t* p) {
    return (uint16_t)((p[0] << 8) | p[1]);
}

static void sim_push(Sim* s, const uint8_t* f, size_t len) {
    if(s->vlan && r16(f + 12) != 0x888E) {
        memcpy(s->q[s->tail], f, 12);
        w16(s->q[s->tail] + 12, 0x8100);
        w16(s->q[s->tail] + 14, (uint16_t)(0xA000u | s->vlan)); /* with a priority */
        memcpy(s->q[s->tail] + 16, f + 12, len - 12);
        len += 4;
    } else {
        memcpy(s->q[s->tail], f, len);
    }
    s->qlen[s->tail] = len;
    s->tail = (s->tail + 1) % 8;
}

static void sim_udp_reply(
    Sim* s,
    const uint8_t* rq,
    const uint8_t src_ip[4],
    const uint8_t dst_ip[4],
    bool bcast,
    const uint8_t* payload,
    size_t len) {
    uint8_t f[600] = {0};
    static const uint8_t bc[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    memcpy(f, bcast ? bc : s->client_mac, 6);
    memcpy(f + 6, sim_gw_mac, 6);
    f[12] = 0x08;
    uint8_t* ip = f + 14;
    ip[0] = 0x45;
    w16(ip + 2, (uint16_t)(28 + len));
    ip[8] = 57;
    ip[9] = 17;
    memcpy(ip + 12, src_ip, 4);
    memcpy(ip + 16, dst_ip, 4);
    uint8_t* udp = ip + 20;
    memcpy(udp, rq + 14 + 20 + 2, 2); /* swap ports */
    memcpy(udp + 2, rq + 14 + 20, 2);
    w16(udp + 4, (uint16_t)(8 + len));
    memcpy(udp + 8, payload, len);
    sim_push(s, f, 42 + len);
}

static uint8_t sim_peer_frame[1600];

static bool sim_reflector(Sim* s, const uint8_t* f, size_t len) {
    if(!s->peer) {
        int i = s->rfl_out_n++ % 8;
        memcpy(s->rfl_out[i], f, len < sizeof(s->rfl_out[i]) ? len : sizeof(s->rfl_out[i]));
        s->rfl_out_len[i] = len;
        return true;
    }
    RflHdr h;
    bool test = rfl_parse(f, len, &h) && h.kind == RflTest;
    if(test && s->peer_drop_out && ++s->peer_out_n % s->peer_drop_out == 0) {
        s->peer_dropped_out++;
        return true;
    }
    memcpy(sim_peer_frame, f, len);
    size_t n = rfl_answer(&s->peer_r, sim_peer_mac, sim_peer_frame, len);
    if(!n) {
        /* Phase 3 RflCmd handling on simulated peer */
        RflHdr ch;
        RflCmdPayload cmd;
        if(s->peer_r.ctrl_ver >= 1 && rfl_parse_cmd(f, len, &ch, &cmd) &&
           memcmp(f, sim_peer_mac, 6) == 0 && s->peer_r.active && ch.session == s->peer_r.session) {
            s->peer_cmds++;
            s->peer_last_cmd = cmd;
            RflAckPayload ack;
            memset(&ack, 0, sizeof(ack));
            ack.op = cmd.op;
            ack.status = RflAckOk;
            ack.aux16 = 455; /* 45.5 C */
            ack.caps = s->peer_r.caps;
            ack.speeds = s->peer_r.speeds;
            ack.link_mbps = s->peer_r.mbps ? s->peer_r.mbps : 1000;
            if(cmd.op == RflOpTraffic) s->peer_tag = cmd.arg0;
            if(cmd.op == RflOpCount) {
                ack.status = s->peer_no_count ? RflAckFailed : RflAckOk;
                ack.aux16 = s->peer_tag;
                ack.caps = s->peer_count[cmd.arg0];
            }
            size_t al = rfl_build_ack(sim_peer_frame, sizeof(sim_peer_frame), f + 6, sim_peer_mac,
                                      ch.session, ch.seq, &ack);
            if(al) sim_push(s, sim_peer_frame, al);
        }
        return true;
    }
    if(test && s->peer_err_every && s->peer_r.rx % s->peer_err_every == 0) s->peer_r.phy_err++;
    if(test && s->peer_drop_back && ++s->peer_back_n % s->peer_drop_back == 0) {
        s->peer_dropped_back++;
        return true;
    }
    if(test && s->peer_corrupt && s->peer_r.rx % s->peer_corrupt == 0) {
        sim_peer_frame[RFL_HDR + 100] ^= 0x04;
        s->peer_corrupted++;
    }
    sim_push(s, sim_peer_frame, n);
    return true;
}

static bool sim_tx(void* ctx, const uint8_t* f, size_t len) {
    Sim* s = ctx;
    if(len < 60) return false; /* stack must pad */
    memcpy(s->client_mac, f + 6, 6);
    if(r16(f + 12) == RFL_ETHERTYPE) return sim_reflector(s, f, len);
    if(s->login) {
        if(r16(f + 12) != 0x888E || f[15] != 1) return true;
        s->login_asks++;
        uint8_t r[60] = {0};
        memcpy(r, f + 6, 6);
        memcpy(r + 6, sim_gw_mac, 6);
        w16(r + 12, 0x888E);
        r[14] = 2;
        r[17] = 5; /* an EAP packet of 5 bytes: request, identity */
        r[18] = 1;
        r[21] = 5;
        r[22] = 1;
        sim_push(s, r, 60);
        return true;
    }
    if(s->silent) return true;
    uint8_t bare[1600];
    if(s->vlan || r16(f + 12) == 0x8100) {
        if(r16(f + 12) != 0x8100 || r16(f + 14) != s->vlan || len < 64) return true;
        memcpy(bare, f, 12);
        memcpy(bare + 12, f + 16, len - 16);
        f = bare;
        len -= 4;
    }
    uint16_t et = r16(f + 12);
    if(et == 0x0806) {
        const uint8_t* a = f + 14;
        if(r16(a + 6) == 1 && memcmp(a + 24, sim_gw_ip, 4) == 0) {
            s->arp_seen++;
            uint8_t r[60] = {0};
            memcpy(r, f + 6, 6);
            memcpy(r + 6, sim_gw_mac, 6);
            r[12] = 0x08;
            r[13] = 0x06;
            uint8_t* o = r + 14;
            w16(o, 1);
            w16(o + 2, 0x0800);
            o[4] = 6;
            o[5] = 4;
            w16(o + 6, 2);
            memcpy(o + 8, sim_gw_mac, 6);
            memcpy(o + 14, sim_gw_ip, 4);
            memcpy(o + 18, a + 8, 6);
            memcpy(o + 24, a + 14, 4);
            sim_push(s, r, 60);
        }
        return true;
    }
    if(et != 0x0800) return true;
    const uint8_t* ip = f + 14;
    /* every IP frame we send must carry a valid header checksum */
    if(us_checksum(ip, 20, 0) != 0) {
        printf("  bad IP checksum from stack\n");
        g_fail++;
    }
    const uint8_t* dst = ip + 16;
    if(ip[9] == 1 && ip[20] == 8) {
        /* echo: the gateway and 8.8.8.8 answer, others do not */
        static const uint8_t g8[4] = {8, 8, 8, 8};
        if(memcmp(dst, sim_gw_ip, 4) != 0 && memcmp(dst, g8, 4) != 0) return true;
        uint8_t r[1600];
        memcpy(r, f, len);
        memcpy(r, f + 6, 6);
        memcpy(r + 6, sim_gw_mac, 6);
        memcpy(r + 14 + 12, dst, 4);
        memcpy(r + 14 + 16, ip + 12, 4);
        r[14 + 8] = memcmp(dst, sim_gw_ip, 4) == 0 ? 64 : 117;
        r[14 + 20] = 0;
        s->cycles += 640; /* 10 us at 64 cycles/us */
        sim_push(s, r, len);
        return true;
    }
    if(ip[9] != 17) return true;
    const uint8_t* udp = ip + 20;
    uint16_t dport = r16(udp + 2);
    const uint8_t* pl = udp + 8;
    size_t pl_len = (size_t)r16(udp + 4) - 8;
    /* UDP checksum must verify */
    {
        uint32_t sum = 17u + r16(udp + 4);
        sum += r16(ip + 12) + r16(ip + 14) + r16(ip + 16) + r16(ip + 18);
        if(us_checksum(udp, r16(udp + 4), sum) != 0) {
            printf("  bad UDP checksum from stack\n");
            g_fail++;
        }
    }

    if(dport == 67) {
        uint8_t type = 0;
        for(size_t o = 240; o + 2 < pl_len;) {
            if(pl[o] == 255) break;
            if(pl[o] == 53) type = pl[o + 2];
            o += 2u + pl[o + 1];
        }
        uint8_t r[300] = {0};
        r[0] = 2;
        r[1] = 1;
        r[2] = 6;
        memcpy(r + 4, pl + 4, 4);
        memcpy(r + 16, sim_lease_ip, 4);
        memcpy(r + 28, pl + 28, 6);
        static const uint8_t magic[4] = {0x63, 0x82, 0x53, 0x63};
        memcpy(r + 236, magic, 4);
        uint8_t* o = r + 240;
        *o++ = 53;
        *o++ = 1;
        if(type == 1) {
            s->discover_seen++;
            /* first DISCOVER is lost to exercise the retransmit path */
            if(s->discover_seen == 1) return true;
            *o++ = 2;
        } else {
            s->request_seen++;
            *o++ = s->nak ? 6 : 5;
        }
        static const uint8_t opts[] = {1,  4, 255, 255, 255, 0,   3,   4,   192, 168, 7,  1,
                                       6,  8, 192, 168, 7,   1,   9,   9,   9,   9,   51, 4,
                                       0,  1, 0x51, 0x80, 54, 4,  192, 168, 7,   1,   15, 9,
                                       'l', 'a', 'b', '.', 'l',  'o', 'c', 'a', 'l', 255};
        memcpy(o, opts, sizeof(opts));
        static const uint8_t bcip[4] = {255, 255, 255, 255};
        sim_udp_reply(s, f, sim_gw_ip, bcip, true, r, 300);
        return true;
    }
    if(dport == 53) {
        static const uint8_t opendns[4] = {208, 67, 222, 222};
        static const uint8_t gns[4] = {216, 239, 32, 10};
        if((memcmp(dst, opendns, 4) == 0 && s->drop_opendns) || s->dns_dead) return true;
        uint8_t r[300];
        memcpy(r, pl, pl_len);
        w16(r + 2, (uint16_t)(0x8180 | s->dns_rcode));
        if(s->dns_rcode) {
            sim_udp_reply(s, f, dst, ip + 12, false, r, pl_len);
            return true;
        }
        w16(r + 6, 1);
        size_t o = pl_len;
        r[o++] = 0xC0;
        r[o++] = 0x0C;
        uint16_t qtype = r16(pl + pl_len - 4);
        w16(r + o, qtype);
        w16(r + o + 2, 1);
        memset(r + o + 4, 0, 4);
        o += 8;
        if(qtype == 16 && memcmp(dst, gns, 4) == 0) {
            const char* txt = "203.0.113.77";
            w16(r + o, (uint16_t)(strlen(txt) + 1));
            r[o + 2] = (uint8_t)strlen(txt);
            memcpy(r + o + 3, txt, strlen(txt));
            o += 3 + strlen(txt);
        } else {
            w16(r + o, 4);
            /* local resolver hands out the STUN server, OpenDNS our address */
            static const uint8_t stun_srv[4] = {74, 125, 250, 129};
            memcpy(r + o + 2, memcmp(dst, opendns, 4) == 0 ? sim_public_ip : stun_srv, 4);
            o += 6;
        }
        sim_udp_reply(s, f, dst, ip + 12, false, r, o);
        return true;
    }
    if(dport == 19302) {
        uint8_t r[32];
        w16(r, 0x0101);
        w16(r + 2, 12);
        memcpy(r + 4, pl + 4, 16);
        w16(r + 20, 0x0020);
        w16(r + 22, 8);
        r[24] = 0;
        r[25] = 1;
        w16(r + 26, 0x1234 ^ 0x2112);
        r[28] = sim_public_ip[0] ^ 0x21;
        r[29] = sim_public_ip[1] ^ 0x12;
        r[30] = sim_public_ip[2] ^ 0xA4;
        r[31] = sim_public_ip[3] ^ 0x42;
        sim_udp_reply(s, f, dst, ip + 12, false, r, 32);
        return true;
    }
    return true;
}

static size_t sim_rx(void* ctx, uint8_t* buf, size_t max) {
    Sim* s = ctx;
    if(s->head == s->tail) return 0;
    size_t n = s->qlen[s->head];
    if(n > max) n = max;
    memcpy(buf, s->q[s->head], n);
    s->head = (s->head + 1) % 8;
    return n;
}
static uint32_t sim_now(void* ctx) {
    /* Time also passes while the stack busy-polls: 1 ms every 16 calls. */
    Sim* s = ctx;
    if((++s->now_calls & 15) == 0) s->now++;
    return s->now;
}
static uint32_t sim_cycles(void* ctx) {
    return ((Sim*)ctx)->cycles;
}
static void sim_idle(void* ctx, uint32_t ms) {
    ((Sim*)ctx)->now += ms;
    ((Sim*)ctx)->cycles += ms * 64000u;
}
static void sim_tap(void* ctx, const uint8_t* f, size_t len) {
    (void)f;
    (void)len;
    ((Sim*)ctx)->tap_frames++;
}

static UStack g_us;

static void test_ustack(void) {
    Sim sim;
    memset(&sim, 0, sizeof(sim));
    UsDriver drv = {
        .tx = sim_tx,
        .rx = sim_rx,
        .now_ms = sim_now,
        .cycles = sim_cycles,
        .cycles_per_us = 64,
        .idle = sim_idle,
        .tap = sim_tap,
        .ctx = &sim,
    };
    static const uint8_t mac[6] = {0x02, 0x4E, 0x55, 0x54, 0x53, 0x01};
    UStack* us = &g_us;
    us_init(us, &drv, mac, 12345);

    /* no config yet */
    uint32_t rtt = 0;
    uint8_t ttl = 0;
    CHECK(us_ping(us, sim_gw_ip, 1, 32, 500, &rtt, &ttl) == UsNoConfig);

    /* DHCP, including one lost DISCOVER */
    CHECK(us_dhcp(us, 10000) == UsOk);
    CHECK(sim.discover_seen == 2 && sim.request_seen == 1);
    CHECK(us->cfg.valid && us->cfg.from_dhcp);
    CHECK(memcmp(us->cfg.ip, sim_lease_ip, 4) == 0);
    CHECK(us->cfg.mask[2] == 255 && us->cfg.mask[3] == 0);
    CHECK(memcmp(us->cfg.gw, sim_gw_ip, 4) == 0);
    CHECK(us->cfg.dns[1][0] == 9);
    CHECK(us->cfg.lease_s == 86400);
    CHECK_STR(us->cfg.domain, "lab.local");
    CHECK(sim.tap_frames >= 2);

    /* ping the gateway (on-link) and a remote host (via gateway MAC) */
    CHECK(us_ping(us, sim_gw_ip, 1, 32, 500, &rtt, &ttl) == UsOk);
    CHECK(ttl == 64);
    CHECK(rtt == 10);
    CHECK(sim.arp_seen == 1);
    static const uint8_t g8[4] = {8, 8, 8, 8};
    CHECK(us_ping(us, g8, 2, 1400, 500, &rtt, &ttl) == UsOk);
    CHECK(ttl == 117);
    CHECK(sim.arp_seen == 1); /* gateway MAC came from the cache */
    static const uint8_t dead[4] = {8, 8, 4, 4};
    CHECK(us_ping(us, dead, 3, 32, 300, &rtt, &ttl) == UsTimeout);
    static const uint8_t nohost[4] = {192, 168, 7, 99};
    CHECK(us_ping(us, nohost, 4, 32, 300, &rtt, &ttl) == UsNoRoute);

    /* external address: OpenDNS, then the fallbacks */
    uint8_t ext[4] = {0};
    const char* how = "";
    CHECK(us_external_ip(us, ext, &how) == UsOk);
    CHECK(memcmp(ext, sim_public_ip, 4) == 0);
    CHECK_STR(how, "OpenDNS");
    sim.drop_opendns = true;
    memset(ext, 0, 4);
    CHECK(us_external_ip(us, ext, &how) == UsOk);
    CHECK(memcmp(ext, sim_public_ip, 4) == 0);
    CHECK_STR(how, "Google DNS");

    /* one server, one name, timed; and what else a server may say */
    uint8_t rcode = 9;
    CHECK(us_dns_check(us, sim_gw_ip, "example.com", ext, &rcode, &rtt, 500) == UsOk && rcode == 0 && ext[0] == 74);
    sim.dns_rcode = 3;
    CHECK(us_dns_check(us, sim_gw_ip, "example.com", ext, &rcode, &rtt, 500) == UsOk && rcode == 3);
    sim.dns_rcode = 0;
    sim.dns_dead = true;
    CHECK(us_dns_check(us, sim_gw_ip, "example.com", ext, &rcode, &rtt, 500) == UsTimeout);
    sim.dns_dead = false;

    /* in a tagged VLAN: everything again with the tag, and nothing without it */
    sim.vlan = 20;
    CHECK(us_ping(us, sim_gw_ip, 5, 32, 300, &rtt, &ttl) != UsOk);
    us_set_vlan(us, 20);
    CHECK(!us->cfg.valid);
    sim.discover_seen = 1;
    CHECK(us_dhcp(us, 10000) == UsOk && us_ping(us, sim_gw_ip, 6, 1472, 500, &rtt, &ttl) == UsOk);
    CHECK(us_dns_check(us, sim_gw_ip, "example.com", ext, &rcode, &rtt, 500) == UsOk && rcode == 0);
    us_set_vlan(us, 21); /* the wrong one */
    CHECK(us_dhcp(us, 4000) == UsTimeout);
    us_set_vlan(us, 4095); /* reserved: untagged */
    CHECK(us->vlan == 0);
    sim.vlan = 0;
    sim.discover_seen = 1;
    CHECK(us_dhcp(us, 10000) == UsOk);

    /* address conflict detection */
    uint8_t who[6];
    CHECK(us_ip_in_use(us, sim_gw_ip, who, 300));
    CHECK(memcmp(who, sim_gw_mac, 6) == 0);
    CHECK(!us_ip_in_use(us, nohost, who, 200));

    /* the tester answers ARP and ping itself */
    {
        uint8_t rq[60] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
        memcpy(rq + 6, sim_gw_mac, 6);
        rq[12] = 0x08;
        rq[13] = 0x06;
        uint8_t* a = rq + 14;
        w16(a, 1);
        w16(a + 2, 0x0800);
        a[4] = 6;
        a[5] = 4;
        w16(a + 6, 1);
        memcpy(a + 8, sim_gw_mac, 6);
        memcpy(a + 14, sim_gw_ip, 4);
        memcpy(a + 24, sim_lease_ip, 4);
        sim_push(&sim, rq, 60);
        CHECK(us_poll(us));
        /* reply sits in the tx buffer */
        CHECK(r16(us->tx + 12) == 0x0806 && r16(us->tx + 14 + 6) == 2);
        CHECK(memcmp(us->tx + 14 + 14, sim_lease_ip, 4) == 0);
    }

    /* DHCP NAK and timeout */
    sim.nak = true;
    CHECK(us_dhcp(us, 10000) == UsNak);
    CHECK(!us->cfg.valid);
    sim.nak = false;
    sim.silent = true;
    CHECK(us_dhcp(us, 4000) == UsTimeout);

    /* static config */
    static const uint8_t sip[4] = {192, 168, 7, 60}, smask[4] = {255, 255, 255, 0};
    sim.silent = false;
    us_set_static(us, sip, smask, sim_gw_ip, sim_gw_ip);
    CHECK(us_ping(us, sim_gw_ip, 9, 32, 500, &rtt, &ttl) == UsOk);

    /* wire format helpers */
    uint8_t q[64];
    size_t qn = us_dns_build(q, sizeof(q), 0xBEEF, "a.bc.example", 1);
    CHECK(qn == 12 + 14 + 4);
    CHECK(q[12] == 1 && q[13] == 'a' && q[14] == 2 && q[26] == 0x00 && q[27] == 1);
    uint8_t txn[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, sb[20], ip4[4];
    CHECK(us_stun_build(sb, txn) == 20);
    CHECK(!us_stun_parse(sb, 20, txn, ip4)); /* a request is not a response */
    /* RFC 1071 example */
    static const uint8_t ck[] = {0x00, 0x01, 0xf2, 0x03, 0xf4, 0xf5, 0xf6, 0xf7};
    CHECK(us_checksum(ck, sizeof(ck), 0) == 0x220d);
}

/* ======================= formatting ===================================== */

static void test_fmt(void) {
    char b[32];
    nuts_fmt_ber(b, sizeof(b), 0, 10000000000ULL);
    CHECK_STR(b, "<3.0e-10");
    nuts_fmt_ber(b, sizeof(b), 5, 1000000ULL);
    CHECK_STR(b, "5.0e-6");
    nuts_fmt_ber(b, sizeof(b), 123, 1000000000ULL);
    CHECK_STR(b, "1.2e-7");
    nuts_fmt_ber(b, sizeof(b), 1, 0);
    CHECK_STR(b, "n/a");
    nuts_fmt_ip(b, sizeof(b), (const uint8_t[]){192, 168, 1, 250});
    CHECK_STR(b, "192.168.1.250");
    nuts_fmt_bytes(b, sizeof(b), 999);
    CHECK_STR(b, "999B");
    nuts_fmt_bytes(b, sizeof(b), 15360);
    CHECK_STR(b, "15.0K");
    nuts_fmt_bytes(b, sizeof(b), 3 * 1048576u + 524288u);
    CHECK_STR(b, "3.5M");
    nuts_fmt_rtt(b, sizeof(b), 420);
    CHECK_STR(b, "0.42ms");
    nuts_fmt_rtt(b, sizeof(b), 12345);
    CHECK_STR(b, "12.3ms");
    nuts_fmt_rtt(b, sizeof(b), 250000);
    CHECK_STR(b, "250ms");
    CHECK(nuts_mask_to_prefix((const uint8_t[]){255, 255, 255, 0}) == 24);
    CHECK(nuts_mask_to_prefix((const uint8_t[]){255, 255, 252, 0}) == 22);
    CHECK(nuts_mask_to_prefix((const uint8_t[]){0, 0, 0, 0}) == 0);
}

/* ======================= wire protocol ================================== */

static void test_proto(void) {
    uint8_t enc[NP_MAX_ENCODED], type = 0;
    const uint8_t* pl = NULL;
    size_t len = 0;
    NpDecoder d;
    np_decoder_init(&d);

    /* payload full of the bytes that need escaping */
    uint8_t msg[300];
    for(size_t i = 0; i < sizeof(msg); i++) msg[i] = (i % 3 == 0) ? 0xC0 : (i % 3 == 1) ? 0xDB : (uint8_t)i;
    size_t n = np_encode(enc, sizeof(enc), NP_EVT_REPORT, msg, sizeof(msg));
    CHECK(n > sizeof(msg) && enc[0] == 0xC0 && enc[n - 1] == 0xC0);
    int frames = 0;
    for(size_t i = 0; i < n; i++) {
        if(np_decode(&d, enc[i], &type, &pl, &len)) {
            frames++;
            CHECK(type == NP_EVT_REPORT && len == sizeof(msg) && memcmp(pl, msg, len) == 0);
        }
    }
    CHECK(frames == 1);

    /* a corrupted byte must fail the CRC, and the next frame must still decode */
    enc[5] ^= 0x01;
    frames = 0;
    for(size_t i = 0; i < n; i++) frames += np_decode(&d, enc[i], &type, &pl, &len);
    CHECK(frames == 0);
    enc[5] ^= 0x01;
    static const uint8_t noise[] = {0x12, 0xDB, 0x55, 0xC0, 0x00};
    for(size_t i = 0; i < sizeof(noise); i++) frames += np_decode(&d, noise[i], &type, &pl, &len);
    for(size_t i = 0; i < n; i++) frames += np_decode(&d, enc[i], &type, &pl, &len);
    CHECK(frames == 1);

    /* empty payload, maximum payload, oversize */
    n = np_encode(enc, sizeof(enc), NP_CMD_STOP, NULL, 0);
    CHECK(n == 5);
    frames = 0;
    for(size_t i = 0; i < n; i++) frames += np_decode(&d, enc[i], &type, &pl, &len);
    CHECK(frames == 1 && type == NP_CMD_STOP && len == 0);
    static uint8_t big[NP_MAX_PAYLOAD + 1];
    memset(big, 0xC0, sizeof(big));
    n = np_encode(enc, sizeof(enc), 1, big, NP_MAX_PAYLOAD);
    CHECK(n > 2 * NP_MAX_PAYLOAD && n <= NP_MAX_ENCODED);
    CHECK(np_encode(enc, sizeof(enc), 1, big, NP_MAX_PAYLOAD + 1) == 0);
    CHECK(np_crc16((const uint8_t*)"123456789", 9) == 0x29B1);
    CHECK(sizeof(NpTdr) <= NP_MAX_PAYLOAD && sizeof(NpStart) < 64);
}

/* ======================= simulated board ================================ */

/* Implements nuts_hal.h: an SFP cage with a selectable module, the bridge
 * PHY's registers, and a MAC plugged into the simulated LAN above. */
typedef enum {
    ModNone,
    ModOptical1G, /* no PHY: 1000BASE-X */
    ModCopper1G, /* 88E1111 at I2C 0x56 */
    ModMultigig, /* AQR113C behind a RollBall bridge at I2C 0x51 (an FS SFP-10G-T) */
} SimModule;

static struct {
    SimModule module;
    uint32_t ms, calls;
    Sim lan;
    /* 88E1111 */
    uint16_t m_reg[32];
    bool m_vct_done;
    bool m_mdi; /* the 88E1111 settled on MDI (default: MDI-X) */
    /* AQR113C (ModMultigig) */
    struct {
        uint32_t power_ms;
        uint32_t restart_until; /* the PHY's firmware is starting: reset bits read 1, settings 0 */
        uint16_t txdis, sc, start_rate, cfg[6]; /* cfg: host interface at 10M .. 10G */
        uint16_t an_ctrl, an_adv, adv10g, vend_prov;
        bool an_started;
        uint16_t partner_max; /* fastest speed the far end does (0: 10G) */
        bool controller_restores; /* the module's own controller undoes provisioning writes */
        uint32_t in_good, out_good; /* frames across the host side */
        uint32_t diag_until; /* cable diagnostics running until then */
        bool diag_done;
        bool diag_split; /* 3,6 and 4,5 split at 6 m */
        bool diag_near; /* a crushed cable 1 ft away, as measured: 0 m, or 1 to 2 m */
        bool diag_ignored; /* PHY firmware that drops the request (10Gtek, firmware 5.5) */
        uint16_t diag_ctrl;
        uint8_t rb[256]; /* RollBall registers at 0x51 */
        bool rb_unlocked;
        /* Phase 2 AQR113C / Marvell C45 diagnostic simulation */
        uint16_t id1_ovr, id2_ovr; /* 0 = default AQR113C (0x31C3:0x1C12) */
        uint32_t mb_addr, mb_data;
        bool jams, jammed; /* busy after extended diagnostics, until a reset; then 0.97 s to boot */
        uint32_t boot_until;
        uint32_t forgets_at; /* restarts by itself then: its settings are lost */
        bool diag_void; /* started while it booted: finds nothing */
        bool ext_active;
        uint8_t ext_sel, ext_step;
        uint32_t ext_early; /* samples the launch comes sooner */
        uint16_t tone_gen, tone_det;
        uint16_t lb_ctrl;
        uint32_t ldpc_iter[8];
        uint32_t ldpc_uncorr, ldpc_crc8;
        bool ldpc_clears; /* when read, as in the chip */
        uint32_t pcs_tx_g, pcs_tx_e, pcs_rx_g, pcs_rx_e;
        bool traffic; /* the generator sends, a far end does the same, and counters clear when read */
        uint32_t traffic_ms, lose_out, lose_back; /* lost in the first second */
        uint32_t fcs_good, fcs_err;
        bool fails_1g; /* split pairs: 1G trains without end */
        bool no_link; /* simulate unplugged/open cable on AQR113C */
        bool no_min_snr; /* no minimum noted yet since the link came up */
        /* sfplab Broadcom BCM84891L + off-diagonal TDR xtalk simulation */
        uint16_t bcm_cmd_op;
        uint16_t bcm_aux_spd;
        uint16_t bcm_ecd_status;
        uint16_t bcm_ecd_len[4];
        uint16_t bcm_apd;
        uint16_t pma_ctrl1;
        bool bcm_ecd_done;
        bool bcm_drop_bits;   /* simulate V13 light-load 1->0 MDIO bit drops */
        bool bcm_zero_id;     /* simulate V12 idle 0x0000 MDIO reads */
        bool bcm_pdown_blank; /* simulate BCM84891L blanking MDIO while BMCR_PDOWN set */
        uint32_t bcm_rd_seq;
        int32_t xtalk_near, xtalk_body;
    } aq;
    bool opt_hidden_dom; /* optical SFP with spoofed A0h[92]=0x00 but live A2h DOM */
    bool opt_10g_optics;  /* the optical module is a 10G one */
    uint16_t opt_rx_alarm, opt_rx_warn; /* its low light limits, 0.1 uW */
    bool opt_late_duplex; /* the serial side says full duplex only a while after the link */
    bool mac_fdx;
    bool opt_dark;       /* no light comes in: the 0.1 uW floor such modules report */
    bool opt_at24c08;    /* raw 4-bank AT24C08 optical SFP answering 0x50..0x53 */
    bool opt_fake_dom_copper; /* opaque copper SFP (Baudcom) spoofing A0h[92]=0x68 on AT24C08 */
    bool at24c08_written; /* tripwire: must stay false (never write to raw AT24C08!) */
    /* bridge (YT8531S): MII 0x1E, EXT 0xA001 / 0xA003 / 0xA0, both sides' BMCR, the SDS
     * advertisement, which MII registers are selected (EXT 0xA000 bit 1) */
    uint16_t b_ext_addr, b_chip, b_rgcfg1, b_pkg0, b_utp_bmcr, b_sds_bmcr, b_sds_adv;
    bool b_sds_sel, b_link;
    bool loop_corrupt; /* a broken RGMII line: looped frames come back damaged */
    uint8_t tone_glitch; /* so many tone readings far too high */
    bool weak_supply; /* the tone generator pulls the supply down: the bridge resets */
    bool usb_stuck; /* the terminal does not read: output is dropped */
    bool start_dips; /* the module's start pulls the supply down: the bridge resets */
    bool rgmii_rx_dead; /* bridge -> MCU broken: nothing reaches the MAC (RXC, RX_CTL) */
    bool rgmii_tx_dead; /* MCU -> bridge broken: nothing reaches the bridge (TXC, TX_CTL) */
    uint16_t b_tx_valid, b_tx_err; /* the bridge's frame checker on RGMII input (read-clear) */
    /* RGMII transmit timing: the MAC's TXC polarity and delay step (500 ps a step in this
     * model). The board's clean window, in clock delay (bridge + MAC): 1.5..2.7 ns with the
     * clock normal; only 0..0.9 ns with it inverted; the same window both ways; or none.
     * Receive: the bridge's receive delay 1.5..2.8 ns. */
    bool txc_inv;
    uint8_t txc_step;
    bool tx_window_inv, tx_window_both, tx_line_broken;
    /* the MAC's 125 MHz from the bridge's CLK125 pin (Rev A's R23) instead of the MCU's PLL;
     * that pin too noisy to send on; a TXD line (1..4 = TXD0..3) that garbles frames whose
     * payload toggles it */
    bool mac_clk_pin, clk_pin_noisy;
    uint8_t tx_bad_line;
    uint32_t rb_slow_ms;    /* every RollBall command takes this long */
    uint32_t rb_busy_until; /* the Wiitek-like module: RollBall busy after a probe at 0x56 */
    /* the MAC's DMA setting; damaged frames handed over too; looped frames over 600 bytes
     * cut short by a receive FIFO overflow unless the DMA bursts, or with a bit flipped */
    bool dma32, dma_rsf, keep_errors, dma_slow_ovf, rx_flip_long;
    uint32_t mac_ovf;
    bool loop_flagged;
    /* the first boards: frames over 1000 bytes from the bridge damaged at 1G */
    bool rx_long_bad;
    bool serdes_dead; /* nothing arrives on the bridge's serial input */
    bool rs0, rs1, rs_needs_low; /* rate selects; a module whose 1.25 GBd output needs them low */
    uint32_t mac_tx, mac_rx, mac_bad; /* the MAC's counters */
    uint8_t loop_frame[1536];
    size_t loop_len;
    /* looped frames waiting in the MAC's receive ring (six) */
    uint8_t loop_q[6][1536];
    size_t loop_qlen[6];
    int loop_qhead, loop_qn;
    bool xtal_fail;
    uint16_t usb_data;
    /* frames arriving from the cable at set times (the board as the far end) */
    struct {
        uint8_t f[400];
        size_t len;
        uint32_t at_ms;
    } wire[8];
    int wire_n, wire_pos;
    uint32_t port_opens_ms, bpdu_ms; /* until then the switch port sends spanning tree frames only */
    uint16_t mac_speed;
    bool tx_disabled, powered, sfp_fault;
    /* USB-C, button, LEDs */
    bool usb;
    uint32_t cable_out_from, cable_out_to; /* the 1G module's cable unplugged meanwhile */
    uint8_t rgb[HAL_RGB_N][3]; /* the RGB LEDs as last set */
    uint8_t rgb_cap;
    uint16_t rgb_lit; /* bit 3 * LED + colour (red 0, green 1, blue 2): lit alone at some point */
    uint8_t nv[128]; /* the settings page */
    size_t nv_len;
    int nv_saves;
    HalHost host_kind;
    bool led_status, led_link;
    int status_flashes, link_on_ms;
    int an_restarts;
    int an_restarts_cable_out; /* while the cable was unplugged */
    /* host side */
    struct {
        uint8_t data[96];
        size_t len, pos;
        uint32_t at_ms; /* deliver once the clock reaches this */
        HalHost from;
    } cmd[4];
    int cmd_head, cmd_tail;
    HalHost frames_from; /* who board_cmd() speaks for: the Flipper unless set */
    NpDecoder dec, dec_usb;
    char report[NP_REPORT_MAX + 1];
    int texts, dones_to[3];
    uint32_t done_ms[3]; /* when the last DONE went to each host */
    uint32_t have; /* bit per event type - 0x80 seen */
    NpSettings settings;
    NpBer ber;
    NpLoss loss;
    NpXtalk xtalk;
    NpNoise noise;
    NpSwitch sw;
    NpNet net;
    NpPing ping;
    NpTalkers talkers;
    NpBert bert;
    NpDns dns;
    NpWatch watch;
    int reports, hellos, dones, tdrs, caps_evts, page_evts, metrics_evts;
    NpCaps last_caps;
    NpPage last_page;
    NpMetrics last_metrics;
    char term[65536]; /* everything the board sent, as a terminal would see it */
    size_t term_len;
    bool term_open; /* a program holds the USB serial port open */
    uint32_t term_open_at; /* ... from this time on (0: not set) */
    void (*script)(void); /* called as the clock moves: what happens to a running test */
    uint32_t deadline_ms; /* watchdog: a test that runs past this is stopped and flagged */
    bool deadline_hit;
    NpDone done;
    NpTdr tdr;
    bool saw_text; /* any report contained `needle` */
    const char* needle;
} board;

uint32_t hal_ms(void) {
    if((++board.calls & 3) == 0) board.ms++;
    if(board.script) board.script();
    if(board.deadline_ms && board.ms > board.deadline_ms) { /* a hang becomes a failure */
        board.deadline_hit = true;
        inst.stop = true;
    }
    return board.ms;
}
uint32_t hal_cycles(void) {
    return board.ms * 64000u; /* 64 MHz, following the simulated clock */
}
uint32_t hal_cycles_per_us(void) {
    return 64;
}
void hal_delay_ms(uint32_t ms) {
    board.ms += ms;
#ifdef SIM_STDIO
    usleep(ms * 1000u); /* roughly real time, so a tool's timeouts mean something */
#endif
}
uint32_t hal_random(void) {
    return 0xC0FFEE;
}
void hal_uid(uint8_t out[3]) {
    out[0] = 0x54;
    out[1] = 0x53;
    out[2] = 0x01;
}

/* What a terminal of 120 x 40 would show of what was sent to the USB port. */
static struct {
    uint16_t cell[40][120];
    uint8_t color[40][120];
    int r, c;
    uint8_t cur;
    char esc[24];
    int esc_n; /* 0 none */
    uint32_t cp;
    int more;
    int written; /* cells printed */
} vt;

static void vt_put(uint8_t b) {
    if(vt.esc_n) {
        if(vt.esc_n < (int)sizeof(vt.esc)) vt.esc[vt.esc_n - 1] = (char)b;
        vt.esc_n++;
        if(vt.esc_n == 2 || b < 0x40 || b > 0x7E) return;
        vt.esc[vt.esc_n < (int)sizeof(vt.esc) ? vt.esc_n - 1 : (int)sizeof(vt.esc) - 1] = 0;
        vt.esc_n = 0;
        int a = 1, d = 1;
        if(b == 'H') {
            sscanf(vt.esc, "[%d;%dH", &a, &d);
            vt.r = a > 40 ? 39 : a - 1;
            vt.c = d > 120 ? 119 : d - 1;
        } else if(b == 'J') {
            memset(vt.cell, 0, sizeof(vt.cell));
        } else if(b == 'm') {
            const char* p = strstr(vt.esc, "38;5;");
            vt.cur = p ? (uint8_t)atoi(p + 5) : 0;
        }
        return;
    }
    if(vt.more) {
        vt.cp = vt.cp << 6 | (b & 0x3F);
        if(--vt.more) return;
    } else if(b >= 0xC0) {
        vt.more = b >= 0xE0 ? 2 : 1;
        vt.cp = b & (b >= 0xE0 ? 0x0F : 0x1F);
        return;
    } else if(b == 0x1B) {
        vt.esc_n = 1;
        return;
    } else if(b == '\r') {
        vt.c = 0;
        return;
    } else if(b == '\n') {
        if(vt.r < 39) vt.r++;
        return;
    } else if(b < 0x20) {
        return;
    } else {
        vt.cp = b;
    }
    if(vt.r < 40 && vt.c < 120) {
        vt.cell[vt.r][vt.c] = (uint16_t)vt.cp;
        vt.color[vt.r][vt.c] = vt.cur;
    }
    vt.c++;
    vt.written++;
}

static void vt_row(int r, char out[121]) {
    for(int c = 0; c < 120; c++) {
        uint16_t g = vt.cell[r][c];
        out[c] = g == 0 ? ' ' : g < 0x7F ? (char)g : '~';
    }
    out[120] = 0;
}

/* the row showing `s` (ASCII; other glyphs read as ~), or -1 */
static int vt_find(const char* s) {
    char row[121];
    for(int r = 0; r < 40; r++) {
        vt_row(r, row);
        if(strstr(row, s)) return r;
    }
    return -1;
}

/* NUTS_SCREENS=1: show the screens the tests pass through */
static void vt_show(const char* title) {
    if(!getenv("NUTS_SCREENS")) return;
    printf("\n=== %s\n", title);
    int last = 39;
    while(last > 0) {
        char row[121];
        vt_row(last, row);
        if(strspn(row, " ") < 120) break;
        last--;
    }
    for(int r = 0; r <= last; r++) {
        for(int c = 0; c < 120; c++) {
            uint16_t g = vt.cell[r][c] ? vt.cell[r][c] : ' ';
            if(g < 0x80) putchar(g);
            else if(g < 0x800) printf("%c%c", 0xC0 | g >> 6, 0x80 | (g & 0x3F));
            else printf("%c%c%c", 0xE0 | g >> 12, 0x80 | (g >> 6 & 0x3F), 0x80 | (g & 0x3F));
        }
        putchar('\n');
    }
}

#ifdef SIM_STDIO
/* ---- simulated board on stdin/stdout, for tools/nuts_cli.py --sim -------- */
static bool sim_eof;

size_t hal_host_read(HalHost from, uint8_t* buf, size_t max) {
    if(from != HalHostUsb) return 0;
    ssize_t n = read(0, buf, max);
    if(n == 0) sim_eof = true;
    if(n > 0 && memchr(buf, 0x04, (size_t)n)) sim_eof = true; /* Ctrl-D from a raw terminal */
    return n > 0 ? (size_t)n : 0;
}

bool hal_host_attached(void) {
    return false;
}

bool hal_host_write(HalHost to, const uint8_t* data, size_t len) {
    if(to != HalHostUsb) return true;
    while(len) {
        ssize_t n = write(1, data, len);
        if(n <= 0) {
            sim_eof = true;
            return false;
        }
        data += n;
        len -= (size_t)n;
    }
    return true;
}
#else
size_t hal_host_read(HalHost from, uint8_t* buf, size_t max) {
    if(board.cmd_head == board.cmd_tail || board.cmd[board.cmd_head].from != from) return 0;
    if(board.ms < board.cmd[board.cmd_head].at_ms) return 0;
    size_t n = board.cmd[board.cmd_head].len - board.cmd[board.cmd_head].pos;
    if(n > max) n = max;
    memcpy(buf, board.cmd[board.cmd_head].data + board.cmd[board.cmd_head].pos, n);
    board.cmd[board.cmd_head].pos += n;
    if(board.cmd[board.cmd_head].pos == board.cmd[board.cmd_head].len)
        board.cmd_head = (board.cmd_head + 1) % 4;
    return n;
}

bool hal_host_attached(void) {
    return board.term_open || (board.term_open_at && board.ms >= board.term_open_at);
}

static void host_event(HalHost to, uint8_t type, const uint8_t* pl, size_t n) {
    static const struct {
        uint8_t type;
        size_t off, size;
    } keep[] = {
#define KEEP(t, f) {t, offsetof(__typeof__(board), f), sizeof(board.f)}
        KEEP(NP_EVT_DONE, done), KEEP(NP_EVT_TDR, tdr), KEEP(NP_EVT_CAPS, last_caps), KEEP(NP_EVT_PAGE, last_page),
        KEEP(NP_EVT_METRICS, last_metrics), KEEP(NP_EVT_SETTINGS, settings), KEEP(NP_EVT_BER, ber),
        KEEP(NP_EVT_LOSS, loss), KEEP(NP_EVT_XTALK, xtalk), KEEP(NP_EVT_NOISE, noise), KEEP(NP_EVT_SWITCH, sw),
        KEEP(NP_EVT_DNS, dns), KEEP(NP_EVT_WATCH, watch),
        KEEP(NP_EVT_NET, net), KEEP(NP_EVT_PING, ping), KEEP(NP_EVT_TALKERS, talkers), KEEP(NP_EVT_BERT, bert),
    };
    for(size_t i = 0; i < sizeof(keep) / sizeof(keep[0]); i++) {
        if(keep[i].type != type) continue;
        if(keep[i].size != n) return; /* an event of a wrong size is not received */
        memcpy((uint8_t*)&board + keep[i].off, pl, n);
        board.have |= 1u << (type - 0x80);
    }
    if(type == NP_EVT_HELLO) board.hellos++;
    if(type == NP_EVT_REPORT || type == NP_EVT_TEXT) {
        if(type == NP_EVT_TEXT) board.texts++;
        board.reports++;
        memcpy(board.report, pl, n);
        board.report[n] = 0;
        if(board.needle && strstr(board.report, board.needle)) board.saw_text = true;
    }
    if(type == NP_EVT_DONE) {
        board.dones++;
        board.dones_to[to]++;
        board.done_ms[to] = board.ms;
    }
    if(type == NP_EVT_TDR) board.tdrs++;
    if(type == NP_EVT_CAPS) board.caps_evts++;
    if(type == NP_EVT_PAGE) board.page_evts++;
    if(type == NP_EVT_METRICS) board.metrics_evts++;
}

bool hal_host_write(HalHost to, const uint8_t* data, size_t len) {
    if(to == HalHostUsb && board.usb_stuck) return false;
    NpDecoder* d = to == HalHostUsb ? &board.dec_usb : &board.dec;
    for(size_t i = 0; i < len; i++) {
        uint8_t type;
        const uint8_t* pl;
        size_t n;
        if(to == HalHostUsb) {
            if(board.term_len + 1 < sizeof(board.term)) board.term[board.term_len++] = (char)data[i];
            vt_put(data[i]);
        }
        if(np_decode(d, data[i], &type, &pl, &n)) host_event(to, type, pl, n);
    }
    board.term[board.term_len] = 0;
    return true;
}
#endif

bool hal_usb_power(void) {
    return board.usb;
}

uint16_t hal_usb_current_ma(void) {
    return board.usb ? 3000 : 0;
}


void hal_led_status(bool on) {
    if(on && !board.led_status) board.status_flashes++;
    board.led_status = on;
}

void hal_rgb(uint8_t i, uint8_t r, uint8_t g, uint8_t b) {
    if(i < HAL_RGB_N) {
        board.rgb[i][0] = r;
        board.rgb[i][1] = g;
        board.rgb[i][2] = b;
        int lit = (r != 0) + (g != 0) + (b != 0);
        if(lit == 1) board.rgb_lit |= (uint16_t)(1u << (3 * i + (g ? 1 : b ? 2 : 0)));
    }
}

void hal_rgb_frame(const uint8_t rgb[HAL_RGB_N][3]) {
    memcpy(board.rgb, rgb, sizeof(board.rgb));
}

void hal_rgb_brightness(uint8_t cap) {
    board.rgb_cap = cap;
}

uint8_t hal_rgb_get_brightness(void) {
    return board.rgb_cap ? board.rgb_cap : HAL_RGB_DEFAULT_CAP;
}

bool hal_nv_load(void* data, size_t len) {
    if(board.nv_len != len) return false;
    memcpy(data, board.nv, len);
    return true;
}

void hal_nv_save(const void* data, size_t len) {
    assert(len <= sizeof(board.nv));
    if(board.nv_len == len && memcmp(board.nv, data, len) == 0) return;
    memcpy(board.nv, data, len);
    board.nv_len = len;
    board.nv_saves++;
}

HalHost hal_host_kind(void) {
    if(board.host_kind != HalHostNone) return board.host_kind;
    return hal_host_attached() ? HalHostUsb : HalHostNone;
}

void hal_led_link(bool on) {
    board.led_link = on;
    if(on) board.link_on_ms = (int)board.ms;
}

void hal_bridge_reset(void);
void hal_sfp_power(bool on) {
    board.powered = on;
}
bool hal_sfp_powered(void) {
    return board.powered;
}
bool hal_sfp_fault(void) {
    return board.sfp_fault;
}
bool hal_sfp_present(void) {
    return board.module != ModNone;
}
void hal_sfp_rate_select(bool rs0, bool rs1) {
    board.rs0 = rs0;
    board.rs1 = rs1;
}

void hal_sfp_rate_get(bool* rs0, bool* rs1) {
    *rs0 = board.rs0;
    *rs1 = board.rs1;
}

void hal_sfp_tx_disable(bool disable) {
    board.tx_disabled = disable;
}
bool hal_sfp_los(void) {
    return board.opt_dark;
}

static void sim_eeprom(uint8_t* e) {
    memset(e, 0, 96);
    e[0] = 0x03;
    memset(e + 20, ' ', 16);
    memset(e + 40, ' ', 16);
    memset(e + 56, ' ', 4);
    memset(e + 68, ' ', 16);
    if(board.module == ModCopper1G) {
        e[2] = 0x22;
        e[6] = 0x08;
        e[12] = 13;
        memcpy(e + 20, "FINISAR CORP.", 13);
        memcpy(e + 40, "FCLF8521P2BTL", 13);
    } else if(board.module == ModMultigig) {
        /* says nothing about copper (Linux lists it for that reason) */
        e[3] = 0x10; /* claims 10GBASE-SR */
        e[12] = 103;
        memcpy(e + 20, "FS", 2);
        memcpy(e + 40, "SFP-10G-T", 9);
    } else {
        e[2] = 0x07;
        e[board.opt_10g_optics ? 3 : 6] = board.opt_10g_optics ? 0x10 : 0x01; /* 10GBASE-SR, 1000BASE-SX */
        e[12] = board.opt_10g_optics ? 103 : 13;
        if(board.opt_hidden_dom) {
            memcpy(e + 20, "CXTEC", 5);
            memcpy(e + 40, "GLC-SX-MM-CX", 12);
            e[92] = 0x00; /* spoofs no DOM */
        } else if(board.opt_fake_dom_copper) {
            memcpy(e + 20, "BAUDCOM", 7);
            memcpy(e + 40, "BDTR-GB-P1RC", 12);
            e[92] = 0x68; /* spoofs SFF-8472 optical DOM on a raw AT24C08 copper SFP! */
        } else if(board.opt_at24c08) {
            memcpy(e + 20, "AMC", 3);
            memcpy(e + 40, "GLC-SX-MM-AMC", 13);
            e[92] = 0x00;
        } else {
            memcpy(e + 20, "ACME", 4);
            memcpy(e + 40, "SFP-1G-SX", 9);
        }
    }
    memcpy(e + 68, "SN123", 5);
}

bool hal_i2c_probe(uint8_t addr) {
    if(board.module == ModNone) return false;
    if(addr == 0x50) return true;
    if(addr == 0x51)
        return board.module == ModMultigig ||
               (board.module == ModOptical1G &&
                (board.opt_hidden_dom || board.opt_at24c08 || board.opt_fake_dom_copper));
    if(addr == 0x52 || addr == 0x53)
        return board.module == ModOptical1G && (board.opt_at24c08 || board.opt_fake_dom_copper);
    /* the multi-gig modules tried so far also have some other device at 0x56 */
    return addr == 0x56 && (board.module == ModCopper1G || board.module == ModMultigig);
}

static uint16_t m1111_read(uint8_t reg) {
    uint16_t page = board.m_reg[22] & 0xFF;
    switch(reg) {
    case 0:
        return board.m_reg[0] & 0x7FFF; /* reset bit self-clears */
    case 1:
        return 0x796D;
    case 2:
        return 0x0141;
    case 3:
        return 0x0CC2;
    case 5:
        return 0x05E1; /* partner: 10/100 all, pause */
    case 10:
        return 0x4C00; /* master, partner 1000 full+half, no idle errors */
    case 17:
        if(board.ms >= board.cable_out_from && board.ms < board.cable_out_to) return 0x0040; /* no link */
        /* 1000M, full, resolved, link, 50-80 m, MDI-X */
        return (uint16_t)(0x8000 | 0x2000 | 0x0800 | 0x0400 | 0x0080 | (board.m_mdi ? 0 : 0x0040));
    case 28:
        /* valid, pair 3,6 reversed; the crossover bits follow MDI/MDI-X with any cable */
        if(page == 5) return (uint16_t)(0x0042 | (board.m_mdi ? 0x0020 : 0x0010));
        if(page == 4) return 0x0210; /* skew: 0, 8, 16, 0 ns */
        if(!board.m_vct_done) return 0x8000;
        if(page == 0 || page == 1) return (uint16_t)((2 << 13) | (20 << 8) | 60); /* open */
        if(page == 2) return (uint16_t)((1 << 13) | (8 << 8) | 40); /* short */
        return 0; /* terminated */
    default:
        return board.m_reg[reg & 31];
    }
}


/* ---- a multi-gig module: AQR113C behind a RollBall bridge ---------------- */
/* Modelled on what Linux (aquantia, sfp, mdio-i2c) and U-Boot (aquantia.c) document:
 * garbage PHY IDs for the first 4 s (FS modules), provisioning that reads 0 until the
 * PHY's firmware is up, transmitters disabled at power-up, a host interface per line
 * speed (XFI with pause-frame rate adaptation by default), low power, the interface in
 * use, and counters of frames across the host side. The bridge gets a link only from
 * SGMII with in-band auto-negotiation. */

static void aq_power_up(void) {
    memset(&board.aq, 0, sizeof(board.aq));
    board.aq.power_ms = board.ms;
    board.aq.txdis = 1;
    for(int i = 0; i < 6; i++) board.aq.cfg[i] = 0x0100; /* XFI, rate adaptation by pause frames */
    board.aq.an_ctrl = 0x3000;
    board.aq.an_adv = 0x01E1;
    board.aq.adv10g = 0x1000 | 0x0100 | 0x0080;
    board.aq.vend_prov = 0x8000 | 0x0800 | 0x0400;
}

static int aq_cfg_index(uint16_t reg) {
    if(reg == 0x0310) return 0;
    if(reg >= 0x031B && reg <= 0x031F) return reg - 0x031B + 1;
    return -1;
}

static int aq_speed_index(uint16_t mbps) {
    switch(mbps) {
    case 10: return 0;
    case 100: return 1;
    case 1000: return 2;
    case 2500: return 3;
    case 5000: return 4;
    default: return 5;
    }
}

static uint16_t aq_link_speed(void) {
    if(board.aq.no_link) return 0;
    if((board.aq.sc & 0x0800) || (board.aq.txdis & 1) || !board.aq.an_started) return 0;
    if(board.ms < board.aq.diag_until) return 0; /* the cable test drops the link */
    uint16_t max = board.aq.partner_max ? board.aq.partner_max : 10000;
    if(max >= 10000 && (board.aq.adv10g & 0x1000)) return 10000;
    if(max >= 5000 && ((board.aq.adv10g & 0x0100) || (board.aq.vend_prov & 0x0800))) return 5000;
    if(max >= 2500 && ((board.aq.adv10g & 0x0080) || (board.aq.vend_prov & 0x0400))) return 2500;
    if(max >= 1000 && (board.aq.vend_prov & 0x8000)) return board.aq.fails_1g ? 0 : 1000;
    if(max >= 100 && (board.aq.an_adv & 0x0100)) return 100;
    if(board.aq.an_adv & 0x0040) return 10;
    return 0;
}

/* host interface type, as PHYXS 0xE812 bits 7:3 report it */
static int aq_if_type(void) {
    static const int start_index[6] = {-1, 1, 2, 5, 3, 4}; /* start rate code -> speed index */
    if(board.aq.sc & 0x0800) return 9;
    uint16_t sp = aq_link_speed();
    int idx = sp ? aq_speed_index(sp) : board.aq.start_rate < 6 ? start_index[board.aq.start_rate] : -1;
    if(idx < 0) return 9;
    uint16_t c = board.aq.cfg[idx];
    switch(c & 7) {
    case 3: return 6; /* SGMII */
    case 4: return 10; /* 2500BASE-X */
    case 0: return ((c >> 7) & 3) == 1 ? 3 : 2; /* USXGMII or XFI */
    case 6: return 2;
    default: return 9;
    }
}

/* the bridge can link with the module's host side */
static bool aq_host_up(void) {
    uint16_t sp = aq_link_speed();
    return sp && sp <= 1000 && aq_if_type() == 6 && (board.aq.cfg[aq_speed_index(sp)] & 0x0008) &&
           (board.b_chip & 7) == 5 && !(board.b_sds_bmcr & 0x0800);
}

static uint32_t aq_dram_word(uint32_t addr) {
    /* FW ASCII version string at 0x3FFE0200 */
    if(addr >= 0x3FFE0200u && addr < 0x3FFE0240u) {
        static const char ver[] = "AQR113C-B0-C v5.5.6";
        uint32_t off = addr - 0x3FFE0200u;
        uint32_t w = 0;
        for(uint32_t b = 0; b < 4u; b++) {
            uint8_t c = (off + b < sizeof(ver)) ? (uint8_t)ver[off + b] : 0u;
            w |= (uint32_t)c << (8u * b);
        }
        return w;
    }
    /* Extended TDR waveforms at 0x3FFF9690 + pair*0x400 */
    if(addr >= 0x3FFF9690u && addr < 0x3FFFA690u) {
        uint32_t rel = addr - 0x3FFF9690u;
        uint32_t pair = rel / 0x400u;
        uint32_t widx = (rel % 0x400u) / 4u;
        if(widx == 0) return (192u << 16) | pair;
        uint32_t s = widx - 1u + board.aq.ext_early;
        uint8_t tx = board.aq.ext_step / 4u;
        uint8_t rx = board.aq.ext_step % 4u;
        if(board.aq.ext_active && board.aq.ext_sel == 0 && tx != rx) {
            /* Off-diagonal TD-NEXT waveform */
            bool is_bc = (tx == 1u && rx == 2u) || (tx == 2u && rx == 1u);
            int32_t near_amp = is_bc ? (board.aq.xtalk_near ? board.aq.xtalk_near : 2000) : 600;
            int32_t body_amp = is_bc ? (board.aq.xtalk_body ? board.aq.xtalk_body : 40) : 20;
            if(s >= 56u && s <= 59u) return (uint32_t)near_amp;
            if(s >= 74u && s <= 77u) return (uint32_t)body_amp;
            return 0;
        }
        if(s == 60u) return (uint32_t)(int32_t)-100000; /* TX hybrid pulse */
        if(s == 74u) {
            /* 14 samples after TX @ 200 MSPS, NVP 66% -> 6.9 m (Open A/B/C, Short D) */
            return (uint32_t)(int32_t)(pair == 3u ? 15000 : -15000);
        }
        return 0;
    }
    /* Extended Noise PSD buffers at 0x3FFFB770 + pair*0x200 */
    if(addr >= 0x3FFFB770u && addr < 0x3FFFBF70u) {
        uint32_t rel = addr - 0x3FFFB770u;
        uint32_t pair = rel / 0x200u;
        uint32_t widx = (rel % 0x200u) / 4u;
        if(widx == 0) return (128u << 16) | ((board.aq.ext_sel == 3u ? 1u : 0u) << 8) | pair;
        int16_t amp = (int16_t)(10 + (int)pair * 5);
        return ((uint32_t)(uint16_t)(-amp) << 16) | (uint16_t)amp;
    }
    return 0;
}

/* Frames sent since the last look; the far end sends as many. */
static void aq_traffic(void) {
    if(!board.aq.traffic || !(board.aq.lb_ctrl & 0x20u)) return;
    uint32_t n = (board.ms - board.aq.traffic_ms) * 800u;
    board.aq.traffic_ms = board.ms;
    uint32_t out = n > board.aq.lose_out ? board.aq.lose_out : 0, back = n > board.aq.lose_back ? board.aq.lose_back : 0;
    board.aq.lose_out -= out;
    board.aq.lose_back -= back;
    board.aq.pcs_tx_g += n;
    board.aq.pcs_rx_g += n - back;
    board.lan.peer_count[RflCountSent] += n;
    board.lan.peer_count[RflCountGot] += n - out;
}

/* A counter's upper word; reading it clears the counter once traffic is simulated. */
static uint16_t aq_count_hi(uint32_t* c) {
    uint16_t v = (uint16_t)((*c >> 16) & 0x3FFu);
    if(board.aq.traffic) *c = 0;
    return v;
}

static uint16_t aq_read(uint8_t dev, uint16_t reg) {
    bool settled = board.ms - board.aq.power_ms >= 4000;
    bool fw_ready = board.ms - board.aq.power_ms >= 6000; /* after the 4 s settle */
    if(board.aq.forgets_at && board.ms >= board.aq.forgets_at) {
        board.aq.forgets_at = 0;
        for(int i = 0; i < 6; i++) board.aq.cfg[i] = 0x0100;
    }
    uint16_t sp = aq_link_speed();
    uint16_t id1 = board.aq.id1_ovr ? board.aq.id1_ovr : 0x31C3u;
    uint16_t id2 = board.aq.id2_ovr ? board.aq.id2_ovr : 0x1C12u;
    if(dev == 1 && (reg == 4 || reg == 21) && board.ms < board.aq.restart_until) return 0;
    switch(dev) {
    case 1:
        if(board.aq.bcm_pdown_blank && (board.aq.pma_ctrl1 & 0x0800u)) return 0x0000u;
        if(reg == 0) return board.aq.pma_ctrl1 ? board.aq.pma_ctrl1 : 0x2040u;
        if(reg == 2) {
            if(board.aq.bcm_zero_id) return 0x0000u;
            uint16_t v = settled ? id1 : 0x1234;
            if(board.aq.bcm_drop_bits && (board.aq.bcm_rd_seq++ % 3u) != 2u) v &= (uint16_t)~0x0100u;
            return v;
        }
        if(reg == 3) {
            uint16_t v = settled ? id2 : 0x5678;
            if(board.aq.bcm_drop_bits && (board.aq.bcm_rd_seq++ % 3u) != 2u) v &= (uint16_t)~0x0001u;
            return v;
        }
        if(reg == 4) return 0x0061; /* 10G, 100M, 10M */
        if(reg == 9) return board.aq.txdis;
        if(reg == 21) return 0x0003; /* 2.5G, 5G */
        if(reg == 0x0082) return 0x0003; /* ABCD straight, normal polarity */
        if(reg == 0x0083) return (uint16_t)((1u << 10) | (2u << 13)); /* -2 dB local, -4 dB partner */
        if(reg >= 133 && reg <= 136)
            return id1 == 0x3590u ? 0x8080u : (uint16_t)(0x8000 + 120 + (reg - 133) * 5);
        if(reg >= 137 && reg <= 140 && board.aq.no_min_snr) return 0x807F;
        if(reg >= 137 && reg <= 140)
            return id1 == 0x3590u ? 0x8080u : (uint16_t)(0x8000 + 100 + (reg - 137) * 5);
        if(reg == 0x0091) return (uint16_t)((4u & 0x7Fu) << 8); /* B = +4 baud (+5.0 ns @ 10G) */
        if(reg == 0x0092) return (uint16_t)(((-2) & 0x7Fu) | ((2u & 0x7Fu) << 8)); /* C=-2, D=+2 */
        if(reg >= 0xC013 && reg <= 0xC016) return (uint16_t)(280 + (reg - 0xC013) * 5); /* 88X3310 abs SNR 28.0..29.5 dB */
        if(id1 == 0x3590u) {
            /* Broadcom BCM84891L Enhanced Cable Diagnostics (ECD) results (pair A=3:0 .. D=15:12) */
            if(reg == 0xA896) {
                uint16_t v = board.aq.bcm_ecd_done
                                 ? (board.aq.bcm_ecd_status ? board.aq.bcm_ecd_status : 0x4321u)
                                 : 0u;
                if(board.aq.bcm_drop_bits && (board.aq.bcm_rd_seq++ % 3u) != 2u) v &= (uint16_t)~0x0202u;
                return v;
            }
            if(reg >= 0xA897 && reg <= 0xA89A) {
                /* BCM84891L 1.A897..1.A89A report cable length in centimetres */
                static const uint16_t bcm_len[4] = {700u, 400u, 300u, 500u};
                uint16_t v = 0u;
                if(board.aq.bcm_ecd_done) {
                    v = board.aq.bcm_ecd_len[reg - 0xA897u] ? board.aq.bcm_ecd_len[reg - 0xA897u]
                                                            : bcm_len[reg - 0xA897u];
                    if(board.aq.bcm_drop_bits && reg == 0xA898 && (board.aq.bcm_rd_seq++ % 3u) != 2u)
                        v &= (uint16_t)~0x0400u; /* simulate V13 bit-10 drop (0x0490 -> 0x0090) */
                }
                return v;
            }
        }
        return 0;
    case 3:
        if(reg == 0x8008) return 0xE800u; /* 88X3310 PCS_CSSR1: 10G Full, resolved */
        if(reg == 0x8042) return 0x007Au; /* CUX3510C die temp: 122 - 75 = 47.0 C */
        if(reg == 0xE820) return (uint16_t)board.aq.ldpc_uncorr;
        if(reg == 0xE821) {
            uint16_t v = (uint16_t)(board.aq.ldpc_uncorr >> 16);
            if(board.aq.ldpc_clears) board.aq.ldpc_uncorr = 0;
            return v;
        }
        if(reg == 0xE810) return (uint16_t)board.aq.ldpc_crc8;
        if(reg == 0xE811) return (uint16_t)((board.aq.ldpc_crc8 >> 16) & 0x3Fu);
        if(reg >= 0xE840 && reg <= 0xE849) {
            unsigned idx = (reg - 0xE840u) / 2u;
            return (reg & 1u) ? (uint16_t)(board.aq.ldpc_iter[idx] >> 16) : (uint16_t)board.aq.ldpc_iter[idx];
        }
        if(reg >= 0xE84A && reg <= 0xE84C) return (uint16_t)board.aq.ldpc_iter[5u + (reg - 0xE84Au)];
        if(reg == 0xC820) aq_traffic();
        if(reg == 0xC820) return (uint16_t)board.aq.pcs_tx_g;
        if(reg == 0xC821) return aq_count_hi(&board.aq.pcs_tx_g);
        if(reg == 0xC822) return (uint16_t)board.aq.pcs_tx_e;
        if(reg == 0xC823) return aq_count_hi(&board.aq.pcs_tx_e);
        if(reg == 0xE812) return (uint16_t)board.aq.pcs_rx_g;
        if(reg == 0xE813) return aq_count_hi(&board.aq.pcs_rx_g);
        if(reg == 0xE814) return (uint16_t)board.aq.pcs_rx_e;
        if(reg == 0xE815) return aq_count_hi(&board.aq.pcs_rx_e);
        return 0; /* no PCS errors */
    case 4:
        if(reg == 0xE812) return (uint16_t)(aq_if_type() << 3);
        if(reg == 0xC444) return board.aq.lb_ctrl;
        if(reg == 0xD815) return (uint16_t)board.aq.fcs_err;
        if(reg == 0xD816) return (uint16_t)(board.aq.fcs_err >> 16);
        if(reg == 0xD817) return (uint16_t)board.aq.fcs_good;
        if(reg == 0xD818) return (uint16_t)(board.aq.fcs_good >> 16);
        return 0;
    case 7:
        switch(reg) {
        case 0: return board.aq.an_ctrl;
        case 1: return sp ? 0x0025 : board.aq.fails_1g && board.ms % 3000u < 1000u ? 0x0089 : 0x0008; /* link, done, partner heard */
        case 16: return board.aq.an_adv;
        case 19: return 0x05E1;
        case 32: return board.aq.adv10g;
        case 33: return 0x0800 | 0x0040 | 0x0020;
        case 0x901A: return board.aq.bcm_apd;
        case 0xC400: return board.aq.vend_prov;
        case 0xC800: {
            static const uint16_t code[6] = {0, 1, 2, 4, 5, 3};
            return sp ? (uint16_t)((code[aq_speed_index(sp)] << 1) | 1) : 0;
        }
        case 0xE820: return 0xC000;
        case 0xFFF9: /* Broadcom BCM84891L Aux Status Summary */
            if(board.aq.bcm_aux_spd) return board.aq.bcm_aux_spd;
            if(!sp) return 0;
            if(sp == 10000) return 0xFA1Cu;
            if(sp == 5000) return 0xF91Cu;
            if(sp == 2500) return 0xF81Cu;
            if(sp == 1000) return 0xFF1Cu;
            if(sp == 100) return 0xFD1Cu;
            return 0;
        default: return 0;
        }
    case 0x1D: {
        uint32_t* n = reg == 0xD292 || reg == 0xD293 ? &board.aq.in_good :
                      reg == 0xD313 || reg == 0xD314 ? &board.aq.out_good : NULL;
        if(!n) return 0;
        uint16_t v = (reg & 1) ? (uint16_t)((*n >> 16) & 0x3FF) : (uint16_t)*n;
        if(reg == 0xD293 || reg == 0xD314) *n = 0; /* cleared once read */
        return v;
    }
    case 0x1E: {
        if(id1 == 0x3590u) {
            /* Broadcom BCM84891L MDIO Command Handler + ECD trigger/status */
            if(reg == 0x4006) return 0x0000u; /* ECD done (bits 15 & 11 clear) */
            if(reg == 0x4037) return 0x0004u; /* CMD_PASS */
            if(reg == 0x4038) return board.aq.bcm_cmd_op == 0x8031u ? 53u : 0xDEADu;
            if(reg >= 0x4039 && reg <= 0x403C)
                return board.aq.bcm_cmd_op == 0x8030u ? (uint16_t)(333u + (reg - 0x4039u) * 2u)
                                                      : 0xBEEFu;
        }
        if(board.ms < board.aq.boot_until) return 0;
        if(reg == 0xC831 && board.aq.jammed) return 0x8000;
        if(reg == 0xC470 && board.aq.boot_until && !board.aq.diag_ctrl) return 0x0E04;
        /* DRAM mailbox */
        if(reg == 0x0200) return 0x0000; /* ready (not busy) */
        if(reg == 0x0204) return (uint16_t)(board.aq.mb_data >> 16);
        if(reg == 0x0205) return (uint16_t)(board.aq.mb_data & 0xFFFFu);
        if(reg == 0x0020) return 0x0505; /* FW 5.5 */
        if(reg == 0xC885) return 0x0006; /* build 6 */
        if(reg == 0xC820) return 0x2D80; /* 45.5 C */
        if(reg == 0xC884) return sp == 10000 ? 7u : 0x00FFu; /* 7 m at 10G; invalid below 10G */
        if(reg == 0xC888) return board.aq.lb_ctrl;
        if(reg == 0x0311) return board.aq.tone_gen;
        if(reg == 0x0312) return (uint16_t)(board.aq.tone_det & ~1u); /* detection complete */
        if(reg == 0x0313) {
            if(board.tone_glitch && (board.aq.tone_gen & 1u)) return board.tone_glitch--, (uint16_t)(uint8_t)-34; /* -17 dBm */
            if(board.aq.tone_gen & 1u) {
                uint16_t fbin = (board.aq.tone_gen >> 4) & 0x1FFu;
                int8_t s8 = (int8_t)(-76 - (int)(fbin >> 4)); /* -38.0 dBm .. -53.5 dBm */
                return (uint8_t)s8;
            }
            return (uint8_t)(int8_t)-120; /* -60.0 dBm floor */
        }
        /* Extended TDR / PSD active DRAM pointer */
        if(board.aq.ext_active) {
            uint32_t ptr = board.aq.ext_sel == 0
                               ? (0x3FFF9690u + ((uint32_t)(board.aq.ext_step / 4u) * 0x400u))
                               : (0x3FFFB770u + ((uint32_t)board.aq.ext_step * 0x200u));
            if(reg == 0xC470) return (uint16_t)((board.aq.diag_ctrl & ~0x8000u) | 0x0010u);
            if(reg == 0xC831) return 0;
            if(reg == 0xC802) return (uint16_t)(ptr >> 16);
            if(reg == 0xC804) return (uint16_t)(ptr & 0xFFFFu);
        }
        /* cable diagnostics: 1,2 open at 23 m; 3,6 fine; 4,5 shorted to 7,8 at
         * 9 m; 7,8 a low-impedance blip at 5 m and the worst, high impedance, at 12 m */
        bool running = board.ms < board.aq.diag_until, res = board.aq.diag_done && !running && !board.aq.diag_void;
        if(reg == 0xC470) return (uint16_t)(board.aq.diag_ctrl | (running ? 0x0010 : 0));
        if(reg == 0xC831) return running ? 0x8000 : 0;
        if(board.aq.diag_split && reg >= 0xC800 && reg <= 0xC883)
            return !res ? 0 : reg == 0xC800 ? 0x0130 : reg == 0xC803 || reg == 0xC805 ? 0x0600 : 0;
        if(board.aq.diag_near && reg >= 0xC800 && reg <= 0xC883)
            return !res ? 0 : reg == 0xC800 ? 0x1544 : reg == 0xC805 ? 0x0200 : 0;
        if(reg == 0xC800) return res ? 0x7016 : 0;
        if(reg == 0xC801) return res ? 0x1700 : 0;
        if(reg == 0xC805) return res ? 0x0900 : 0;
        if(reg == 0xC807) return res ? 0x050C : 0;
        if(reg == 0xC806) return res ? 0x1F00 : 0;
        if(reg == 0xC880) return res ? 0x7000 : 0;
        if(reg == 0xC883) return res ? 0x5600 : 0;
        if(board.ms < board.aq.restart_until && (reg == 0 || (reg >= 0x0310 && reg <= 0x031F)))
            return reg ? 0 : 0x8000;
        if(reg == 0) return board.aq.sc;
        if(reg == 0x031A) return board.aq.start_rate;
        int i = aq_cfg_index(reg);
        return i >= 0 && fw_ready ? board.aq.cfg[i] : 0;
    }
    case 0x1F:
        if(reg == 0xF08C) return 0x007Du; /* 88X3310 die temp: 125 - 75 = 50.0 C */
        return 0;
    default:
        return 0;
    }
}

static void aq_write(uint8_t dev, uint16_t reg, uint16_t v) {
    bool fw_ready = board.ms - board.aq.power_ms >= 6000; /* after the 4 s settle */
    if(dev == 1 && reg == 0) board.aq.pma_ctrl1 = v;
    if(dev == 1 && reg == 9) board.aq.txdis = v;
    if(dev == 4 && reg == 0xC444) {
        aq_traffic();
        board.aq.lb_ctrl = v;
        board.aq.traffic_ms = board.ms;
    }
    if(dev == 7) {
        if(reg == 0) {
            board.aq.an_ctrl = v & (uint16_t)~0x0200;
            if(v & 0x0200) {
                board.aq.an_started = true;
                board.an_restarts++;
            }
        }
        if(reg == 16) board.aq.an_adv = v;
        if(reg == 32) board.aq.adv10g = v;
        if(reg == 0x901A) board.aq.bcm_apd = v;
        if(reg == 0xC400) board.aq.vend_prov = v;
    }
    if(dev == 0x1E) {
        if(reg == 0x4005) board.aq.bcm_cmd_op = v;
        if(reg == 0x4006 && (v & 0x8000u)) board.aq.bcm_ecd_done = true;
        if(reg == 0x0202) board.aq.mb_addr = (board.aq.mb_addr & 0xFFFFu) | ((uint32_t)v << 16);
        if(reg == 0x0203) board.aq.mb_addr = (board.aq.mb_addr & 0xFFFF0000u) | (v & 0xFFFCu);
        if(reg == 0x0200 && (v & 0x8000u) && !(v & 0x4000u)) {
            board.aq.mb_data = aq_dram_word(board.aq.mb_addr);
            board.aq.mb_addr += 4u;
        }
        if(reg == 0x0311 && (v & 1) && board.weak_supply) hal_bridge_reset();
        if(reg == 0x0311) board.aq.tone_gen = v;
        if(reg == 0x0312) board.aq.tone_det = v;
        if(reg == 0xC470) {
            if(v & 0x8000u) {
                /* Extended TDR (ext_sel=0, 16 steps) or Extended Noise PSD (ext_sel=2/3, 4 steps) */
                if(!board.aq.ext_active) {
                    board.aq.ext_active = true;
                    board.aq.ext_sel = (uint8_t)((v >> 13) & 3u);
                    board.aq.ext_step = 0;
                    board.aq.diag_ctrl = (uint16_t)(v & ~0x8000u);
                } else {
                    board.aq.ext_step++;
                    uint8_t limit = board.aq.ext_sel == 0 ? 16u : 4u;
                    if(board.aq.ext_step >= limit) {
                        board.aq.jammed = board.aq.jams;
                        board.aq.ext_active = false;
                        board.aq.diag_ctrl = (uint16_t)(v & ~0x8010u);
                    }
                }
            } else {
                if(board.aq.jams && board.aq.ext_active) board.aq.jammed = true;
                board.aq.diag_void = board.ms < board.aq.boot_until;
                board.aq.ext_active = false;
                board.aq.diag_ctrl = v & (uint16_t)~0x0010;
                if((v & 0x0010) && !board.aq.diag_ignored) {
                    board.aq.diag_until = board.ms + 3000;
                    board.aq.diag_done = true;
                }
            }
        }
        if(reg == 0 && (v & 0x8000)) board.aq.restart_until = board.ms + 5000;
        if(reg == 0 && (v & 0x8000) && board.aq.jams) {
            board.aq.jammed = false;
            board.aq.boot_until = board.ms + 970;
            board.aq.diag_ctrl = 0;
        }
        if(reg == 0) board.aq.sc = v & 0x7FFF;
        if(reg == 0x031A) board.aq.start_rate = v;
        int i = aq_cfg_index(reg);
        if(i >= 0 && fw_ready && !board.aq.controller_restores) board.aq.cfg[i] = v;
    }
}

/* RollBall: password at 0x7B, page 3 at 0x7F, data from 0x81, command at 0x80 */
static void rb_write_regs(const uint8_t* data, size_t len) {
    uint8_t off = data[0];
    for(size_t i = 1; i < len; i++) board.aq.rb[(uint8_t)(off + i - 1)] = data[i];
    if(off == 0x7B && len >= 5) board.aq.rb_unlocked = true;
    if(off == 0x80 && len >= 2) board.ms += board.rb_slow_ms;
    if(off == 0x80 && len >= 2 && board.ms < board.rb_busy_until) return; /* busy: never done */
    if(off == 0x80 && len >= 2 && board.aq.rb_unlocked && board.aq.rb[0x7F] == 3) {
        uint8_t* d = board.aq.rb + 0x81;
        uint16_t reg = (uint16_t)((d[1] << 8) | d[2]);
        if(data[1] == 2) { /* the value goes to 0x84..0x85 (Linux mdio-i2c.c) */
            uint16_t v = aq_read(d[0], reg);
            d[3] = (uint8_t)(v >> 8);
            d[4] = (uint8_t)v;
            d[5] = 0xEE; /* whatever follows: reading here gave garbage before */
        } else if(data[1] == 1) {
            aq_write(d[0], reg, (uint16_t)((d[3] << 8) | d[4]));
        }
        board.aq.rb[0x80] = 4; /* done */
    }
}

bool hal_i2c_read(uint8_t addr, const uint8_t* wr, size_t wr_len, uint8_t* rd, size_t rd_len) {
    if(!hal_i2c_probe(addr) || wr_len < 1) return false;
    if(addr == 0x50) {
        uint8_t e[96];
        sim_eeprom(e);
        for(size_t i = 0; i < rd_len; i++) rd[i] = (wr[0] + i) < 96 ? e[wr[0] + i] : 0;
        return true;
    }
    if(addr == 0x51) {
        if(board.module == ModOptical1G) {
            uint8_t dom[256];
            memset(dom, board.opt_at24c08 ? 0xFF : 0x00, sizeof(dom));
            if(board.opt_hidden_dom || board.opt_fake_dom_copper) {
                /* SFF-8472 DOM bytes (live on CXtec, frozen fake on Baudcom AT24C08) */
                dom[96] = 0x23; dom[97] = 0x00;
                dom[98] = 0x80; dom[99] = 0xE8;
                dom[100] = 0x09; dom[101] = 0xC4;
                dom[102] = 0x09; dom[103] = 0xC4;
                dom[104] = 0x06; dom[105] = 0x2C;
                if(board.opt_dark) { dom[104] = 0; dom[105] = 1; }
                dom[34] = (uint8_t)(board.opt_rx_alarm >> 8); dom[35] = (uint8_t)board.opt_rx_alarm;
                dom[38] = (uint8_t)(board.opt_rx_warn >> 8); dom[39] = (uint8_t)board.opt_rx_warn;
            }
            for(size_t i = 0; i < rd_len; i++) rd[i] = dom[(uint8_t)(wr[0] + i)];
            return true;
        }
        for(size_t i = 0; i < rd_len; i++) rd[i] = board.aq.rb[(uint8_t)(wr[0] + i)];
        return true;
    }
    if(rd_len != 2) return false;
    if(board.module == ModMultigig) { /* junk: clause 22 ID 0082:2000, clause 45 all zero */
        if(wr_len == 3 && board.rb_busy_until < board.ms + 1000) /* and RollBall stalls a while */
            board.rb_busy_until = board.ms + 1000;
        uint16_t j = wr_len == 1 && wr[0] == 2 ? 0x0082 : wr_len == 1 && wr[0] == 3 ? 0x2000 : 0;
        rd[0] = (uint8_t)(j >> 8);
        rd[1] = (uint8_t)j;
        return true;
    }
    uint16_t v = m1111_read(wr[0]);
    if(wr[0] == 28 && (board.m_reg[22] & 0xFF) < 4) board.m_vct_done = true; /* test "takes" one poll */
    rd[0] = (uint8_t)(v >> 8);
    rd[1] = (uint8_t)v;
    return true;
}

bool hal_i2c_write(uint8_t addr, const uint8_t* data, size_t len) {
    if(!hal_i2c_probe(addr)) return false;
    if(addr == 0x51 && board.module == ModOptical1G && board.opt_at24c08) {
        board.at24c08_written = true; /* MUST NEVER HAPPEN! */
        return true;
    }
    if(addr == 0x51 && board.module == ModMultigig && len >= 1) rb_write_regs(data, len);
    if(addr == 0x56 && len == 3 && board.module == ModCopper1G) {
        uint16_t v = (uint16_t)((data[1] << 8) | data[2]);
        if(data[0] == 28 && (v & 0x8000)) board.m_vct_done = false;
        if(data[0] == 0 && (v & 0x8200)) {
            board.an_restarts++;
            if(board.ms >= board.cable_out_from && board.ms < board.cable_out_to) board.an_restarts_cable_out++;
        }
        board.m_reg[data[0] & 31] = v;
    }
    return true;
}

void hal_bridge_reset(void) {
    board.b_ext_addr = 0;
    board.b_chip = 0x8140; /* copper to RGMII (strapped), 2 ns receive delay, RGMII LDO on */
    board.b_rgcfg1 = 0x00F1;
    board.b_pkg0 = 0x68D0;
    board.b_utp_bmcr = board.b_sds_bmcr = 0x1140;
    board.b_sds_adv = 0x0020;
    board.b_sds_sel = false;
    board.b_tx_valid = board.b_tx_err = 0;
    board.loop_qn = 0;
}

static int sim_tx_ps(void) {
    return 150 * (board.b_rgcfg1 & 0xF) + 500 * board.txc_step;
}

static int sim_rx_ps(void) {
    return (board.b_chip & 0x0100 ? 1900 : 0) + 150 * ((board.b_rgcfg1 >> 10) & 0xF);
}

static bool sim_tx_clean(void) {
    int d = sim_tx_ps();
    if(board.tx_line_broken) return false;
    if(board.clk_pin_noisy && board.mac_clk_pin) return false;
    if(board.tx_window_inv) return board.txc_inv && d <= 900;
    if(board.txc_inv && !board.tx_window_both) return false;
    return d >= 1500 && d <= 2700;
}

static bool sim_rx_clean(void) {
    return sim_rx_ps() >= 1500 && sim_rx_ps() <= 2800;
}

void hal_mac_tx_timing(bool invert, uint8_t delay) {
    board.txc_inv = invert;
    board.txc_step = delay & 7;
}

uint32_t hal_chip_id(void) {
    return 0x30700518u;
}

bool hal_mac_clock(bool internal) {
    board.mac_clk_pin = !internal;
    board.txc_inv = false;
    board.txc_step = 0;
    return true;
}

bool hal_mac_clock_internal(void) {
    return !board.mac_clk_pin;
}

void hal_mac_dma(bool burst32, bool rx_store_forward) {
    board.dma32 = burst32;
    board.dma_rsf = rx_store_forward;
}

bool hal_mac_rx_keep_errors(bool keep) {
    bool was = board.keep_errors;
    board.keep_errors = keep;
    return was;
}

/* a frame whose payload toggles the faulty TXD line (in either nibble) */
static bool sim_tx_line_hit(const uint8_t* frame, size_t len) {
    if(!board.tx_bad_line) return false;
    uint8_t m = (uint8_t)(0x11u << (board.tx_bad_line - 1));
    for(size_t i = 14; i < len; i++)
        if(frame[i] & m) return true;
    return false;
}

/* The bridge returns the MAC's frames in its copper-to-RGMII mode with the copper side's
 * loopback bit set and its speed forced to the MAC's. */
static bool bridge_looping(void) {
    if((board.b_chip & 7) != 0 || !(board.b_utp_bmcr & 0x4000)) return false;
    if((board.b_utp_bmcr & 0x3140) == 0x0140) return board.mac_speed == 1000;
    if((board.b_utp_bmcr & 0x3140) == 0x2100) return board.mac_speed == 100;
    return false;
}

/* the serial side's status (SDS MII 0x11): 15:14 speed, 13 duplex, 10 link, 5:4 mode
 * (00 SGMII MAC, 10 1000BASE-X), 3:1 sending (001 idle, 010 config, 100 data), 0 sync */
static uint16_t sim_sds_status(void) {
    uint16_t mode = board.b_chip & 7, ser = mode == 1 ? 0x0020 : 0;
    if((mode != 1 && mode != 5) || (board.b_sds_bmcr & 0x0800)) return 0;
    if(board.serdes_dead || (board.rs_needs_low && board.rs0)) return ser | 0x0004;
    if(board.module == ModMultigig) {
        if(!aq_host_up()) return ser | 0x0004;
        uint16_t sp = aq_link_speed() == 1000 ? 2 : aq_link_speed() == 100 ? 1 : 0;
        return (uint16_t)((sp << 14) | 0x2000 | 0x0400 | ser | 0x0008 | 0x0001);
    }
    if(board.b_link) return 0x8000 | (board.opt_late_duplex ? 0x0100 : 0x2000) | 0x0400 | ser | 0x0008 | 0x0001;
    return ser | 0x0004;
}

static uint16_t sim_ext_read(uint16_t a) {
    uint16_t v;
    switch(a) {
    case 0xA000: return board.b_sds_sel ? 0x0002 : 0;
    case 0xA001: return board.b_chip;
    case 0xA003: return board.b_rgcfg1;
    case 0x00A0: return board.b_pkg0;
    case 0x00AE: v = board.b_tx_valid; board.b_tx_valid = 0; return v;
    case 0x00B3: v = board.b_tx_err; board.b_tx_err = 0; return v;
    default: return 0;
    }
}

static void sim_ext_write(uint16_t a, uint16_t v) {
    switch(a) {
    case 0xA000: board.b_sds_sel = (v & 0x0002) != 0; break;
    case 0xA001:
        if((v & 7) != (board.b_chip & 7)) { /* a mode change resets the chip, not its EXT settings */
            uint16_t m = v & 7;
            board.b_utp_bmcr = board.b_sds_bmcr = 0x1140;
            board.b_tx_valid = board.b_tx_err = 0;
            board.loop_qn = 0;
            board.b_sds_sel = m == 1 || m == 4 || m == 5; /* no copper port in these modes */
        }
        board.b_chip = v | 0x8000;
        break;
    case 0xA003: board.b_rgcfg1 = v; break;
    case 0x00A0: board.b_pkg0 = v; break;
    default: break;
    }
}

bool hal_mdio_read(uint8_t reg, uint16_t* value) {
    *value = 0;
    if(reg == 0x1E) *value = board.b_ext_addr;
    else if(reg == 0x1F) *value = sim_ext_read(board.b_ext_addr);
    else if(reg == 2) *value = 0x4F51;
    else if(reg == 3) *value = 0xE91A;
    else if(!board.b_sds_sel && reg == 0) *value = board.b_utp_bmcr;
    else if(!board.b_sds_sel && reg == 1) *value = (uint16_t)(0x7949 | (bridge_looping() ? 0x0004 : 0));
    else if(board.b_sds_sel && reg == 0) *value = board.b_sds_bmcr;
    else if(board.b_sds_sel && reg == 4) *value = board.b_sds_adv;
    else if(board.b_sds_sel && reg == 0x11) *value = sim_sds_status();
    return true;
}

bool hal_mdio_write(uint8_t reg, uint16_t value) {
    if(reg == 0x1E) board.b_ext_addr = value;
    else if(reg == 0x1F) sim_ext_write(board.b_ext_addr, value);
    else if(!board.b_sds_sel && reg == 0) board.b_utp_bmcr = value & (uint16_t)~0x8200; /* self-clearing bits */
    else if(board.b_sds_sel && reg == 0) board.b_sds_bmcr = value & (uint16_t)~0x8200;
    else if(board.b_sds_sel && reg == 4) board.b_sds_adv = value;
    return true;
}

bool hal_mac_init(const uint8_t mac[6]) {
    (void)mac;
    return true;
}
void hal_mac_set_speed(uint16_t mbps, bool full_duplex) {
    board.mac_fdx = full_duplex;
    board.mac_speed = mbps;
}
void hal_mac_stats(HalMacStats* st) {
    st->tx_frames = board.mac_tx;
    st->rx_frames = board.mac_rx;
    st->rx_bad = board.mac_bad;
    memset(st->rx_kind, 0, sizeof(st->rx_kind));
    st->rx_err = board.mac_bad + board.mac_ovf; /* damaged frames reach the ring too */
    st->rx_kind[HAL_RXE_CRC] = board.mac_bad;
    st->rx_kind[HAL_RXE_OVERFLOW] = board.mac_ovf;
    st->rx_missed = 0;
}

/* a frame through the looping bridge: what comes back to the MAC goes in loop_frame
 * (loop_len 0: nothing) */
static void sim_loop(const uint8_t* frame, size_t len) {
    board.loop_len = 0;
    if(board.rgmii_tx_dead) return; /* never reached the bridge */
    bool fast = board.mac_speed == 1000; /* at 100M the timing has ten times the room */
    if(fast && (!sim_tx_clean() || !sim_rx_clean())) { /* garbled on the way: the MAC drops it */
        board.mac_bad++;
        return;
    }
    if(len > sizeof(board.loop_frame)) return;
    if(board.loop_corrupt) { /* a stuck data line: the CRC fails, the MAC drops it */
        board.mac_bad++;
        return;
    }
    if(board.rgmii_rx_dead) return;
    if(board.start_dips && board.powered) {
        hal_bridge_reset();
        return;
    }
    memcpy(board.loop_frame, frame, len);
    board.loop_len = len;
    board.loop_flagged = false;
    if(fast && len > 600 && board.dma_slow_ovf && !board.dma32) { /* the FIFO overflows: cut short */
        board.mac_ovf++;
        board.loop_len = board.keep_errors ? 600 : 0;
        board.loop_flagged = true;
    } else if(fast && len > 600 && board.rx_flip_long) { /* one bit wrong: a CRC error */
        board.mac_bad++;
        board.loop_frame[600] ^= 0x10;
        if(!board.keep_errors) board.loop_len = 0;
        board.loop_flagged = true;
    }
    if(fast && len > 1000 && board.rx_long_bad) { /* the first boards: long frames damaged */
        board.mac_bad++;
        board.loop_len = 0;
    }
}

bool hal_mac_tx(const uint8_t* frame, size_t len) {
    board.mac_tx++;
    if(board.ms < board.port_opens_ms && !bridge_looping()) return true;
    if((board.b_pkg0 & 0x8000) && (board.b_chip & 7) == 0 && !board.rgmii_tx_dead) {
        if(!sim_tx_clean() || sim_tx_line_hit(frame, len)) {
            if(board.b_tx_err < 0xFFFF) board.b_tx_err++;
        } else if(board.b_tx_valid < 0xFFFF) {
            board.b_tx_valid++;
        }
    }
    if(bridge_looping()) { /* the bridge hands it straight back */
        sim_loop(frame, len);
        if(board.loop_len && board.loop_qn < 6) {
            int t = (board.loop_qhead + board.loop_qn++) % 6;
            memcpy(board.loop_q[t], board.loop_frame, board.loop_len);
            board.loop_qlen[t] = board.loop_len;
        }
        board.loop_len = 0;
        return true;
    }
    if(!sim_tx_clean()) return true; /* garbled on the RGMII lines: the bridge drops it */
    if(board.module == ModMultigig) { /* through the module's host side, if it is up */
        if(!aq_host_up()) return true;
        board.aq.in_good++;
    }
    return sim_tx(&board.lan, frame, len);
}
size_t hal_mac_rx(uint8_t* buf, size_t max) {
    if(board.wire_pos < board.wire_n && board.ms >= board.wire[board.wire_pos].at_ms) {
        size_t n = board.wire[board.wire_pos].len < max ? board.wire[board.wire_pos].len : max;
        memcpy(buf, board.wire[board.wire_pos].f, n);
        board.wire_pos++;
        return n;
    }
    if(board.ms < board.port_opens_ms && !bridge_looping()) {
        if((int32_t)(board.ms - board.bpdu_ms) < 2000 || max < 64) return 0;
        board.bpdu_ms = board.ms;
        return pvst_frame(buf, false);
    }
    if(board.loop_qn) {
        int h = board.loop_qhead;
        size_t n = board.loop_qlen[h] < max ? board.loop_qlen[h] : max;
        memcpy(buf, board.loop_q[h], n);
        board.loop_qhead = (h + 1) % 6;
        board.loop_qn--;
        board.mac_rx++;
        return n;
    }
    if(board.module == ModMultigig) {
        if(!aq_host_up()) return 0;
        size_t n = sim_rx(&board.lan, buf, max);
        if(n) board.aq.out_good++;
        if(n && !sim_rx_clean()) {
            board.mac_bad++;
            return 0;
        }
        return n;
    }
    size_t n = sim_rx(&board.lan, buf, max);
    if(n && !sim_rx_clean()) { /* garbled on the RGMII lines: the MAC drops it */
        board.mac_bad++;
        return 0;
    }
    return n;
}
bool hal_crystal_ok(void) {
    return !board.xtal_fail;
}
void hal_mem_split(uint16_t* flash_kb, uint16_t* ram_kb) {
    *flash_kb = 192;
    *ram_kb = 128;
}
void hal_enter_bootloader(void) {
}
uint16_t hal_usb_data(void) {
    return board.usb_data;
}

/* queue a command for the instrument, delivered `after_ms` from now */
static void board_cmd(uint8_t type, const void* payload, size_t len, uint32_t after_ms) {
    int i = board.cmd_tail;
    board.cmd[i].len = np_encode(board.cmd[i].data, sizeof(board.cmd[i].data), type, payload, len);
    board.cmd[i].pos = 0;
    board.cmd[i].at_ms = board.ms + after_ms;
    board.cmd[i].from = board.frames_from ? board.frames_from : HalHostFlipper;
    board.cmd_tail = (i + 1) % 4;
}

static void board_start(uint8_t task, const NpConfig* cfg) {
    NpStart st;
    memset(&st, 0, sizeof(st));
    st.task = task;
    if(cfg) st.cfg = *cfg;
    board.dones = 0;
    board.reports = 0;
    board.saw_text = false;
    board_cmd(NP_CMD_START, &st, sizeof(st), 0);
}

/* run the instrument until the current test reports completion */
static bool board_run(void) {
    for(int i = 0; i < 100000 && board.dones == 0; i++) inst_poll();
    return board.dones == 1;
}

static void test_instrument(void) {
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModOptical1G;
    board.b_link = true;
    NpConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.nvp_pct = 66;
    cfg.ber_speeds = NP_SPD_ALL;
    cfg.ber_seconds = 10;
    cfg.blink_ms = 2500;

    board.start_dips = true; /* a module that starts resets the bridge: measure before it has power */
    inst_init();
    board.start_dips = false;
    CHECK(inst.cal_tries == 1 && board.powered == inst.present);
    CHECK(board.hellos == 1 && board.powered && !board.tx_disabled);
    CHECK(inst.bridge_ok && inst.mac_ok);
    /* the boot calibration found the board's windows and took their middles: transmit, the
     * MAC's step 3 (1.5 ns here) with bridge steps 0..8, so step 4; receive, 1.5..2.8 ns,
     * steps 10..19, so step 14 (its 2 ns delay plus one step) */
    CHECK(inst.rgmii.tx_ok && !inst.rgmii.invert && inst.rgmii.step == 3 && inst.rgmii.tx_delay == 4);
    CHECK(inst.rgmii.tx_width == 9 && inst.rgmii.bad[0][3][8] == 0 && inst.rgmii.bad[0][3][9] == RGMII_TX_FRAMES);
    CHECK(inst.rgmii.bad[1][3][4] == RGMII_TX_FRAMES && inst.rgmii.bad[0][0][15] == 0);
    CHECK(!board.txc_inv && board.txc_step == 3 && (board.b_rgcfg1 & 0xF) == 4);
    CHECK(inst.rgmii.rx_ok && inst.rgmii.rx_delay == 14 && inst.rgmii.rx_width == 10);
    CHECK(inst.rgmii.rx_bad[9] == RGMII_RX_FRAMES && inst.rgmii.rx_bad[10] == 0 && inst.rgmii.rx_bad[19] == 0);
    CHECK((board.b_chip & 0x0100) && ((board.b_rgcfg1 >> 10) & 0xF) == 1 && !(board.b_utp_bmcr & 0x4000));
    CHECK(inst.rgmii.rx_long == RGMII_LONG_FRAMES && inst.data_mbps == 1000);
    board_cmd(NP_CMD_HELLO, NULL, 0, 0);
    inst_poll();
    CHECK(board.hellos == 2);

    /* --- bring-up test: checklist, RGMII loopback through the bridge ------- */
    board.usb_data = 480;
    board.rgb_lit = 0;
    board_start(NpTaskBringup, &cfg);
    CHECK(board_run());
    CHECK(board.done.task == NpTaskBringup && board.done.result == NpResultPass);
    CHECK(board.rgb_lit == 0x7FFF); /* every colour of all 5 LEDs lit on its own */
    CHECK(strstr(board.report, "check\n all 15 light") != NULL);
    CHECK(strstr(board.report, "Crystal 25 MHz: OK") != NULL);
    CHECK(strstr(board.report, "Bridge PHY: OK") != NULL);
    CHECK(strstr(board.report, "RGMII 1G loop: 48/48") != NULL);
    CHECK(strstr(board.report, " c3 oooooooooXXXXXXX\n") != NULL && strstr(board.report, "using c3 +0.60 ns") != NULL);
    CHECK(strstr(board.report, " 0-1.8 XXXXXXXXXXooo\n 1.9-4.2 oooooooXXXXXXXXX\n using +2.05 ns") != NULL);
    CHECK(strstr(board.report, "RGMII RX 1514 B 16/16") != NULL && strstr(board.report, "MCU rev 30700518") != NULL);
    CHECK(strstr(board.report, "SFP: OK") != NULL);
    CHECK(strstr(board.report, "USB data: high speed") != NULL);
    CHECK(strstr(board.report, "Button") == NULL); /* Rev C has none */
    CHECK(strstr(board.report, "PASS") != NULL);
    CHECK(!bridge_looping() && board.mac_speed == 1000);
    CHECK((board.b_rgcfg1 & 0xF) == 4 && (board.b_chip & 7) == 0 && !(board.b_utp_bmcr & 0x4000)); /* out of loopback */
    /* a broken RGMII data line and a dead crystal: both caught */
    board.loop_corrupt = true;
    board.xtal_fail = true;
    board_start(NpTaskBringup, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultFail);
    CHECK(strstr(board.report, "RGMII 1G loop: 0/48") != NULL && strstr(board.report, "48 lost") != NULL);
    CHECK(strstr(board.report, "MAC: sent 48, back 0,\n damaged 48") != NULL);
    CHECK(strstr(board.report, "fault: bridge->MCU\n timing or an RXD line") != NULL);
    CHECK(strstr(board.report, "Crystal 25 MHz: FAIL") != NULL);
    CHECK(strstr(board.report, "FAIL: 2 checks") != NULL);
    CHECK(!bridge_looping());
    board.loop_corrupt = board.xtal_fail = false;
    /* frames go out but none come back: the bridge got them all, sent none back */
    board.rgmii_rx_dead = true;
    board_start(NpTaskBringup, &cfg);
    CHECK(board_run());
    CHECK(strstr(board.report, "MAC: sent 48, back 0,\n damaged 0") != NULL);
    CHECK(strstr(board.report, "to bridge: 48/48,\n damaged 0") != NULL);
    CHECK(strstr(board.report, "fault: bridge->MCU\n (RXC PC0") != NULL);
    board.rgmii_rx_dead = false;
    /* the other direction: nothing reaches the bridge */
    board.rgmii_tx_dead = true;
    board_start(NpTaskBringup, &cfg);
    CHECK(board_run());
    CHECK(strstr(board.report, "to bridge: 0/48") != NULL);
    CHECK(strstr(board.report, "fault: MCU->bridge\n (TXC PA2") != NULL);
    board.rgmii_tx_dead = false;
    /* a board whose only clean window needs TXC inverted: 0..0.9 ns, bridge steps 0..6 */
    board.tx_window_inv = true;
    board_start(NpTaskBringup, &cfg);
    CHECK(board_run());
    CHECK(strstr(board.report, "using /0 +0.45 ns") != NULL && strstr(board.report, "RGMII 1G loop: 48/48") != NULL);
    CHECK((board.b_rgcfg1 & 0xF) == 3 && board.txc_inv && board.txc_step == 0);
    board.tx_window_inv = false;
    /* two windows as wide: TXC normal wins the tie */
    board.tx_window_both = true;
    CHECK(rgmii_calibrate(&inst.rgmii) && inst.rgmii.tx_width == 9 && inst.rgmii.bad[1][3][0] == 0);
    CHECK(!inst.rgmii.invert && inst.rgmii.step == 3 && inst.rgmii.tx_delay == 4 && board.txc_step == 3);
    board.tx_window_both = false;
    /* no clean setting at all: a broken data line */
    board.tx_line_broken = true;
    board_start(NpTaskBringup, &cfg);
    CHECK(board_run());
    CHECK(strstr(board.report, "no clean setting") != NULL && board.done.result == NpResultFail);
    board.tx_line_broken = false;
    CHECK(rgmii_calibrate(&inst.rgmii) && board.txc_step == 3 && (board.b_rgcfg1 & 0xF) == 4);
    inst_data_path();
    CHECK(inst.data_mbps == 1000);
    board.usb_data = 0;

    /* --- optical module: DHCP through the 1000BASE-X path ---------------- */
    board.opt_late_duplex = true; /* as measured on a real fiber uplink */
    board_start(NpTaskIp, &cfg);
    CHECK(board_run());
    CHECK(board.done.task == NpTaskIp && board.done.result == NpResultPass);
    CHECK(strstr(board.report, "DHCP OK") != NULL);
    CHECK(strstr(board.report, "IP: 192.168.7.50/24") != NULL);
    CHECK(strstr(board.report, "GW ping:") != NULL);
    CHECK((board.b_chip & 7) == 1 && board.mac_speed == 1000); /* RGMII to 1000BASE-X */
    CHECK(board.mac_fdx);
    board.opt_late_duplex = false;
    CHECK(inst.us.cfg.valid);

    /* --- ping runs until told to stop ------------------------------------ */
    board.needle = "ttl 64";
    board_start(NpTaskPing, &cfg);
    board_cmd(NP_CMD_STOP, NULL, 0, 3500);
    CHECK(board_run());
    CHECK(board.done.task == NpTaskPing && board.done.result == NpResultStopped);
    CHECK(board.saw_text);
    CHECK(strstr(board.report, "Ping 192.168.7.1") != NULL);
    CHECK(strstr(board.report, "0% loss") != NULL);
    board.needle = NULL;

    /* --- a new START replaces a running test ----------------------------- */
    board_start(NpTaskSniffer, &cfg);
    {
        NpStart st2;
        memset(&st2, 0, sizeof(st2));
        st2.task = NpTaskExtIp;
        st2.cfg = cfg;
        board_cmd(NP_CMD_START, &st2, sizeof(st2), 2500);
    }
    CHECK(board_run());
    CHECK(board.done.task == NpTaskSniffer && board.done.result == NpResultStopped);
    board.dones = 0;
    CHECK(board_run());
    CHECK(board.done.task == NpTaskExtIp && board.done.result == NpResultPass);
    CHECK(strstr(board.report, "203.0.113.77") != NULL);

    /* --- live Link on optics: speed and light as data, and the link stays for the next test */
    board_start(NpTaskLink, &cfg);
    board_cmd(NP_CMD_STOP, NULL, 0, 3000);
    board.last_metrics.flags = 0;
    CHECK(board_run() && inst.link_seen);
    CHECK((board.last_metrics.flags & (NP_METRIC_LINK_UP | NP_METRIC_OPTICAL)) == (NP_METRIC_LINK_UP | NP_METRIC_OPTICAL));
    CHECK(board.last_metrics.link_mbps == 1000 && board.last_metrics.pair_map == 0xFF &&
          board.last_metrics.master == -1 && !board.last_metrics.negotiating);
    CHECK(strstr(board.report, "1000BASE-X link up") != NULL);
    CHECK(!(board.last_metrics.flags & NP_METRIC_DOM) == !inst.sfp.has_dom);
    CHECK(np_link_note(&board.last_metrics) == NULL);
    {
        NpMetrics om = {.flags = NP_METRIC_OPTICAL | NP_METRIC_SLOWER};
        CHECK_STR(np_link_note(&om), "1G links only"); /* 10G optics without a link */
    }

    /* --- tests that need a PHY say so on an optical module --------------- */
    board_start(NpTaskTdr, &cfg);
    CHECK(board_run());
    CHECK(board.tdrs >= 2 && !board.tdr.valid && !board.tdr.busy);
    CHECK(board.done.result == NpResultFail);
    board_start(NpTaskBer, &cfg);
    CHECK(board_run());
    CHECK(strstr(board.report, "copper module") != NULL);

    /* --- cable pulled while idle: the lease must be forgotten ------------ */
    board.b_link = false;
    for(int i = 0; i < 4000; i++) inst_poll();
    CHECK(!inst.us.cfg.valid);
    board.b_link = true;

    /* --- module swapped for a copper 88E1111 ----------------------------- */
    board.module = ModNone;
    for(int i = 0; i < 4000; i++) inst_poll();
    CHECK(!inst.module);
    board_start(NpTaskLink, &cfg);
    CHECK(board_run());
    CHECK(strstr(board.report, "No module") != NULL);

    board.module = ModCopper1G;
    board.needle = "Link: 1G Full";
    board_start(NpTaskLink, &cfg);
    board_cmd(NP_CMD_STOP, NULL, 0, 6000); /* a module just plugged in gets 4 s to settle */
    CHECK(board_run());
    CHECK(board.saw_text);
    CHECK(strstr(board.report, "Partner: 10 100 1G") != NULL);
    CHECK(strstr(board.report, "MDI-X Master") != NULL);
    CHECK(strstr(board.report, "Cable: 50-80 m") != NULL);
    CHECK(strstr(board.report, "Polarity rev: 3,6") != NULL);
    CHECK(strstr(board.report, "Skew ns: 0 8 16 0") != NULL);
    CHECK(strstr(board.report, "swapped") == NULL);
    CHECK(strstr(board.report, "crossed") == NULL);
    CHECK(strstr(board.report, "88E1111") != NULL);
    CHECK(board.last_metrics.pair_map == 0xFF && board.last_metrics.mdix == 1);
    CHECK((board.last_metrics.flags & NP_METRIC_ACTIVE_LEN) && board.last_metrics.active_len_m == NP_LEN_CLASS + 1);
    /* the chip can not tell a straight cable from a crossover one: no claim in either state */
    for(int k = 0; k < 2; k++) {
        NutsPhyStatus ps;
        board.m_mdi = k == 1;
        CHECK(nuts_phy_status(&inst.phy, &ps) && ps.link && ps.mdix == !k);
        CHECK(!ps.swap_valid && !ps.swap_cd && ps.pairs_valid && ps.polarity_rev == 2);
    }
    board.m_mdi = false;
    board.needle = NULL;
    /* the driver must have put the module into SGMII mode and advertised all */
    CHECK((board.m_reg[27] & 0x000F) == 0x0004);
    CHECK((board.m_reg[4] & 0x01E0) == 0x01E0 && (board.m_reg[9] & 0x0300) == 0x0300);

    board_start(NpTaskTdr, &cfg);
    CHECK(board_run());
    CHECK(board.tdr.valid && !board.tdr.busy);
    CHECK(board.tdr.pair[0].status == NpTdrOpen && board.tdr.pair[0].distance_dm == 193);
    CHECK(board.tdr.pair[0].amplitude > 0);
    CHECK(board.tdr.pair[2].status == NpTdrShort && board.tdr.pair[2].amplitude < 0);
    CHECK(board.tdr.pair[2].distance_dm == 33);
    CHECK(board.tdr.pair[3].status == NpTdrOk);
    CHECK(board.done.result == NpResultFail); /* a short is a fault */

    /* NVP scales the distance */
    cfg.nvp_pct = 72;
    board_start(NpTaskTdr, &cfg);
    CHECK(board_run());
    CHECK(board.tdr.pair[0].distance_dm == 193 * 72 / 66);
    cfg.nvp_pct = 66;

    /* BER on the live gigabit link: no errors in the simulated PHY */
    cfg.ber_seconds = 3;
    board_start(NpTaskBer, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultPass);
    CHECK(strstr(board.report, "PASS") != NULL && strstr(board.report, "BER: <") != NULL);

    /* a speed the module can not do */
    cfg.ber_speeds = NP_SPD_10000;
    board_start(NpTaskBer, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultFail && strstr(board.report, "can not do") != NULL);
    cfg.ber_speeds = NP_SPD_ALL;

    /* IP test through the copper module: bridge goes to SGMII */
    board_start(NpTaskIp, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultPass);
    CHECK((board.b_chip & 7) == 5 && board.mac_speed == 1000);

    /* static address that is already taken */
    cfg.static_ip = 1;
    memcpy(cfg.ip, sim_gw_ip, 4);
    cfg.mask[0] = cfg.mask[1] = cfg.mask[2] = 255;
    memcpy(cfg.gw, sim_gw_ip, 4);
    board_start(NpTaskIp, &cfg);
    CHECK(board_run());
    CHECK(strstr(board.report, "CONFLICT") != NULL && board.done.result == NpResultFail);
    cfg.static_ip = 0;

    /* self test and SFP info */
    board_start(NpTaskSelfTest, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultPass);
    CHECK(strstr(board.report, "FCLF8521P2BTL") != NULL && strstr(board.report, "C22 @0x56") != NULL);
    board_start(NpTaskSfp, &cfg);
    CHECK(board_run());
    CHECK(strstr(board.report, "Copper, 1.3 Gbit/s") != NULL);
    CHECK(strstr(board.report, "Speeds: 10 100 1G") != NULL);

    /* unknown test number */
    board_start(200, &cfg);
    CHECK(board_run());
    CHECK(strstr(board.report, "Unknown test") != NULL);
}

static void test_remote(void) {
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModCopper1G;
    board.b_link = true;
    board.usb = true;
    inst_init();

    /* nobody talks to a USB-powered board: after 5 s it is a link partner;
     * a host showing up (HELLO at 12 s) ends that */
    board.needle = "Link: 1G";
    board.cable_out_from = 9000; /* the cable moved: 5 s without a link */
    board.cable_out_to = 14000;
    board_cmd(NP_CMD_HELLO, NULL, 0, 18000);
    CHECK(board_run());
    CHECK(board.done.task == NpTaskRemote && board.done.result == NpResultStopped);
    CHECK(board.saw_text);
    CHECK(strstr(board.report, "Remote") != NULL);
    CHECK(strstr(board.report, "Partner: 10 100 1G") != NULL);
    CHECK(strstr(board.report, "USB powered") != NULL);
    CHECK((board.m_reg[4] & 0x01E0) == 0x01E0 && (board.m_reg[9] & 0x0300) == 0x0300);
    CHECK(board.link_on_ms > 5000); /* link LED came on */
    CHECK(board.status_flashes >= 3); /* one flash per 2 s at 1G */
    CHECK(!board.led_link && !board.led_status); /* both off when it ends */
    /* negotiated afresh once, 3 s after the link went, before it came back */
    CHECK(board.an_restarts_cable_out == 1);
    board.needle = NULL;

    /* the host stays quiet for less than 5 s: the board stays idle */
    board.dones = 0;
    for(uint32_t t0 = board.ms; board.ms - t0 < 3000;) inst_poll();
    CHECK(board.dones == 0);

    /* started by the host: host keepalives do not end it, STOP does */
    int hellos = board.hellos;
    board_start(NpTaskRemote, NULL);
    board_cmd(NP_CMD_HELLO, NULL, 0, 1500);
    board_cmd(NP_CMD_STOP, NULL, 0, 3000);
    CHECK(board_run());
    CHECK(board.done.task == NpTaskRemote && board.done.result == NpResultStopped);
    CHECK(board.hellos == hellos + 1);
    CHECK(board.ms >= 3000);

    /* powered by a Flipper (no USB): never starts on its own */
    board.usb = false;
    board.dones = 0;
    for(uint32_t t0 = board.ms; board.ms - t0 < 10000;) inst_poll();
    CHECK(board.dones == 0);

    /* module pulled while running: LEDs say so, the report too */
    board.usb = true;
    board.module = ModNone;
    board.needle = "No module";
    board_cmd(NP_CMD_HELLO, NULL, 0, 9000);
    CHECK(board_run());
    CHECK(board.done.task == NpTaskRemote && board.saw_text);
    CHECK(!inst.module);
    board.needle = NULL;

    /* Flipper early entry into Remote Peer after EEPROM read (inst.module=true) but
     * before INST_PHY_SETTLE_MS (inst.sfp_probed=false, inst.phy_ok=false): must still
     * probe the copper PHY and report the live 10G link instead of "Link: down". */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    board.b_link = false; /* 10G copper: bridge 1G SerDes is down */
    board.usb = false;    /* powered by Flipper only */
    aq_power_up();
    inst_init();
    for(uint32_t t0 = board.ms; board.ms - t0 < 1000;) inst_poll();
    CHECK(inst.module && !inst.phy_ok && !inst.sfp_probed);
    board.needle = "Link: 10G";
    board_start(NpTaskRemote, NULL);
    board_cmd(NP_CMD_STOP, NULL, 0, 7000);
    CHECK(board_run());
    CHECK(inst.phy_ok && board.saw_text);
    CHECK(strstr(board.report, "Link: 10G") != NULL);
    CHECK(strstr(board.report, "Needs USB-C power") != NULL);
    board.needle = NULL;
}


/* the number after `label` in the last report, -1 if the label is missing */
static long rep_num(const char* label) {
    const char* p = strstr(board.report, label);
    return p ? strtol(p + strlen(label), NULL, 10) : -1;
}

static const uint8_t near_mac[6] = {0x02, 0x4E, 0x55, 0x99, 0x99, 0x01};

/* the reflector's answers, frame by frame */
static void test_reflect(void) {
    static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    static const uint8_t far[6] = {0x02, 0x4E, 0x55, 0x77, 0x77, 0x02};
    static const uint8_t other[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x03};
    static uint8_t f[RFL_HDR + 256], sent[RFL_HDR + 256];
    Reflector r;
    RflHdr h;
    memset(&r, 0, sizeof(r));
    r.mbps = 100;

    /* nothing is answered before a HELLO starts a session */
    size_t n = rfl_build(f, sizeof(f), far, near_mac, RflTest, 7, 0);
    CHECK(n == sizeof(f) && rfl_answer(&r, far, f, n) == 0 && !r.active);
    /* HELLO, broadcast: HERE, from the far end to the near one */
    n = rfl_build(f, 20, bcast, near_mac, RflHello, 7, 0);
    CHECK(n == RFL_MIN);
    CHECK(rfl_answer(&r, far, f, n) == RFL_MIN && r.active && r.fresh && r.session == 7);
    CHECK(rfl_parse(f, RFL_MIN, &h) && h.kind == RflHere && h.session == 7 && h.far_mbps == 100);
    CHECK(memcmp(f, near_mac, 6) == 0 && memcmp(f + 6, far, 6) == 0);
    /* test frames come back with the count, payload untouched */
    r.phy_err = 3;
    r.phy_err_valid = true;
    for(uint32_t seq = 0; seq < 3; seq++) {
        n = rfl_build(sent, sizeof(sent), far, near_mac, RflTest, 7, seq);
        memcpy(f, sent, n);
        CHECK(rfl_answer(&r, far, f, n) == n);
        CHECK(rfl_parse(f, n, &h) && h.kind == RflEcho && h.seq == seq && h.far_rx == seq + 1);
        CHECK(h.far_err == 3 && (h.flags & RFL_FLAG_ERR_VALID) && rfl_payload_ok(f, sent, n));
        CHECK(memcmp(f, near_mac, 6) == 0 && memcmp(f + 6, far, 6) == 0);
    }
    /* the pattern exercises every data line both ways */
    uint8_t or_all = 0, and_all = 0xFF;
    for(size_t i = RFL_HDR; i < n; i++) {
        or_all |= sent[i];
        and_all &= sent[i];
    }
    CHECK(or_all == 0xFF && and_all == 0x00);
    sent[RFL_HDR + 9] ^= 0x10;
    CHECK(!rfl_payload_ok(f, sent, n));
    /* ignored: another session, another board's address, our own answers, other frames */
    n = rfl_build(f, sizeof(f), far, near_mac, RflTest, 8, 9);
    CHECK(rfl_answer(&r, far, f, n) == 0);
    n = rfl_build(f, sizeof(f), other, near_mac, RflTest, 7, 9);
    CHECK(rfl_answer(&r, far, f, n) == 0);
    n = rfl_build(f, sizeof(f), far, near_mac, RflEcho, 7, 9);
    CHECK(rfl_answer(&r, far, f, n) == 0);
    n = rfl_build(f, RFL_MIN, other, near_mac, RflHello, 7, 0); /* HELLO to someone else */
    CHECK(rfl_answer(&r, far, f, n) == 0);
    memset(f, 0, 64);
    f[12] = 0x08;
    CHECK(rfl_answer(&r, far, f, 64) == 0 && r.rx == 3);
    /* STATUS: the totals */
    n = rfl_build(f, RFL_MIN, far, near_mac, RflStatusReq, 7, 0);
    CHECK(rfl_answer(&r, far, f, n) == RFL_MIN);
    CHECK(rfl_parse(f, n, &h) && h.kind == RflStatus && h.far_rx == 3 && h.far_err == 3);
    /* a new HELLO starts over */
    n = rfl_build(f, RFL_MIN, far, near_mac, RflHello, 9, 0);
    CHECK(rfl_answer(&r, far, f, n) == RFL_MIN && r.session == 9 && r.rx == 0 && r.phy_err == 0);
}

/* the near end: frames out to a simulated peer and back */
static void test_loss(void) {
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModCopper1G;
    board.b_link = true;
    inst_init();
    NpConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.ber_speeds = NP_SPD_ALL;
    cfg.ber_seconds = 2;

    /* nobody at the far end */
    board_start(NpTaskLoss, &cfg);
    CHECK(board_run());
    CHECK(board.done.task == NpTaskLoss && board.done.result == NpResultFail);
    CHECK(strstr(board.report, "No answer from a nuts") != NULL);

    /* a clean cable */
    board.lan.peer = true;
    board.lan.peer_r.phy_err_valid = true;
    board_start(NpTaskLoss, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultPass);
    CHECK(rep_num("Sent: ") > 100 && rep_num("Back: ") == rep_num("Sent: "));
    CHECK(rep_num("Lost out: ") == 0 && rep_num("Lost back: ") == 0);
    CHECK(rep_num("PHY errors here: ") == 0 && rep_num("PHY errors far: ") == 0);
    CHECK(strstr(board.report, "Packet Loss  1G") != NULL && strstr(board.report, "PASS") != NULL);
    CHECK(strstr(board.report, "Corrupted") == NULL && strstr(board.report, "no totals") == NULL);
    CHECK(board.lan.peer_r.rx == (uint32_t)rep_num("Sent: ") && board.mac_speed == 1000);

    /* losses both ways and far PHY errors: each put down to the right direction */
    board.lan.peer_drop_out = 97;
    board.lan.peer_drop_back = 89;
    board.lan.peer_err_every = 500;
    board_start(NpTaskLoss, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultFail && strstr(board.report, "FAIL") != NULL);
    CHECK(board.lan.peer_dropped_out > 0 && board.lan.peer_dropped_back > 0);
    CHECK(rep_num("Lost out: ") == (long)board.lan.peer_dropped_out);
    CHECK(rep_num("Lost back: ") == (long)board.lan.peer_dropped_back);
    CHECK(rep_num("PHY errors far: ") == (long)board.lan.peer_r.phy_err && board.lan.peer_r.phy_err > 0);
    CHECK(rep_num("Sent: ") - rep_num("Back: ") == rep_num("Lost out: ") + rep_num("Lost back: "));
    board.lan.peer_drop_out = board.lan.peer_drop_back = board.lan.peer_err_every = 0;

    /* frames that come back changed */
    board.lan.peer_corrupt = 50;
    board_start(NpTaskLoss, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultFail);
    CHECK(rep_num("Corrupted: ") == (long)board.lan.peer_corrupted && board.lan.peer_corrupted > 0);
    board.lan.peer_corrupt = 0;

    /* optical modules at both ends: no PHY to read here */
    board.module = ModOptical1G;
    inst_forget_module();
    board_start(NpTaskLoss, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultPass && strstr(board.report, "PHY errors here: n/a") != NULL);

    /* stopped by the host part way */
    cfg.ber_seconds = 60;
    board_start(NpTaskLoss, &cfg);
    board_cmd(NP_CMD_STOP, NULL, 0, 3000);
    CHECK(board_run());
    CHECK(board.done.result == NpResultStopped && board.ms < 60000);
}

static void wire_add(uint32_t at_ms, const uint8_t dst[6], uint8_t kind, uint32_t session, uint32_t seq) {
    int i = board.wire_n++;
    board.wire[i].len = rfl_build(board.wire[i].f, kind == RflTest ? 128 : RFL_MIN, dst, near_mac, kind, session, seq);
    board.wire[i].at_ms = at_ms;
}

/* the far end: a board alone on USB power answers a loss test from the cable */
static void test_remote_reflect(void) {
    static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    static const uint8_t other[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x03};
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModCopper1G;
    board.b_link = true;
    board.usb = true;
    inst_init();

    /* it starts as a remote peer at 5 s; frames from the cable at 8 s */
    wire_add(8000, bcast, RflHello, 0x1234, 0);
    for(uint32_t seq = 0; seq < 3; seq++) wire_add(8001 + seq, inst.mac, RflTest, 0x1234, seq);
    wire_add(8005, inst.mac, RflTest, 0x9999, 3); /* another session */
    wire_add(8006, other, RflTest, 0x1234, 4); /* another board */
    wire_add(8007, inst.mac, RflStatusReq, 0x1234, 0);
    board.needle = "Loss test: ready";
    board_cmd(NP_CMD_HELLO, NULL, 0, 12000);
    CHECK(board_run());
    CHECK(board.done.task == NpTaskRemote && board.saw_text);
    CHECK((board.b_chip & 7) == 5 && board.mac_speed == 1000); /* bridge in SGMII, MAC at 1G */
    CHECK(board.wire_pos == board.wire_n && board.lan.rfl_out_n == 5);
    RflHdr h;
    CHECK(rfl_parse(board.lan.rfl_out[0], board.lan.rfl_out_len[0], &h) && h.kind == RflHere);
    CHECK(h.session == 0x1234 && h.far_mbps == 1000);
    CHECK(memcmp(board.lan.rfl_out[0], near_mac, 6) == 0 && memcmp(board.lan.rfl_out[0] + 6, inst.mac, 6) == 0);
    uint8_t sent[128];
    for(uint32_t seq = 0; seq < 3; seq++) {
        const uint8_t* f = board.lan.rfl_out[1 + seq];
        rfl_build(sent, sizeof(sent), inst.mac, near_mac, RflTest, 0x1234, seq);
        CHECK(board.lan.rfl_out_len[1 + seq] == 128 && rfl_parse(f, 128, &h) && h.kind == RflEcho);
        CHECK(h.seq == seq && h.far_rx == seq + 1 && rfl_payload_ok(f, sent, 128));
        CHECK(memcmp(f, near_mac, 6) == 0);
    }
    CHECK(rfl_parse(board.lan.rfl_out[4], board.lan.rfl_out_len[4], &h) && h.kind == RflStatus);
    CHECK(h.far_rx == 3 && h.far_err == 0 && (h.flags & RFL_FLAG_ERR_VALID));
    CHECK(strstr(board.report, "Loss test: 3 frames") != NULL);
    board.needle = NULL;
}



/* ---- one multi-gig module for everything --------------------------------- */

static void board_type(const char* text, uint32_t after_ms);
static void con_clear(void);
static void idle_for(uint32_t ms);
static bool term_until(const char* needle, uint32_t max_ms);
static void board_type(const char* text, uint32_t after_ms);

/* A board whose 1G receive side fails the boot check (as the first ones do): traffic
 * tests run at 100M; Link, TDR and BER do not pass data through the MCU and keep the
 * full rate; optical modules (1000BASE-X, 1G only) are refused with the reason. */
static void test_data_path_100(void) {
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    board.rx_long_bad = true;
    aq_power_up();
    board.deadline_ms = 300000;
    inst_init();
    CHECK(inst.rgmii.tx_ok && inst.rgmii.rx_long == 0 && inst.data_mbps == 100);
    NpConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.ber_speeds = NP_SPD_ALL;
    cfg.ber_seconds = 2;

    board_start(NpTaskSelfTest, &cfg);
    CHECK(board_run());
    /* the last report: the board's lines and the module's together */
    CHECK(strstr(board.report, "RGMII timing: OK (try ") != NULL &&
          strstr(board.report, ")\nData path: 100M\n (1G receive fails)\n") != NULL);
    CHECK(strstr(board.report, "SFP: FS\n SFP-10G-T\nPHY: AQR113C") != NULL);
    board_start(NpTaskSfp, &cfg);
    CHECK(board_run());
    CHECK(strstr(board.report, "IP tests: at 100M (SGMII)") != NULL);

    /* DHCP: the module's cable side offers 100M only, its data side SGMII at 100M */
    board_start(NpTaskIp, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultPass && strstr(board.report, "IP: 192.168.7.50/24") != NULL);
    CHECK(aq_link_speed() == 100 && (board.b_chip & 7) == 5 && board.mac_speed == 100);
    CHECK(!(board.aq.vend_prov & 0x8000) && (board.aq.an_adv & 0x0100));

    /* Link keeps the full rate */
    board.needle = "Link: 10G Full";
    board_start(NpTaskLink, &cfg);
    CHECK(board_run());
    board.needle = NULL;

    /* nothing on the bridge's serial input: the report says what each end sees */
    board.serdes_dead = true;
    inst.adv_valid = false;
    board.deadline_ms = board.ms + 120000;
    board_start(NpTaskIp, &cfg);
    CHECK(board_run());
    CHECK(strstr(board.report, "no link to the module's\ndata side") != NULL);
    CHECK(strstr(board.report, "Bridge serial: no sync, no link,\n sending config\n SSR 0004") != NULL);
    CHECK(strstr(board.report, "Module host: ") != NULL && strstr(board.report, " 100M 004B 1G 004B\n") != NULL);
    board.serdes_dead = false;

    /* a module that passes a 1.25 GBd signal only at the reduced rate (RS0 low, the
     * default): with the 10G rate selected the bridge gets no sync */
    board.rs_needs_low = true;
    CHECK(!board.rs0 && !board.rs1);
    con_clear();
    board_type("\x1drgb 2 255 128 0\r", 0);
    CHECK(term_until("nuts> ", 2000) && strstr(board.term, "RGB 2: 255 128 0") != NULL);
    CHECK(board.rgb[2][0] == 255 && board.rgb[2][1] == 128 && board.rgb[2][2] == 0);
    con_clear();
    board_type("rgb 5 1 1 1\r", 0);
    CHECK(term_until("nuts> ", 2000) && strstr(board.term, "rgb <led 0-4>") != NULL);
    con_clear();
    board_type("led bright 64\r", 0);
    CHECK(term_until("nuts> ", 2000) && strstr(board.term, "64/255") != NULL && hal_rgb_get_brightness() == 64);
    con_clear();
    board_type("led off\r", 0);
    CHECK(term_until("nuts> ", 2000) && leds_phase() == LedPhaseManual && board.rgb[2][0] == 0);
    con_clear();
    board_type("led demo\r", 0);
    CHECK(term_until("nuts> ", 2000) && leds_phase() == LedPhaseBoot);
    con_clear();
    board_type("led auto\r", 0);
    CHECK(term_until("nuts> ", 2000) && leds_phase() == LedPhaseStatus);
    con_clear();
    board_type("rs 1 1\r", 0);
    CHECK(term_until("nuts> ", 2000) && strstr(board.term, "RS0 1, RS1 1") != NULL && board.rs0 && board.rs1);
    inst.adv_valid = false;
    board.deadline_ms = board.ms + 120000;
    board_start(NpTaskIp, &cfg);
    CHECK(board_run());
    CHECK(strstr(board.report, "Bridge serial: no sync, no link,\n sending config\n SSR 0004") != NULL);
    CHECK(strstr(board.report, " RS0 1 RS1 1\n") != NULL);
    con_clear();
    board_type("rs 0 0\r", 0);
    CHECK(term_until("nuts> ", 2000) && !board.rs0 && !board.rs1);
    inst.adv_valid = false;
    board_start(NpTaskIp, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultPass && board.mac_speed == 100);
    board.rs_needs_low = false;

    /* the console can lift the limit (after a board fix) and give it back */
    con_clear();
    board_type("rgmii speed 1000\r", 0);
    CHECK(term_until("nuts> ", 2000) && strstr(board.term, "Data path: 1000M (set)") != NULL && inst.data_mbps == 1000);
    con_clear();
    board_type("rgmii speed auto\r", 0);
    CHECK(term_until("nuts> ", 2000) && strstr(board.term, "Data path: 100M (from the check)") != NULL);
    con_clear();
    board_type("rgmii\r", 0);
    CHECK(term_until("nuts> ", 5000) && strstr(board.term, "RGMII RX 1514 B 0/16\r\nData path: 100M\r\n") != NULL);

    /* a 1G-only Packet Loss is refused with the reason */
    cfg.ber_speeds = NP_SPD_1000F;
    board_start(NpTaskLoss, &cfg);
    CHECK(board_run());
    CHECK(strstr(board.report, "runs at 100M at most") != NULL);
    cfg.ber_speeds = NP_SPD_ALL;

    /* an optical module: 1000BASE-X is 1G or nothing */
    board.module = ModOptical1G;
    inst_forget_module();
    board_start(NpTaskIp, &cfg);
    CHECK(board_run());
    CHECK(board.done.result != NpResultPass && strstr(board.report, "Optical modules need\nthe 1G data path") != NULL);
}

static void test_multigig(void) {
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    aq_power_up();
    board.deadline_ms = 300000; /* watchdog: a hang fails the test instead */
    inst_init();
    NpConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.ber_speeds = NP_SPD_ALL;
    cfg.ber_seconds = 2;

    /* SFP Info: its EEPROM does not say copper (Linux's list does); the PHY is only
     * identified once the module has settled (it returns garbage IDs before) */
    board_start(NpTaskSfp, &cfg);
    CHECK(board_run());
    CHECK(strstr(board.report, "SFP-10G-T") != NULL && strstr(board.report, "Copper, 10.3 Gbit/s") != NULL);
    CHECK(strstr(board.report, "PHY: AQR113C") != NULL && strstr(board.report, "Access: RollBall") != NULL);
    CHECK(strstr(board.report, "Speeds: 10 100 1G 2.5G 5G 10G") != NULL);
    CHECK(board.ms >= 4000);

    /* Link at full rate: 10G, SNR, the data side on XFI; transmitters enabled */
    board.needle = "Link: 10G Full";
    board_start(NpTaskLink, &cfg);
    board_cmd(NP_CMD_STOP, NULL, 0, 4000);
    CHECK(board_run());
    CHECK(board.saw_text && strstr(board.report, "Data side: XFI") != NULL);
    CHECK(strstr(board.report, "SNR margin dB:\n 12.0 12.5 13.0 13.5") != NULL);
    CHECK(board.aq.txdis == 0);
    board.needle = NULL;

    /* BER at 10G */
    cfg.ber_speeds = NP_SPD_10000;
    board_start(NpTaskBer, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultPass && strstr(board.report, "BER  10G") != NULL);
    cfg.ber_speeds = NP_SPD_ALL;
    /* at 1G this PHY has no error counter: said so, and no fault */
    board.aq.partner_max = 1000;
    inst_link_gone();
    board_start(NpTaskBer, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultInfo && strstr(board.report, "bit errors at 1G") != NULL);
    inst_link_gone();
    board_start(NpTaskRunAll, &cfg);
    CHECK(board_run()); /* (this cable has bad pairs: Run All fails for those) */
    CHECK(suite_book()->link_mbps == 1000 && suite_book()->ber_none && !suite_book()->ber_ran);
    CHECK(strstr(board.report, "No error counter at 1G") != NULL);
    NpPage bp;
    for(uint8_t i = 0; i < suite_book()->page_count; i++)
        if(suite_book()->page_kinds[i] == NpPageSnrBer) CHECK(suite_render_page(i, &bp) && bp.result != NpResultFail);
    NpResults nr;
    memset(&nr, 0, sizeof(nr));
    nr.have = 1u << NpViewBer;
    nr.ber.done = 1;
    nr.ber.mbps = 1000;
    NpSummary ns;
    np_summary(&nr, NpPageSnrBer, false, &ns);
    CHECK_STR(ns.text, "No counter at 1G");
    CHECK(ns.tone == NpTonePlain);
    nr.have |= 1u << NpViewBert; /* counts of any size fit the Flipper's line */
    nr.ber.total_s = 10;
    nr.ber.ldpc_avg_x1000 = 1860;
    nr.bert.mbps = 10000;
    nr.bert.far_ok = 1;
    static const struct { uint32_t n; const char* ber; const char* bert; } counts[] = {
        {1, "1 error, 1.86 passes", "1 bad at 10G"},
        {9999, "9999 errors", "9999 bad at 10G"},
        {12999, "12k errors", "12k bad at 10G"},
        {8181938, "8.1M errors", "8.1M bad at 10G"},
        {4000000000u, "4000M errors", "4000M bad at 10G"},
    };
    for(unsigned i = 0; i < 5; i++) {
        nr.ber.errors = nr.bert.bad_back = counts[i].n;
        np_summary(&nr, NpPageSnrBer, false, &ns);
        CHECK_STR(ns.text, counts[i].ber);
        np_summary(&nr, NpPageBert, false, &ns);
        CHECK_STR(ns.text, counts[i].bert);
        CHECK(ns.tone == NpToneBad);
    }
    board.aq.partner_max = 0;
    inst_link_gone();

    /* TDR: the PHY's own cable test (Aquantia's register map) */
    uint32_t t_tdr = board.ms;
    board.aq.no_link = true; /* two pairs that touch */
    board_start(NpTaskTdr, &cfg);
    CHECK(board_run());
    CHECK(board.tdr.valid && !board.tdr.busy && board.ms - t_tdr >= 3000);
    CHECK(board.tdr.pair[0].status == NpTdrOpen && board.tdr.pair[0].distance_dm == 220); /* 23 m of the PHY's, at 69% */
    CHECK(board.tdr.pair[1].status == NpTdrOk && board.tdr.pair[1].distance_dm == 60); /* the waveform's */
    CHECK(board.tdr.pair[2].status == NpTdrCrossD && board.tdr.pair[2].distance_dm == 86);
    CHECK(board.tdr.pair[3].status == NpTdrHighZ && board.tdr.pair[3].distance_dm == 115);
    CHECK(board.tdr.msg[0] == 0 && board.done.result == NpResultFail);
    CHECK((board.aq.diag_ctrl & 0xE000) == 0); /* normal diagnostics */
    board.aq.no_link = false; /* it links in between, but only one names the other: they touch */
    board_start(NpTaskTdr, &cfg);
    CHECK(board_run() && board.tdr.pair[2].status == NpTdrCrossD);
    board.aq.diag_split = true; /* each names the other, and the cable links: split */
    board_start(NpTaskTdr, &cfg);
    CHECK(board_run() && board.done.result == NpResultFail && board.tdr.pair[2].status == NpTdrSplitB);
    CHECK(board.tdr.pair[1].status == NpTdrSplitC && board.tdr.pair[0].status == NpTdrOk);
    CHECK_STR(np_tdr_name(board.tdr.pair[2].status), "Split with B");
    CHECK(np_tdr_tone(NpTdrSplitD) == NpToneBad);
    NpTdr one, echo; /* 1 m, and the first echo the waveform can see: not the same */
    memset(&one, 0, sizeof(one));
    memset(&echo, 0, sizeof(echo));
    one.pair[0].status = one.pair[1].status = NpTdrShort;
    one.pair[0].distance_dm = 10;
    one.pair[1].distance_dm = 29;
    echo.pair[0].distance_dm = echo.pair[1].distance_dm = 24;
    aqr_tdr_merge(&one, &echo);
    CHECK(one.pair[0].distance_dm == 10 && one.pair[1].distance_dm == 24);
    one.pair[0].status = echo.pair[0].status = NpTdrOpen; /* a wire missing at the far end, as measured */
    one.pair[0].distance_dm = 48;
    echo.pair[0].distance_dm = 29;
    aqr_tdr_merge(&one, &echo);
    CHECK(one.pair[0].distance_dm == 29);
    for(int i = 0; i < 4; i++) one.pair[i].status = NpTdrOk;
    CHECK(!np_tdr_fault(&one));
    one.valid = 1;
    one.pair[1].status = NpTdrOpen; /* one pair open is a fault, four are an unplugged cable */
    CHECK(np_tdr_fault(&one));
    nr.tdr = one;
    np_summary(&nr, NpPageTdr, true, &ns);
    CHECK(strncmp(ns.text, "B Open", 6) == 0 && ns.tone == NpToneBad);
    for(int i = 0; i < 4; i++) one.pair[i].status = NpTdrOpen;
    CHECK(!np_tdr_fault(&one));
    NpTdr mix = board.tdr; /* one pair with a dead short: what linked was luck */
    mix.pair[1].status = NpTdrCrossC;
    mix.pair[2].status = NpTdrCrossB;
    CHECK(np_tdr_may_split(&mix));
    mix.pair[3].status = NpTdrShort;
    mix.pair[1].distance_dm = NP_TDR_NEAR;
    mix.pair[2].distance_dm = 24;
    np_tdr_split(&mix, true);
    CHECK(mix.pair[2].distance_dm == NP_TDR_NEAR); /* one fault, one place */
    CHECK(mix.pair[1].status == NpTdrEitherC && strcmp(np_tdr_name(mix.pair[1].status), "Split/touch C") == 0);
    board.aq.diag_split = false;
    board.aq.diag_near = true; /* 0 m is this end, not a distance to take from another echo */
    board.aq.no_link = true;
    board_start(NpTaskTdr, &cfg);
    CHECK(board_run() && board.tdr.pair[0].status == NpTdrCrossB && board.tdr.pair[0].distance_dm == NP_TDR_NEAR);
    CHECK(board.tdr.pair[1].status == NpTdrLowZ && board.tdr.pair[1].distance_dm == NP_TDR_NEAR);
    CHECK(board.tdr.pair[2].status == NpTdrShort && board.tdr.pair[2].distance_dm == 19);
    CHECK(board.tdr.pair[3].status == NpTdrShort && board.tdr.pair[3].distance_dm == NP_TDR_NEAR);
    nr.have = 1u << NpViewTdr; /* the summary names the worst pair, not the first */
    nr.tdr = board.tdr;
    nr.tdr.pair[0].status = NpTdrLowZ;
    np_summary(&nr, NpPageTdr, true, &ns);
    CHECK(strncmp(ns.text, "C Short 6 ft", 12) == 0);
    CHECK(ns.tone == NpToneBad);
    board.aq.diag_near = board.aq.no_link = false;
    board.aq.diag_split = true;
    board.aq.partner_max = 100; /* 100M needs two pairs: that proves nothing about B and C */
    board_start(NpTaskTdr, &cfg);
    CHECK(board_run() && board.tdr.pair[2].status == NpTdrEitherB && np_tdr_tone(NpTdrEitherB) == NpToneBad);
    board.aq.diag_split = false;
    board.aq.partner_max = 0;
    /* a module whose PHY firmware drops the request: said so, not four good pairs */
    board.aq.diag_ignored = true;
    board.aq.diag_done = false;
    board_start(NpTaskTdr, &cfg);
    CHECK(board_run());
    CHECK(!board.tdr.valid && strcmp(board.tdr.msg, "Module ignores cable test") == 0);
    CHECK(board.done.result == NpResultFail);
    board.aq.diag_ignored = false;
    board.aq.diag_done = true;
    /* the same at a terminal */
    con_clear();
    board_type("\x1d", 0);
    CHECK(term_until("nuts> ", 1000));
    board_type("tdr\r", 0);
    CHECK(term_until("[fail]", 20000));
    CHECK(strstr(board.term, "TDR (NVP 66 %)") != NULL);
    CHECK(strstr(board.term, "Pair 1,2: open at 22.0 m") != NULL);
    CHECK(strstr(board.term, "Pair 3,6: OK, terminated\r\n") != NULL);
    CHECK(strstr(board.term, "Pair 4,5: shorted to 7,8 at 8.6 m") != NULL);
    CHECK(strstr(board.term, "Pair 7,8: high impedance at 11.5 m") != NULL);
    /* its PHY by hand, through RollBall */
    con_clear();
    board_type("mdio rb 1 2\r", 0);
    CHECK(term_until("nuts> ", 3000) && strstr(board.term, "1.0002 = 31C3") != NULL);
    con_clear();
    board_type("mdio rb 30 31c\r", 0);
    CHECK(term_until("nuts> ", 3000) && strstr(board.term, "30.031C = ") != NULL);
    /* a module whose RollBall never finishes a command: the report says what detection saw */
    inst_forget_module();
    board.rb_busy_until = 0xFFFFFFFFu;
    board_start(NpTaskSfp, &cfg);
    CHECK(board_run());
    CHECK(strstr(board.report, "PHY: not reachable") != NULL);
    CHECK(strstr(board.report, "Probe: RB T02 T02 56 0082 0000\n") != NULL);
    CHECK(strstr(board.report, "Took C22 @0x56, ID 00822000") != NULL);
    board.rb_busy_until = 0;
    inst_forget_module();
    con_clear();
    board_type("i2c scan\r", 0);
    CHECK(term_until("nuts> ", 3000) && strstr(board.term, "I2C: 50 51 56\r\n") != NULL);

    /* DHCP: the same module drops to 1G with SGMII on its data side */
    board_start(NpTaskIp, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultPass && strstr(board.report, "IP: 192.168.7.50/24") != NULL);
    CHECK(board.aq.cfg[0] == 0x004B && board.aq.cfg[1] == 0x004B && board.aq.cfg[2] == 0x004B);
    CHECK(board.aq.cfg[3] == 0x0100 && board.aq.cfg[4] == 0x0100 && board.aq.cfg[5] == 0x0100);
    CHECK(board.aq.start_rate == 0 && !(board.aq.sc & 0x0800)); /* writing it sends the real PHY into restarts */
    CHECK(aq_link_speed() == 1000 && (board.b_chip & 7) == 5 && board.mac_speed == 1000);

    /* caught while its firmware restarts: wait for it, and write no reset bit back */
    inst_link_gone();
    memset(board.aq.cfg, 0, sizeof(board.aq.cfg));
    for(int i = 0; i < 6; i++) board.aq.cfg[i] = 0x0100;
    board.aq.restart_until = board.ms + 6000;
    board_start(NpTaskIp, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultPass && board.aq.cfg[2] == 0x004B && board.ms > board.aq.restart_until);

    /* a supply dip reset the bridge behind our back: it is set up again, delays and all */
    inst_link_gone();
    hal_bridge_reset();
    CHECK((board.b_rgcfg1 & 0xF) != inst.rgmii.tx_delay);
    board_start(NpTaskIp, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultPass && inst.link_mbps == 1000);
    CHECK((board.b_chip & 7) == 5 && (board.b_rgcfg1 & 0xF) == inst.rgmii.tx_delay);

    /* one frame lost in the check at power-up must not mean 100M until the next one */
    inst.data_mbps = 100;
    inst.cal_tries = 3;
    inst_link_gone();
    board_start(NpTaskIp, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultPass && inst.data_mbps == 1000 && inst.link_mbps == 1000 && inst.cal_tries == 4);

    /* a module looked at in the middle of a restart: all its speeds are still found */
    inst_forget_module();
    board.aq.restart_until = board.ms + 6000;
    board_start(NpTaskSfp, &cfg);
    CHECK(board_run());
    CHECK((inst.phy.supported & (NP_SPD_2500 | NP_SPD_5000 | NP_SPD_10000)) == (NP_SPD_2500 | NP_SPD_5000 | NP_SPD_10000));

    /* a test that needs more current than the supply has says so, and the module starts afresh */
    board.weak_supply = true;
    board_start(NpTaskRfSweep, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultFail && board.powered && !inst.phy_ok);
    CHECK(inst.supply_dip && !suite_module_ready());
    CHECK(strstr(board.report, "Crosstalk\n") != NULL && strstr(board.report, "module restarted") != NULL);
    board.weak_supply = false;
    board_start(NpTaskRfSweep, &cfg);
    CHECK(board_run());
    CHECK(board.done.result != NpResultFail && strstr(board.report, "module restarted") == NULL && !inst.supply_dip);
    /* a first row that reads far too high does not become the worst one */
    static const uint16_t two[2] = {10, 100};
    NpXtalk clean, odd;
    CHECK(aqr_next_scan(&inst.phy, two, 2, &clean, NULL) && clean.freqs == 2 && clean.done);
    board.tone_glitch = 6;
    CHECK(aqr_next_scan(&inst.phy, two, 2, &odd, NULL) && !board.tone_glitch);
    CHECK(memcmp(&clean, &odd, sizeof(odd)) == 0 && clean.dbm[0][0] < -17);

    /* the blinker tells the speed the link really has */
    board.needle = "Link: 1G";
    board.saw_text = false;
    board_start(NpTaskBlink, &cfg);
    board_cmd(NP_CMD_STOP, NULL, 0, 9000);
    CHECK(board_run());
    CHECK(board.saw_text && strstr(board.report, "10G") == NULL);

    /* back to the full rate for a link test: the multi-gig host side is untouched */
    board.needle = "Link: 10G Full";
    board_start(NpTaskLink, &cfg);
    board_cmd(NP_CMD_STOP, NULL, 0, 3000);
    CHECK(board_run());
    CHECK(board.saw_text && strstr(board.report, "Data side: XFI") != NULL);
    board.needle = NULL;

    /* the loss test at 1G through it, and again DHCP: no second bounce of the PHY */
    board.lan.peer = true;
    board.lan.peer_r.phy_err_valid = true;
    board_start(NpTaskLoss, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultPass && strstr(board.report, "Packet Loss  1G") != NULL);
    CHECK(rep_num("Lost out: ") == 0 && rep_num("Lost back: ") == 0);
    board.lan.peer = false;

    /* no DHCP server: the report says whether frames reached the module */
    board.lan.silent = true;
    board_start(NpTaskIp, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultFail && strstr(board.report, "No DHCP answer") != NULL);
    CHECK(strstr(board.report, "Module data side:") != NULL && rep_num(" from board ") > 0);
    board.lan.silent = false;

    /* a module whose own controller undoes the setting: said so plainly */
    board.module = ModNone;
    for(uint32_t t0 = board.ms; board.ms - t0 < 1500;) inst_poll();
    board.module = ModMultigig;
    aq_power_up();
    board.aq.controller_restores = true;
    board_start(NpTaskIp, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultFail && strstr(board.report, "is not ready") != NULL);
    CHECK(!board.deadline_hit);
    board.deadline_ms = 0;
}

/* the far end: a multi-gig module answers a loss test at 1G */
static void test_multigig_far(void) {
    static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    aq_power_up();
    board.aq.partner_max = 1000; /* the tester at the near end runs a loss test: 1G */
    board.usb = true;
    board.deadline_ms = 60000;
    inst_init();
    wire_add(14000, bcast, RflHello, 0x77, 0);
    wire_add(14001, inst.mac, RflTest, 0x77, 0);
    wire_add(14002, inst.mac, RflStatusReq, 0x77, 0);
    board_cmd(NP_CMD_HELLO, NULL, 0, 18000);
    CHECK(board_run());
    CHECK(board.done.task == NpTaskRemote && board.lan.rfl_out_n == 3);
    RflHdr h;
    CHECK(rfl_parse(board.lan.rfl_out[1], board.lan.rfl_out_len[1], &h) && h.kind == RflEcho && h.far_mbps == 1000);
    CHECK(board.aq.cfg[2] == 0x004B && (board.b_chip & 7) == 5 && !board.deadline_hit);

    /* its module restarts by itself in between: it answers all the same */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    aq_power_up();
    board.aq.partner_max = 1000;
    board.aq.forgets_at = 16000;
    board.usb = true;
    board.deadline_ms = 90000;
    inst_init();
    wire_add(14000, bcast, RflHello, 0x77, 0);
    wire_add(30000, bcast, RflHello, 0x78, 0);
    wire_add(30001, inst.mac, RflTest, 0x78, 0);
    board_cmd(NP_CMD_HELLO, NULL, 0, 34000);
    CHECK(board_run());
    CHECK(board.lan.rfl_out_n == 3 && !board.aq.forgets_at && board.aq.cfg[2] == 0x004B);
    board.deadline_ms = 0;

    /* the same far end on a board whose data path runs at 100M: a 1G loss test gets no
     * answers (rather than lossy ones), and its screen says why; at 100M it answers */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    board.rx_long_bad = true;
    aq_power_up();
    board.aq.partner_max = 1000;
    board.usb = true;
    board.deadline_ms = 60000;
    inst_init();
    CHECK(inst.data_mbps == 100);
    board.needle = "Link: 1G\nLoss tests: 100M only";
    wire_add(14000, bcast, RflHello, 0x77, 0);
    wire_add(14001, inst.mac, RflTest, 0x77, 0);
    board_cmd(NP_CMD_HELLO, NULL, 0, 18000);
    CHECK(board_run() && board.saw_text && board.lan.rfl_out_n == 0);
    board.needle = NULL;
    board.saw_text = false;
    board.deadline_ms = 0;
}

/* ---- the text console: a person at a terminal -------------------------- */

/* raw bytes as typed, delivered `after_ms` from now */
static void board_type(const char* text, uint32_t after_ms) {
    int i = board.cmd_tail;
    size_t n = strlen(text);
    memcpy(board.cmd[i].data, text, n);
    board.cmd[i].len = n;
    board.cmd[i].pos = 0;
    board.cmd[i].from = HalHostUsb;
    board.cmd[i].at_ms = board.ms + after_ms;
    board.cmd_tail = (i + 1) % 4;
}

/* a fresh screen for the next step */
static void con_clear(void) {
    board.term_len = 0;
    board.term[0] = 0;
}

/* run the board until the terminal shows `needle` */
static bool term_until(const char* needle, uint32_t max_ms) {
    uint32_t t0 = board.ms;
    while(!strstr(board.term, needle)) {
        if(board.ms - t0 > max_ms) return false;
        inst_poll();
        hal_delay_ms(1);
    }
    return true;
}

static int count_of(const char* hay, const char* needle) {
    int n = 0;
    for(const char* p = hay; (p = strstr(p, needle)) != NULL; p++) n++;
    return n;
}

static void test_console(void) {
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModCopper1G;
    board.b_link = true;
    inst_init();
    int dones = board.dones;

    /* Ctrl-] first: the command line; banner and prompt */
    con_clear();
    board_type("\x1d", 0);
    CHECK(term_until("nuts> ", 1000) && strstr(board.term, "Type help") != NULL);
    con_clear();
    board_type("help\r", 0);
    CHECK(term_until("Arguments are kept", 1000) && strstr(board.term, "loss [speed] [s]") != NULL);

    /* a test runs to its end: the report, the result, the prompt again */
    con_clear();
    board_type("selftest\r", 0);
    CHECK(term_until("[pass]\r\nnuts> ", 20000));
    CHECK(strstr(board.term, "Bridge PHY: OK\r\n") != NULL);
    CHECK(board.dones == dones); /* no protocol frames to a terminal */

    /* line editing (backspace), a live test stopped with Ctrl-C */
    con_clear();
    board_type("lnk\x7f\x7fink\r", 0);
    board_type("\x03", 1500);
    CHECK(term_until("[stopped]\r\nnuts> ", 5000));
    CHECK(strstr(board.term, "Link: 1G Full") != NULL);
    /* Up repeats it; q stops it */
    con_clear();
    board_type("\x1b[A\r", 0);
    board_type("q", 1500);
    CHECK(term_until("[stopped]", 5000) && strstr(board.term, "link\r\n") != NULL &&
          strstr(board.term, "Link: 1G Full") != NULL);

    /* ansi off: each update printed as it comes, the unchanged ones once */
    con_clear();
    board_type("ansi off\r", 0);
    board_type("link\r", 10);
    board_type("q", 3000);
    CHECK(term_until("[stopped]", 6000));
    CHECK(strstr(board.term, "\x1b[") == NULL && count_of(board.term, "Link: 1G Full") == 1);

    /* ansi on: a running test is redrawn in place; arguments are kept */
    con_clear();
    board_type("ansi on\r", 0);
    board_type("ber 1G 2\r", 10);
    CHECK(term_until("[pass]", 10000));
    CHECK(strstr(board.term, "BER  1G") != NULL && strstr(board.term, "\x1b[J") != NULL);
    CHECK(count_of(board.term, "\x1b[4A") >= 2);
    con_clear();
    board_type("show\r", 0);
    CHECK(term_until("Live results", 1000) && strstr(board.term, "BER and loss test: 1G, 2 s") != NULL);

    /* TDR as a table */
    con_clear();
    board_type("tdr 70\r", 0);
    CHECK(term_until("[fail]", 10000));
    CHECK(strstr(board.term, "TDR (NVP 70 %)") != NULL && strstr(board.term, "Pair 4,5: short at 3.") != NULL);
    CHECK(strstr(board.term, "Pair 7,8: OK, terminated") != NULL);

    /* static address from the command line */
    con_clear();
    board_type("ip static 10.1.2.3/24 10.1.2.1\r", 0);
    CHECK(term_until("Usage: ip", 1000)); /* "static" is not an address */
    con_clear();
    board_type("ip 10.1.2.3/24 10.1.2.1\r", 0);
    CHECK(term_until("nuts> ", 10000) && strstr(board.term, "IP: 10.1.2.3/24") != NULL);
    CHECK(strstr(board.term, "GW: 10.1.2.1") != NULL);

    /* the loss test, with the kept speed and time */
    board.lan.peer = true;
    board.lan.peer_r.phy_err_valid = true;
    con_clear();
    board_type("loss\r", 0);
    CHECK(term_until("[pass]", 10000) && strstr(board.term, "Packet Loss  1G") != NULL);
    CHECK(strstr(board.term, "2 s, 1514-byte frames") != NULL);

    /* mistakes */
    con_clear();
    board_type("ping 1.2.3\r", 0);
    CHECK(term_until("Usage: ping", 1000));
    board_type("ber 3G\r", 0);
    CHECK(term_until("'3G'?", 1000));
    board_type("frob\r", 0);
    CHECK(term_until("Unknown command 'frob'", 1000));
    con_clear();
    board_type("lin\x03", 0);
    CHECK(term_until("^C\r\nnuts> ", 1000));

    /* debug commands: buses and registers */
    con_clear();
    board_type("i2c scan\r", 0);
    CHECK(term_until("nuts> ", 2000) && strstr(board.term, "I2C: 50 56\r\n") != NULL);
    con_clear();
    board_type("i2c 50 14 8\r", 0);
    CHECK(term_until("nuts> ", 2000) && strstr(board.term, "14: 46 49 4E 49 53 41 52 20") != NULL);
    con_clear();
    board_type("bridge 0 2\r", 0);
    CHECK(term_until("nuts> ", 2000) && strstr(board.term, "UTP 2 = 4F51") != NULL);
    con_clear();
    board_type("bridge 2 a0 e8d0\r", 0);
    CHECK(term_until("written", 2000) && board.b_pkg0 == 0xE8D0);
    con_clear();
    board_type("bridge 2 A003\r", 0);
    CHECK(term_until("nuts> ", 2000) && strstr(board.term, "EXT A003 = ") != NULL);
    con_clear();
    board_type("bridge 1 40\r", 0);
    CHECK(term_until("nuts> ", 2000) && strstr(board.term, "bridge <space>") != NULL);
    con_clear();
    board_type("mdio c22 0 2\r", 0);
    CHECK(term_until("nuts> ", 2000) && strstr(board.term, "0.0002 = 0141") != NULL);
    con_clear();
    board_type("mdio rb 1 2\r", 0);
    CHECK(term_until("nuts> ", 2000) && strstr(board.term, "no answer") != NULL);
    con_clear();
    board_type("i2c 50\r", 0);
    CHECK(term_until("nuts> ", 2000) && strstr(board.term, "i2c scan |") != NULL);

    /* RGMII experiments: measure again (the MCU's own clock, the default); a noisy CLK125
     * pin (Rev A's R23 fitted), then back to the MCU's clock */
    con_clear();
    board_type("rgmii\r", 0);
    CHECK(term_until("nuts> ", 5000) && strstr(board.term, "MAC 125 MHz: MCU PLL") != NULL);
    CHECK(strstr(board.term, "using c3 +0.60 ns\r\n") != NULL && strstr(board.term, "Loop   64 B: 16/16, CRC 0") != NULL);
    CHECK(strstr(board.term, "Loop 1514 B: 16/16") != NULL);
    board.clk_pin_noisy = true;
    con_clear();
    board_type("rgmii clk pin\r", 0);
    CHECK(term_until("nuts> ", 5000) && strstr(board.term, "MAC 125 MHz: bridge CLK125 pin") != NULL);
    CHECK(strstr(board.term, " c0 XXXXXXXXXXXXXXXX\r\n") != NULL && strstr(board.term, "no clean setting") != NULL);
    con_clear();
    board_type("rgmii clk pll\r", 0);
    CHECK(term_until("nuts> ", 5000) && strstr(board.term, "MAC 125 MHz: MCU PLL") != NULL);
    CHECK(strstr(board.term, "using c3 +0.60 ns") != NULL && !board.mac_clk_pin && board.txc_step == 3);
    /* each TX data line on its own: TXD2 garbles what toggles it */
    board.tx_bad_line = 3;
    con_clear();
    board_type("rgmii lines\r", 0);
    CHECK(term_until("nuts> ", 5000) && strstr(board.term, "TX at clk d3, bridge step 4, bad of 32:") != NULL);
    CHECK(strstr(board.term, " none 0 D0 0 D1 0 D2 32 D3 0\r\n all 32 mixed 32") != NULL);
    board.tx_bad_line = 0;
    board.clk_pin_noisy = false;
    con_clear();
    board_type("rgmii clk pin\r", 0);
    CHECK(term_until("nuts> ", 5000) && strstr(board.term, "bridge CLK125 pin") != NULL && board.mac_clk_pin);
    con_clear();
    board_type("rgmii clk pll\r", 0);
    CHECK(term_until("nuts> ", 5000) && !board.mac_clk_pin);
    con_clear();
    board_type("rgmii clk\r", 0);
    CHECK(term_until("nuts> ", 2000) && strstr(board.term, "rgmii [last | clk pin|pll | lines | rx | speed auto|100|1000]") != NULL);
    /* frames of every length through the bridge's loopback: a receive FIFO that overflows
     * on long frames unless the DMA bursts */
    board.dma_slow_ovf = true;
    con_clear();
    board_type("rgmii rx\r", 0);
    CHECK(term_until("nuts> ", 30000));
    CHECK(strstr(board.term, " DMA            64  128  256  512 1024 1514\r\n") != NULL);
    CHECK(strstr(board.term, " burst 1       16   16   16   16    0    0\r\n") != NULL);
    CHECK(strstr(board.term, "damaged 32 (shorter by 1-3 B 0, 4-15 0, 16-255 0, more 32), lost 0;\r\n   ring errors 32 overflow 32, missed 0") != NULL);
    CHECK(strstr(board.term, " burst 32      16   16   16   16   16   16\r\n") != NULL);
    CHECK(strstr(board.term, " now using burst 32\r\n") != NULL && board.dma32 && !board.dma_rsf);
    CHECK(strstr(board.term, "intact of 16: none 16 D0 16 D1 16 D2 16 D3 16 all 16\r\n") != NULL);
    CHECK(!board.keep_errors && !bridge_looping());
    CHECK(strstr(board.term, " 100 Mbit/s    16   16   16   16   16   16\r\n") != NULL);
    CHECK(strstr(board.term, "MCU rev 30700518. TX at clk d3, bridge step 4 (calibrated): 0 bad of 32\r\n") != NULL);
    CHECK(board.txc_step == 3 && !board.txc_inv && board.mac_speed == 1000);
    /* a bit that goes wrong on long frames whatever the DMA does: which bit, and where */
    board.dma_slow_ovf = false;
    board.rx_flip_long = true;
    con_clear();
    board_type("rgmii rx\r", 0);
    CHECK(term_until("nuts> ", 30000));
    CHECK(strstr(board.term, " burst 1       16   16   16   16    0    0\r\n") != NULL);
    CHECK(strstr(board.term, "ring errors 32 CRC 32") != NULL && strstr(board.term, " now using burst 1\r\n") != NULL);
    CHECK(strstr(board.term, "falling):\r\n  0 0 0 0 96 0 0 0\r\n first wrong byte at offset 600..600") != NULL);
    CHECK(strstr(board.term, "none 0 D0 0") != NULL);
    board.rx_flip_long = false;

    /* a program takes over with a protocol frame; typing brings the console back */
    int hellos = board.hellos;
    board.frames_from = HalHostUsb;
    board_cmd(NP_CMD_HELLO, NULL, 0, 0);
    for(int i = 0; i < 20; i++) inst_poll();
    CHECK(board.hellos == hellos + 1 && !console_on());
    con_clear();
    board_type("\x1d", 0);
    CHECK(term_until("Type help", 1000) && console_on());

    /* a person reading at a terminal: the board does not turn itself into a remote peer */
    board.usb = true;
    con_clear();
    board.deadline_ms = board.ms + 9000;
    for(uint32_t t0 = board.ms; board.ms - t0 < 8000;) {
        inst_poll();
        hal_delay_ms(1);
    }
    CHECK(!board.deadline_hit && inst.task == NpTaskNone && strstr(board.term, "Remote") == NULL);
    /* nor while a program holds the USB port open (not even for a moment) */
    board_cmd(NP_CMD_HELLO, NULL, 0, 0);
    board.term_open = true;
    board.dones = 0;
    board.deadline_ms = board.ms + 9000;
    for(uint32_t t0 = board.ms; board.ms - t0 < 8000;) {
        inst_poll();
        hal_delay_ms(1);
    }
    CHECK(!board.deadline_hit && !console_on() && board.reports == 0 && board.dones == 0);
    /* alone: after 5 s it is a remote peer; a program opening the port ends that */
    board.term_open = false;
    board.dones = 0;
    board.needle = "Remote";
    board.saw_text = false;
    board.cable_out_from = board.cable_out_to = 0;
    board.term_open_at = board.ms + 8000;
    board.deadline_ms = board.ms + 20000;
    for(int i = 0; i < 100000 && board.dones == 0; i++) {
        inst_poll();
        hal_delay_ms(1);
    }
    CHECK(!board.deadline_hit);
    board.term_open_at = 0;
    board.deadline_ms = 0;
    CHECK(board.saw_text && board.done.task == NpTaskRemote && board.done.result == NpResultStopped);
    board.needle = NULL;

    /* half a frame, then a person types: the leftover is dropped after a second */
    board.term_open = true;
    con_clear();
    board_type("\xC0\x02\x05", 0);
    board_type("\x1dhelp\r", 1500);
    CHECK(term_until("Arguments are kept", 3000));
}

static bool rgb_is(const uint8_t c[3], uint8_t r, uint8_t g, uint8_t b) {
    return c[0] == r && c[1] == g && c[2] == b;
}

static void test_leds(void) {
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModCopper1G;
    board.b_link = true;
    inst_init();

    /* --- 1. Default boot animation (Scanner) & Tetris Blocks -------------- */
    CHECK(leds_get_boot_anim() == NpBootScanner && leds_active_boot_anim() == NpBootScanner);
    uint8_t f[HAL_RGB_N][3];
    uint32_t t0 = board.ms;
    leds_set_boot_anim(NpBootBlocks, true);
    CHECK(leds_phase() == LedPhaseBoot);

    /* Red block starts at D1 (0) and slides to D5 (4) */
    leds_render(t0 + 0, f);
    CHECK(rgb_is(f[0], 255, 0, 0) && rgb_is(f[4], 0, 0, 0));
    leds_render(t0 + 360, f); /* landed on D5 */
    CHECK(rgb_is(f[0], 0, 0, 0) && rgb_is(f[4], 255, 0, 0));

    /* Orange block slides on D1 while Red stays landed on D5 */
    leds_render(t0 + 500, f);
    CHECK(rgb_is(f[0], 255, 72, 0) && rgb_is(f[4], 255, 0, 0));
    /* Orange lands on D4 -> both D4 and D5 turn Orange */
    leds_render(t0 + 770, f);
    CHECK(rgb_is(f[3], 255, 72, 0) && rgb_is(f[4], 255, 72, 0) && rgb_is(f[2], 0, 0, 0));

    /* Yellow lands on D3 -> D3..D5 all turn Yellow */
    leds_render(t0 + 1090, f);
    CHECK(rgb_is(f[2], 255, 200, 0) && rgb_is(f[3], 255, 200, 0) && rgb_is(f[4], 255, 200, 0));

    /* Green lands on D2 -> D2..D5 all turn Green */
    leds_render(t0 + 1320, f);
    CHECK(rgb_is(f[1], 0, 220, 0) && rgb_is(f[4], 0, 220, 0) && rgb_is(f[0], 0, 0, 0));

    /* Violet lands on D1 -> all 5 turn Violet */
    leds_render(t0 + 1460, f);
    for(int i = 0; i < HAL_RGB_N; i++) CHECK(rgb_is(f[i], 170, 0, 255));

    /* Mid fade-out: dimmer Violet; dark pause: all off; then transitions to Status */
    leds_render(t0 + 1980, f);
    CHECK(f[0][2] > 0 && f[0][2] < 255);
    leds_render(t0 + 2250, f);
    for(int i = 0; i < HAL_RGB_N; i++) CHECK(rgb_is(f[i], 0, 0, 0));
    leds_render(t0 + 2700, f);
    CHECK(leds_phase() == LedPhaseStatus);

    /* --- 2. Status display mode (D1..D5) ---------------------------------- */
    /* D1: headless solid red, Flipper orange, USB teal, headless synced red throb */
    board.host_kind = HalHostNone;
    inst.peer_synced = false;
    leds_render(0, f);
    CHECK(rgb_is(f[0], 255, 0, 0));
    board.host_kind = HalHostFlipper;
    leds_render(0, f);
    CHECK(rgb_is(f[0], 255, 72, 0));
    board.host_kind = HalHostUsb;
    leds_render(0, f);
    CHECK(rgb_is(f[0], 0, 200, 180));
    board.host_kind = HalHostNone;
    inst.peer_synced = true;
    uint8_t f_lo[HAL_RGB_N][3], f_hi[HAL_RGB_N][3];
    leds_render(0, f_lo);
    leds_render(1000, f_hi); /* half period = peak of 2 s throb */
    CHECK(f_lo[0][0] > 50 && f_lo[0][0] < f_hi[0][0] && f_hi[0][0] == 255);
    inst.peer_synced = false;

    /* D2: idle green vs active test blue throb */
    inst.task = NpTaskNone;
    leds_render(1000, f);
    CHECK(rgb_is(f[1], 0, 220, 0));
    inst.task = NpTaskLink;
    leds_render(1000, f);
    CHECK(f[1][2] == 255 && f[1][0] == 0);
    inst.task = NpTaskNone;

    /* D3: U1<->U2 RGMII (1G green, 100M amber, fault red) */
    inst.bridge_ok = true;
    inst.mac_ok = true;
    inst.data_mbps = 1000;
    leds_render(0, f);
    CHECK(rgb_is(f[2], 0, 220, 0));
    inst.data_mbps = 100;
    leds_render(0, f);
    CHECK(rgb_is(f[2], 255, 110, 0));
    inst.bridge_ok = false;
    leds_render(0, f);
    CHECK(rgb_is(f[2], 255, 0, 0));
    inst.bridge_ok = true;

    /* D4: SFP power off -> off, powered empty -> white, booting -> amber throb,
     * SerDes up -> green, multi-gig bypass -> violet, fault -> red */
    hal_sfp_power(false);
    leds_render(0, f);
    CHECK(rgb_is(f[3], 0, 0, 0) && rgb_is(f[4], 0, 0, 0));
    hal_sfp_power(true);
    board.module = ModNone;
    leds_render(0, f);
    CHECK(rgb_is(f[3], 180, 172, 160) && rgb_is(f[4], 0, 0, 0));
    board.module = ModCopper1G;
    inst.serdes_up = true;
    leds_render(0, f);
    CHECK(rgb_is(f[3], 0, 220, 0));
    inst.serdes_up = false;
    inst.serdes_bypass = true;
    leds_render(0, f);
    CHECK(rgb_is(f[3], 170, 0, 255));
    inst.serdes_bypass = false;
    inst.module_fault = true;
    leds_render(0, f);
    CHECK(rgb_is(f[3], 255, 0, 0));
    inst.module_fault = false;

    /* D5: ROYGBIV speed scale (10M -> 10G) */
    const uint16_t spds[6] = {10, 100, 1000, 2500, 5000, 10000};
    const uint8_t exp[6][3] = {
        {255, 0, 0}, {255, 72, 0}, {255, 200, 0}, {0, 220, 0}, {0, 80, 255}, {170, 0, 255},
    };
    for(int i = 0; i < 6; i++) {
        inst.ext_mbps = spds[i];
        leds_render(0, f);
        CHECK(rgb_is(f[4], exp[i][0], exp[i][1], exp[i][2]));
    }
    inst.ext_mbps = 0;
    leds_render(0, f);
    CHECK(rgb_is(f[4], 0, 0, 0));
}

static void test_phase1_suite(void) {
    /* --- 1. Capability derivation across all 5 sfplab module classes ------ */
    SfpInfo sfp;
    NutsPhy phy;
    NpCaps c;

    /* AQR113C: full L1 lab + SGMII + 10G BERT + RF tone + Noise PSD */
    memset(&sfp, 0, sizeof(sfp));
    memset(&phy, 0, sizeof(phy));
    sfp.copper = true;
    strcpy(sfp.part, "ASF-10G2-T");
    phy.kind = NutsPhyAqr;
    phy.id = 0x31C31C12u;
    phy.name = "AQR113C";
    phy.supported = NP_SPD_ALL;
    phy.caps = NP_CAP_LINK_COPPER | NP_CAP_HOST_SGMII | NP_CAP_DIE_TEMP | NP_CAP_SNR_SKEW |
               NP_CAP_ACTIVE_LEN | NP_CAP_LDPC_HIST | NP_CAP_TDR_BASIC | NP_CAP_TDR_WAVE |
               NP_CAP_RF_TONE | NP_CAP_NOISE_PSD | NP_CAP_PKTGEN | NP_CAP_DEEP_LOOPBACK |
               NP_CAP_POWER_DOWN;
    nuts_phy_fill_caps(&sfp, &phy, true, true, true, true, &c);
    CHECK((c.flags & NP_CAPS_FLAG_READY) && (c.flags & NP_CAPS_FLAG_COPPER));
    CHECK((c.allowed_tests & (NP_TEST_TDR | NP_TEST_RF_SWEEP | NP_TEST_NOISE_PSD | NP_TEST_BERT_10G | NP_TEST_SNIFFER)) ==
          (NP_TEST_TDR | NP_TEST_RF_SWEEP | NP_TEST_NOISE_PSD | NP_TEST_BERT_10G | NP_TEST_SNIFFER));
    CHECK(!(c.default_run_all & NP_TEST_SNIFFER)); /* sniffer opt-in only */
    CHECK(!(c.default_run_all & NP_TEST_BLINK));   /* blinker Run 1 only */
    CHECK((c.default_run_all & NP_TEST_BERT_10G) != 0);

    /* Marvell 88X3310: bridge + SNR/AbsSNR, NO TDR / RF / PktGen */
    phy.kind = NutsPhyM88X3310;
    phy.id = 0x002B09ABu;
    phy.name = "88X3310";
    phy.caps = NP_CAP_LINK_COPPER | NP_CAP_HOST_SGMII | NP_CAP_DIE_TEMP | NP_CAP_SNR_SKEW |
               NP_CAP_ABS_SNR | NP_CAP_POWER_DOWN;
    nuts_phy_fill_caps(&sfp, &phy, true, true, true, true, &c);
    CHECK((c.allowed_tests & (NP_TEST_LINK | NP_TEST_IP | NP_TEST_BER)) == (NP_TEST_LINK | NP_TEST_IP | NP_TEST_BER));
    CHECK(!(c.allowed_tests & (NP_TEST_TDR | NP_TEST_RF_SWEEP | NP_TEST_BERT_10G)));

    /* Marvell 88E1111 1G: basic TDR + SGMII, NO RF / 10G BERT */
    phy.kind = NutsPhyM88E1111;
    phy.id = 0x01410CC2u;
    phy.name = "88E1111";
    phy.supported = NP_SPD_UPTO_1G;
    phy.caps = NP_CAP_LINK_COPPER | NP_CAP_HOST_SGMII | NP_CAP_ACTIVE_LEN | NP_CAP_TDR_BASIC | NP_CAP_POWER_DOWN;
    nuts_phy_fill_caps(&sfp, &phy, true, true, true, true, &c);
    CHECK((c.allowed_tests & NP_TEST_TDR) != 0 && !(c.allowed_tests & NP_TEST_BERT_10G));

    /* Optical fiber (barebones): DOM + 1000BASE-X + L2/L3, blinks its laser, NO TDR/BER */
    memset(&sfp, 0, sizeof(sfp));
    sfp.copper = false;
    sfp.has_dom = true;
    strcpy(sfp.part, "SFP-1G-LX");
    nuts_phy_fill_caps(&sfp, NULL, true, true, true, false, &c);
    CHECK((c.flags & NP_CAPS_FLAG_OPTICAL) && (c.caps & NP_CAP_DOM) && (c.caps & NP_CAP_LINK_OPTICAL));
    CHECK((c.allowed_tests & (NP_TEST_SFP | NP_TEST_LINK | NP_TEST_IP | NP_TEST_NEIGHBOR)) ==
          (NP_TEST_SFP | NP_TEST_LINK | NP_TEST_IP | NP_TEST_NEIGHBOR));
    CHECK(!(c.allowed_tests & (NP_TEST_TDR | NP_TEST_BER)) && (c.allowed_tests & NP_TEST_BLINK));
    CHECK(!(c.default_run_all & NP_TEST_BLINK));

    /* --- 2. Wiitek *.xx64 RollBall safety guard --------------------------- */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    aq_power_up();
    board.ms = 10000;
    board.powered = true;
    uint16_t rv = 0;
    sfp_rollball_guard_xx64(false);
    CHECK(sfp_rollball_unlock());
    CHECK(sfp_mdio_read(SfpMdioRollball, 1, 2, &rv) && rv == 0x31C3);
    sfp_rollball_guard_xx64(true);
    CHECK(sfp_rollball_guard_xx64_on());
    CHECK(!sfp_mdio_read(SfpMdioRollball, 0x1E, 0xC464, &rv));
    CHECK(!sfp_mdio_write(SfpMdioRollball, 0x03, 0x8064, 0x0000));
    CHECK(sfp_mdio_read(SfpMdioRollball, 1, 2, &rv)); /* safe register still works */
    sfp_rollball_guard_xx64(false);

    /* --- 3. Run All: 1G Switch path (1 link-up, LLDP + DHCP + Ping + BER) - */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModCopper1G;
    board.b_link = true;
    inst_init();

    NpConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.ber_seconds = 1;
    board.deadline_ms = board.ms + 30000;
    board_start(NpTaskRunAll, &cfg);
    CHECK(board_run());
    CHECK(board.done.task == NpTaskRunAll && board.done.result == NpResultPass);
    const ResultBook* bk = suite_book();
    CHECK(bk->far_end == FarEndSwitch);
    CHECK(bk->link_up && bk->link_mbps == 1000 && bk->link_flaps == 1);
    CHECK(bk->ip_ok && bk->ping_ok && bk->ber_ran && bk->ber_errors == 0);
    CHECK(!bk->tdr_ran); /* healthy switch link: TDR skipped by default */
    CHECK(board.caps_evts >= 1 && board.page_evts == bk->page_count && bk->page_count >= 5);

    /* a switch port that passes traffic only 30 s after link-up (spanning tree) */
    for(int k = 0; k < 4; k++) {
        NpConfig c2 = cfg;
        if(k & 1) {
            static const uint8_t ip[4] = {192, 168, 7, 50}, mask[4] = {255, 255, 255, 0};
            c2.static_ip = 1;
            memcpy(c2.ip, ip, 4);
            memcpy(c2.mask, mask, 4);
            memcpy(c2.gw, sim_gw_ip, 4);
        }
        inst_link_gone();
        board.port_opens_ms = board.ms + 32000;
        board.bpdu_ms = board.ms + 5000; /* the first one comes late */
        board.deadline_ms = board.ms + 90000;
        uint32_t t0 = board.ms;
        board_start(k & 2 ? NpTaskRunAll : NpTaskIp, &c2);
        CHECK(board_run());
        CHECK(board.done.result == NpResultPass && board.ms - t0 > 30000 && board.ms - t0 < 48000);
        if(k & 2) CHECK(suite_book()->ip_ok && suite_book()->ping_ok);
        t0 = board.ms; /* the same link again: no more waiting */
        board_start(NpTaskIp, &c2);
        CHECK(board_run() && board.done.result == NpResultPass && board.ms - t0 < 5000);
    }
    /* The link comes back while the Link test watches it, onto a port that is blocked again:
     * the network test after it waits as well, and not for longer than the port needs. */
    for(int late = 0; late < 2; late++) {
        NpConfig c3 = cfg;
        c3.static_ip = 1;
        static const uint8_t ip3[4] = {192, 168, 7, 50}, mask3[4] = {255, 255, 255, 0};
        memcpy(c3.ip, ip3, 4);
        memcpy(c3.mask, mask3, 4);
        memcpy(c3.gw, sim_gw_ip, 4);
        CHECK(inst.link_seen && inst.port_open); /* from the test before */
        board.deadline_ms = board.ms + 120000;
        board.cable_out_from = board.ms + 1000;
        board.cable_out_to = board.ms + 3000;
        board.port_opens_ms = board.ms + 35000;
        board.bpdu_ms = board.ms;
        board_start(NpTaskLink, &c3);
        board_cmd(NP_CMD_STOP, NULL, 0, late ? 15000 : 5000);
        CHECK(board_run() && inst.link_seen && !inst.port_open);
        board_start(NpTaskIp, &c3);
        CHECK(board_run() && board.done.result == NpResultPass && board.ms >= board.port_opens_ms &&
              board.ms < board.port_opens_ms + 5000);
        board.cable_out_from = board.cable_out_to = 0;
    }
    /* and with no DHCP server behind it: asked again after the port opened */
    inst_link_gone();
    board.port_opens_ms = board.ms + 32000;
    board.lan.silent = true;
    board.deadline_ms = board.ms + 90000;
    board_start(NpTaskIp, &cfg);
    uint32_t t1 = board.ms;
    CHECK(board_run() && board.done.result == NpResultFail);
    CHECK(board.ms - t1 > 32000 + 10000 && board.ms - t1 < 60000); /* a full wait after it opened */
    board.lan.silent = false;
    board.port_opens_ms = 0;

    /* stopped while the link comes up: not "no link" */
    inst_link_gone();
    board.b_link = false;
    board.cable_out_to = 0xFFFFFFFFu;
    board_start(NpTaskRunAll, &cfg);
    board_cmd(NP_CMD_STOP, NULL, 0, 3000);
    CHECK(board_run());
    CHECK(strstr(board.report, "Stopped") != NULL && strstr(board.report, "No link") == NULL);
    board.b_link = true;
    board.cable_out_to = 0;
    board_start(NpTaskRunAll, &cfg);
    CHECK(board_run() && board.done.result == NpResultPass);
    bk = suite_book();

    /* On-demand NP_CMD_CAPS and NP_CMD_PAGE retrieval */
    int prev_caps = board.caps_evts, prev_pages = board.page_evts;
    uint8_t pidx = 0;
    board_cmd(NP_CMD_CAPS, NULL, 0, 0);
    board_cmd(NP_CMD_PAGE, &pidx, 1, 0);
    inst_poll();
    CHECK(board.caps_evts == prev_caps + 1 && board.page_evts == prev_pages + 1);
    CHECK(board.last_page.page_idx == 0 && board.last_page.page_total == bk->page_count);

    /* --- 4. Run All: Dead/open cable -> fast skip straight to TDR --------- */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModCopper1G;
    board.b_link = false;
    board.cable_out_from = 0;
    board.cable_out_to = 0xFFFFFFFFu;
    inst_init();
    board.deadline_ms = board.ms + 30000;
    board_start(NpTaskRunAll, &cfg);
    CHECK(board_run());
    bk = suite_book();
    CHECK(bk->far_end == FarEndNone && !bk->link_up);
    CHECK(bk->tdr_ran && bk->tdr_ok);
    CHECK(!bk->ip_ok && !bk->neighbor_ok && !bk->ber_ran);

    /* --- 5. Run All: Headless Nuts peer -> 0x88B5 discovery + loss burst -- */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModCopper1G;
    board.b_link = true;
    board.lan.peer = true;
    inst_init();
    board.deadline_ms = board.ms + 30000;
    board_start(NpTaskRunAll, &cfg);
    CHECK(board_run());
    bk = suite_book();
    CHECK(bk->far_end == FarEndNutsPeer && bk->loss_ran && bk->loss_rx == bk->loss_tx && bk->loss_tx > 0);
    CHECK(!bk->ip_ok && !bk->neighbor_ok); /* skipped switch/IP on Nuts peer! */

    /* --- 6. Run All: Optical fiber -> barebones DOM + 1000BASE-X + L2/L3 -- */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModOptical1G;
    board.b_link = true;
    inst_init();
    board.deadline_ms = board.ms + 30000;
    board_start(NpTaskRunAll, &cfg);
    CHECK(board_run());
    bk = suite_book();
    CHECK((bk->caps.flags & NP_CAPS_FLAG_OPTICAL) && bk->link_up && bk->link_mbps == 1000 && bk->ip_ok);
    CHECK(!bk->tdr_ran && !bk->ber_ran);
}

static void test_phase2_aqr(void) {
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    board.b_link = true;
    aq_power_up();
    board.ms = 10000;
    board.powered = true;
    sfp_rollball_guard_xx64(false);

    SfpInfo sfp_i;
    CHECK(sfp_read_info(&sfp_i));
    NutsPhy phy;
    CHECK(nuts_phy_probe(&phy));
    CHECK(phy.kind == NutsPhyAqr && phy.id == 0x31C31C12u);

    /* 1. Firmware info & DRAM mailbox ASCII string + die temp */
    AqrFwInfo fw;
    CHECK(aqr_fw_info(&phy, &fw));
    CHECK(fw.fw_id == 0x0505 && fw.fw_build == 0x0006);
    CHECK_STR(fw.ver_str, "AQR113C-B0-C v5.5.6");
    CHECK(fw.die_temp_valid && fw.die_temp_x10 == 455); /* 45.5 C */

    /* 2. Active 10G status: Min SNR, swap, backoff, baud-scaled skew, 10G-only cable len */
    CHECK(nuts_phy_start(&phy, NP_SPD_ALL));
    NutsPhyStatus st;
    CHECK(nuts_phy_status(&phy, &st));
    CHECK(st.link && st.speed == 10000);
    CHECK(st.snr_valid && st.snr_db_x10[0] == 120 && st.snr_db_x10[3] == 135);
    CHECK(st.snr_min_valid && st.snr_min_db_x10[0] == 100 && st.snr_min_db_x10[3] == 115);
    board.aq.no_min_snr = true;
    CHECK(nuts_phy_status(&phy, &st) && st.snr_min_valid && st.snr_min_db_x10[0] == 120);
    board.aq.no_min_snr = false;
    CHECK(st.swap_valid && st.pair_swap == 3); /* ABCD */
    CHECK(st.backoff_valid && st.tx_backoff_db == 2 && st.lp_backoff_db == 4);
    CHECK(st.skew_valid && st.skew_x10_ns[0] == 0 && st.skew_x10_ns[1] == 50 &&
          st.skew_x10_ns[2] == -25 && st.skew_x10_ns[3] == 25); /* +5.0, -2.5, +2.5 ns @ 10G */
    CHECK(st.active_len_valid && st.active_len_m == 7);
    CHECK(st.die_temp_valid && st.die_temp_c_x10 == 455);

    { /* shown from the earliest pair: 2.5, 7.5, 0, 5 ns */
        NpMetrics m;
        memset(&m, 0, sizeof(m));
        suite_link_metrics(&st, &m);
        CHECK(m.skew_x10[0] == 25 && m.skew_x10[1] == 75 && m.skew_x10[2] == 0 && m.skew_x10[3] == 50);
    }

    /* Verify 1E.C884 is NOT trusted at 5G/2.5G, and skew doubles at 5G (2.5 ns/LSB) */
    board.aq.partner_max = 5000;
    CHECK(nuts_phy_status(&phy, &st));
    CHECK(st.link && st.speed == 5000);
    CHECK(!st.active_len_valid); /* 1E.C884 ignored below 10G! */
    CHECK(st.skew_valid && st.skew_x10_ns[1] == 100 && st.skew_x10_ns[2] == -50); /* +10.0, -5.0 ns @ 5G */
    board.aq.partner_max = 0; /* back to 10G */

    /* 3. LDPC Iteration 1..8 histogram */
    board.aq.ldpc_iter[0] = 950000;
    board.aq.ldpc_iter[1] = 45000;
    board.aq.ldpc_iter[2] = 5000;
    board.aq.ldpc_uncorr = 0;
    board.aq.ldpc_crc8 = 0;
    board.aq.pcs_tx_g = 123456;
    board.aq.pcs_rx_g = 123456;
    AqrLdpcStats ldpc;
    CHECK(aqr_ldpc_sample(&phy, 1, &ldpc));
    CHECK(ldpc.good_frames == 1000000u && ldpc.uncorr == 0 && ldpc.crc8 == 0);
    CHECK(ldpc.avg_iter_x1000 == 1055u); /* (950k*1 + 45k*2 + 5k*3) / 1M = 1.055 */
    CHECK(ldpc.iter2_pct_x10 == 50u); /* 50k / 1M = 5.0% */
    CHECK(ldpc.tx_good == 123456u && ldpc.rx_good == 123456u);

    /* 4. Mode-2 (200 MSPS) Extended Raw-Waveform TDR + adaptive length scaling */
    NpTdr wave;
    CHECK(aqr_tdr_wave(&phy, 66, &wave));
    CHECK(wave.valid && wave.trace_len == NP_TDR_TRACE_MAX && wave.trace_step_dm == 10u);
    CHECK(wave.pair[0].status == NpTdrOpen && wave.pair[0].distance_dm == 60); /* (14 - 1.9) smp * 0.4947 m */
    CHECK(wave.pair[1].status == NpTdrOpen && wave.pair[2].status == NpTdrOpen);
    CHECK(wave.pair[3].status == NpTdrShort && wave.pair[3].distance_dm == 60 && wave.pair[3].amplitude < 0);
    CHECK(wave.trace[0][0] == 0 && wave.trace[0][1] == 0); /* TX launch pulse masked */
    CHECK(wave.trace[0][6] == 19 && wave.trace[3][6] == -19); /* 6.9 m open (+) / short (-) @ 1.0 m/bin */
    CHECK(!board.aq.ext_active); /* cleanly exited extended TDR state machine */
    board.aq.ext_early = 12; /* the launch comes at 48 to 62: not to be taken for the ripple before it */
    CHECK(aqr_tdr_wave(&phy, 66, &wave));
    CHECK(wave.pair[0].status == NpTdrOpen && wave.pair[0].distance_dm == 60 && wave.trace[0][6] == 19);
    board.aq.ext_early = 0;
    for(int run = 0; run < 3; run++) { /* one cable test right after the other: the same faults */
        NpTdr again;
        memset(&again, 0, sizeof(again));
        CHECK(nuts_phy_tdr(&phy, &again, 66));
        CHECK(again.pair[0].status == NpTdrOpen && again.pair[1].status == NpTdrOk && again.pair[3].status == NpTdrHighZ);
        board.aq.jams = true; /* the waveform ends with a reset of the module */
        CHECK(aqr_tdr_wave_ex(&phy, 66, 100u, &again, &wave, NULL, NULL));
    }
    board.aq.jams = board.aq.jammed = false;

    NpTdr wave_short, wave_long;
    CHECK(aqr_tdr_wave_ex(&phy, 66, 100u, NULL, &wave_short, NULL, NULL)); /* <= 28 m -> 0.5 m/bin (0..32 m) */
    CHECK(wave_short.valid && wave_short.trace_step_dm == 5u);
    CHECK(wave_short.trace[0][0] == 0 && wave_short.trace[0][1] == 0 && wave_short.trace[0][2] == 0);
    CHECK(wave_short.trace[0][12] == 19 && wave_short.trace[3][12] == -19); /* 6.9 m @ bin 14 */
    CHECK(aqr_tdr_wave_ex(&phy, 66, 900u, NULL, &wave_long, NULL, NULL)); /* > 60 m -> 2.0 m/bin (0..126 m) */
    CHECK(wave_long.valid && wave_long.trace_step_dm == 20u);
    CHECK(wave_long.trace[0][0] == 0 && wave_long.trace[0][3] == 19); /* 6.9 m @ bin 3 */

    /* 5. RF Tone Gen / Detect / NEXT Sweep */
    CHECK(aqr_mhz_to_fbin(100) == 128u);
    AqrToneSweep sw;
    CHECK(aqr_tone_next_sweep(&phy, 0, 1, 10, 250, 30, &sw));
    CHECK(sw.count == 9 && sw.tx_pair == 0 && sw.rx_pair == 1);
    CHECK(sw.pts[0].dbm_x2 < -70 && sw.pts[8].dbm_x2 < sw.pts[0].dbm_x2); /* higher loss at higher freq */
    CHECK((board.aq.tone_gen & 1u) == 0); /* tone gen turned off after sweep! */

    /* 6. 4-pair Extended Noise PSD */
    AqrNoisePsd psd;
    CHECK(aqr_noise_psd(&phy, true, &psd, NULL, NULL));
    CHECK(psd.tx_on && psd.samples[0] == 128 && psd.samples[3] == 128);
    CHECK(psd.min_val[0] == -10 && psd.max_val[0] == 10 && psd.mean_x10[0] == 0 && psd.rms_x10[0] == 100);
    CHECK(psd.min_val[3] == -25 && psd.max_val[3] == 25 && psd.rms_x10[3] == 250);
    CHECK(!board.aq.ext_active);

    /* 7. FW Loopback & Wire-Speed CRPAT PktGen Burst */
    uint16_t echo = 0;
    CHECK(aqr_loopback_set(&phy, AqrLbNetDeep, AqrRate10G, &echo));
    CHECK(echo == 0x1803u && board.aq.lb_ctrl == 0x1803u);
    CHECK(aqr_loopback_set(&phy, AqrLbOff, AqrRateAuto, &echo));
    CHECK(echo == 0x0000u);

    board.aq.fcs_good = 500000u;
    board.aq.fcs_err = 0;
    AqrBertStats bert;
    CHECK(aqr_pktgen_burst(&phy, AqrRate10G, 100, 1000, &bert, NULL));
    CHECK((bert.active_echo & 0x0027u) == 0x0023u); /* MDI PktGen @ 10G */
    CHECK(bert.fcs_good == 500000u && bert.fcs_err == 0 && bert.tx_good == 123456u);
    CHECK((board.aq.lb_ctrl & 0x003Fu) == 0); /* generator cleanly stopped */

    /* 8. Marvell 88X3310 absolute SNR & die temp + CUX3510C die temp */
    NutsPhy mv = phy;
    mv.kind = NutsPhyM88X3310;
    int16_t t_x10 = 0;
    CHECK(nuts_phy_die_temp(&mv, &t_x10) && t_x10 == 500); /* 50.0 C */
    CHECK(nuts_phy_status(&mv, &st));
    CHECK(st.abs_snr_valid && st.abs_snr_db_x10[0] == 280 && st.abs_snr_db_x10[3] == 295);

    mv.kind = NutsPhyCux3510c;
    CHECK(nuts_phy_die_temp(&mv, &t_x10) && t_x10 == 470); /* 47.0 C */

    /* 9. Full Run All on AQR113C 10G -> LDPC page, Min SNR, Skew, Active Len, Die Temp */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    board.b_link = true;
    aq_power_up();
    board.aq.ldpc_iter[0] = 500000;
    board.aq.ldpc_iter[1] = 10000;
    inst_init();
    NpConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.ber_seconds = 1;
    board.deadline_ms = board.ms + 60000;
    board_start(NpTaskRunAll, &cfg);
    CHECK(board_run());
    const ResultBook* bk = suite_book();
    CHECK(bk->link_up && bk->link_mbps == 10000);
    CHECK(bk->ldpc_ran && bk->ldpc.good_frames == 510000u && bk->ldpc.uncorr == 0);
    CHECK(bk->phy_st.active_len_valid && bk->phy_st.active_len_m == 7);
    CHECK(bk->phy_st.die_temp_valid && bk->phy_st.die_temp_c_x10 == 455);
    CHECK(board.metrics_evts == 1);
    CHECK((board.last_metrics.flags & (NP_METRIC_LINK_UP | NP_METRIC_LDPC)) ==
          (NP_METRIC_LINK_UP | NP_METRIC_LDPC));
    CHECK(board.last_metrics.link_mbps == 10000 && board.last_metrics.active_len_m == 7);
    CHECK(board.last_metrics.ldpc_pct[0] >= 90);
    NpPage pg;
    bool saw_ldpc = false, saw_die = false, saw_est = false;
    for(uint8_t i = 0; i < bk->page_count; i++) {
        CHECK(suite_render_page(i, &pg));
        if(strstr(pg.body, "LDPC (10G")) saw_ldpc = true;
        if(strstr(pg.body, "PHY die: 45.5 C")) saw_die = true;
        if(strstr(pg.body, "Cable est: 7 m")) saw_est = true;
    }
    CHECK(saw_ldpc && saw_die && saw_est);
    /* a 10G link is kept 15 s for the next test, then the hot PHY goes to standby */
    idle_for(10000);
    CHECK(!inst.phy_sleeping && inst.ext_mbps == 10000);
    idle_for(6000);
    CHECK(inst.phy_sleeping && inst.ext_mbps == 0);
    /* Starting a follow-up 10G BER wakes the PHY cleanly and returns to standby after */
    cfg.ber_speeds = NP_SPD_10000;
    cfg.ber_seconds = 1;
    board.deadline_ms = board.ms + 30000;
    board_start(NpTaskBer, &cfg);
    CHECK(board_run());
    CHECK(board.done.task == NpTaskBer && board.done.result == NpResultPass);
    idle_for(16000);
    CHECK(inst.phy_sleeping && inst.ext_mbps == 0);
    /* so does a console command, which keeps it awake for the next one */
    console_reset();
    board.term_open = true;
    con_clear();
    board_type("\x1d", 0);
    CHECK(term_until("Type help", 1000) && inst.phy_sleeping);
    board_type("aqr ldpc 1\r", 0);
    CHECK(term_until("LDPC (1", 20000));
    CHECK(!inst.phy_sleeping && !(board.aq.pma_ctrl1 & 0x0800u));
    idle_for(5000);
    CHECK(!inst.phy_sleeping);
    idle_for(16000);
    CHECK(inst.phy_sleeping);
    board_type("aqr info\r", 0);
    CHECK(term_until("Die temp: 45.5 C", 3000));
    CHECK(!inst.phy_sleeping);
    board.term_open = false;
    idle_for(16000);

    /* 10. Open-cable Run All on AQR113C -> prefers 200 MSPS raw-waveform TDR! */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    board.b_link = false;
    aq_power_up();
    board.aq.no_link = true;
    inst_init();
    board.deadline_ms = board.ms + 60000;
    board_start(NpTaskRunAll, &cfg);
    CHECK(board_run());
    bk = suite_book();
    CHECK(bk->far_end == FarEndNone && bk->tdr_ran && bk->tdr_ok);
    CHECK(bk->tdr.trace_len >= 24 && bk->tdr.pair[0].distance_dm == 220); /* not the same echo as the waveform's 6 m */
    CHECK(bk->tdr.pair[0].status == NpTdrOpen && bk->tdr.pair[2].status == NpTdrCrossD);
    CHECK(bk->xtalk_ok && bk->noise_psd_ok);
}

static void test_phase3_peer_ctrl(void) {
    /* 1. Wire protocol round-trip: RflHere caps + RflCmd + RflAck */
    static const uint8_t m_mac[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
    static const uint8_t s_mac[6] = {0x02, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE};
    uint8_t buf[RFL_MIN];
    Reflector r;
    memset(&r, 0, sizeof(r));
    r.mbps = 1000;
    r.caps = NP_CAP_DEEP_LOOPBACK | NP_CAP_RF_TONE | NP_CAP_PKTGEN;
    r.speeds = (uint16_t)NP_SPD_ALL;
    r.phy_kind = (uint8_t)NutsPhyAqr;
    r.ctrl_ver = RFL_CTRL_VER;

    size_t n = rfl_build(buf, sizeof(buf), s_mac, m_mac, RflHello, 0x12345678u, 0);
    CHECK(n == RFL_MIN);
    size_t an = rfl_answer(&r, s_mac, buf, n);
    CHECK(an == RFL_MIN);
    RflHdr h;
    CHECK(rfl_parse(buf, an, &h) && h.kind == RflHere && h.session == 0x12345678u);
    CHECK(h.peer_caps == r.caps && h.peer_speeds == r.speeds &&
          h.peer_phy_kind == NutsPhyAqr && h.peer_ctrl_ver == RFL_CTRL_VER);

    RflCmdPayload cmd_tx = {RflOpTraffic, 0x5A, 3, 0, 15000u, NP_SPD_10000};
    RflCmdPayload cmd_rx;
    CHECK(rfl_build_cmd(buf, sizeof(buf), s_mac, m_mac, 0x12345678u, 7u, &cmd_tx) == RFL_MIN);
    CHECK(rfl_parse_cmd(buf, RFL_MIN, &h, &cmd_rx));
    CHECK(h.seq == 7u && cmd_rx.op == RflOpTraffic && cmd_rx.arg0 == 0x5A &&
          cmd_rx.arg1 == 3 && cmd_rx.dur_ms == 15000u && cmd_rx.param16 == NP_SPD_10000);

    RflAckPayload ack_tx = {RflOpTraffic, RflAckOk, 455u, r.caps, r.speeds, 1000u};
    RflAckPayload ack_rx;
    CHECK(rfl_build_ack(buf, sizeof(buf), m_mac, s_mac, 0x12345678u, 7u, &ack_tx) == RFL_MIN);
    CHECK(rfl_parse_ack(buf, RFL_MIN, &h, &ack_rx));
    CHECK(h.seq == 7u && ack_rx.op == RflOpTraffic && ack_rx.status == RflAckOk &&
          ack_rx.aux16 == 455u && ack_rx.caps == r.caps && ack_rx.link_mbps == 1000u);

    /* 2. Slave-side command validation, execution, and strict watchdog auto-revert */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    board.b_link = true;
    aq_power_up();
    inst_init();
    board.ms = 12000;
    CHECK(sfp_read_info(&inst.sfp));
    inst.phy_ok = nuts_phy_probe(&inst.phy);
    CHECK(inst.phy_ok && inst.phy.kind == NutsPhyAqr);

    memset(&r, 0, sizeof(r));
    r.active = true;
    r.session = 0xCAFEBABEu;
    r.mbps = 1000;
    r.ctrl_ver = RFL_CTRL_VER;

    /* RflOpCaps -> immediate ACK with die temp 45.5 C, no blocking job */
    RflCmdPayload c_caps = {RflOpCaps, 0, 0, 0, 0, 0};
    uint8_t ack_f[RFL_MIN];
    PeerSlaveJob job;
    memset(&job, 0, sizeof(job));
    CHECK(rfl_build_cmd(buf, sizeof(buf), inst.mac, m_mac, r.session, 1u, &c_caps) == RFL_MIN);
    CHECK(peer_ctrl_slave_handle(&r, buf, RFL_MIN, ack_f, sizeof(ack_f), &job) == RFL_MIN);
    CHECK(!job.pending);
    CHECK(rfl_parse_ack(ack_f, RFL_MIN, &h, &ack_rx) && ack_rx.status == RflAckOk && ack_rx.aux16 == 455u);

    /* No counts before the first BERT */
    RflCmdPayload c_ct = {RflOpCount, RflCountSent, 0, 0, 0, 0};
    CHECK(rfl_build_cmd(buf, sizeof(buf), inst.mac, m_mac, r.session, 2u, &c_ct) == RFL_MIN);
    CHECK(peer_ctrl_slave_handle(&r, buf, RFL_MIN, ack_f, sizeof(ack_f), &job) == RFL_MIN);
    CHECK(!job.pending && rfl_parse_ack(ack_f, RFL_MIN, &h, &ack_rx) && ack_rx.status == RflAckFailed);

    /* RflOpTraffic -> schedules the job; it links, sends, counts, and leaves everything as before */
    board.aq.traffic = true;
    board.aq.lose_back = 7;
    RflCmdPayload c_tr = {RflOpTraffic, 0xA7, 0, 0, 2000u, NP_SPD_10000};
    CHECK(rfl_build_cmd(buf, sizeof(buf), inst.mac, m_mac, r.session, 2u, &c_tr) == RFL_MIN);
    CHECK(peer_ctrl_slave_handle(&r, buf, RFL_MIN, ack_f, sizeof(ack_f), &job) == RFL_MIN);
    CHECK(job.pending && rfl_parse_ack(ack_f, RFL_MIN, &h, &ack_rx) && ack_rx.status == RflAckOk);
    peer_ctrl_slave_exec(&job);
    CHECK(!job.pending && !inst.peer_synced);
    CHECK((board.aq.lb_ctrl & 0x20u) == 0);
    CHECK(inst.phy.advertised == inst.phy.supported);
    uint32_t told[2];
    for(int i = 0; i < 2; i++) {
        c_ct.arg0 = i ? RflCountGot : RflCountSent;
        CHECK(rfl_build_cmd(buf, sizeof(buf), inst.mac, m_mac, r.session, 3u, &c_ct) == RFL_MIN);
        CHECK(peer_ctrl_slave_handle(&r, buf, RFL_MIN, ack_f, sizeof(ack_f), &job) == RFL_MIN);
        CHECK(rfl_parse_ack(ack_f, RFL_MIN, &h, &ack_rx) && ack_rx.status == RflAckOk && ack_rx.aux16 == 0xA7);
        told[i] = ack_rx.caps;
    }
    CHECK(told[0] >= 1600000u && told[1] == told[0] - 7u);

    /* the tester's end goes: the far one does not send on for the rest of its time */
    c_tr.dur_ms = 30000u;
    CHECK(rfl_build_cmd(buf, sizeof(buf), inst.mac, m_mac, r.session, 4u, &c_tr) == RFL_MIN);
    CHECK(peer_ctrl_slave_handle(&r, buf, RFL_MIN, ack_f, sizeof(ack_f), &job) == RFL_MIN && job.pending);
    board.aq.no_link = true;
    uint32_t t_before = board.ms;
    peer_ctrl_slave_exec(&job);
    CHECK(board.ms - t_before < 15000u && (board.aq.lb_ctrl & 0x20u) == 0);
    board.aq.no_link = false;
    /* nor longer than a tester may ask for */
    c_tr.dur_ms = 60000u;
    CHECK(rfl_build_cmd(buf, sizeof(buf), inst.mac, m_mac, r.session, 5u, &c_tr) == RFL_MIN);
    CHECK(peer_ctrl_slave_handle(&r, buf, RFL_MIN, ack_f, sizeof(ack_f), &job) == RFL_MIN && !job.pending);
    c_tr.dur_ms = 2000u;

    /* RflOpToneSweep -> schedules job; exec sweeps RF tones then turns tone gen OFF! */
    RflCmdPayload c_sw = {RflOpToneSweep, 0, 3, 10, 200u, 30u};
    CHECK(rfl_build_cmd(buf, sizeof(buf), inst.mac, m_mac, r.session, 3u, &c_sw) == RFL_MIN);
    CHECK(peer_ctrl_slave_handle(&r, buf, RFL_MIN, ack_f, sizeof(ack_f), &job) == RFL_MIN);
    CHECK(job.pending);
    peer_ctrl_slave_exec(&job);
    CHECK(!job.pending && (board.aq.tone_gen & 1u) == 0); /* tone gen turned OFF! */

    /* Non-AQR PHY safely rejects RflOpTraffic with RflAckUnsupported */
    inst.phy.kind = NutsPhyM88E1111;
    inst.phy.caps = NP_CAP_LINK_COPPER | NP_CAP_TDR_BASIC;
    CHECK(rfl_build_cmd(buf, sizeof(buf), inst.mac, m_mac, r.session, 6u, &c_tr) == RFL_MIN);
    CHECK(peer_ctrl_slave_handle(&r, buf, RFL_MIN, ack_f, sizeof(ack_f), &job) == RFL_MIN);
    CHECK(!job.pending && rfl_parse_ack(ack_f, RFL_MIN, &h, &ack_rx) &&
          ack_rx.status == RflAckUnsupported);

    /* 3. Master + Slave coordinated 2-board IL/FEXT RF tone sweep */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    board.b_link = true;
    aq_power_up();
    board.lan.peer = true;
    board.lan.peer_r.ctrl_ver = RFL_CTRL_VER;
    board.lan.peer_r.caps = NP_CAP_DEEP_LOOPBACK | NP_CAP_RF_TONE | NP_CAP_PKTGEN;
    board.lan.peer_r.speeds = (uint16_t)NP_SPD_ALL;
    board.lan.peer_r.phy_kind = (uint8_t)NutsPhyAqr;
    board.lan.peer_r.mbps = 1000;
    inst_init();
    board.ms = 12000;
    CHECK(sfp_read_info(&inst.sfp));
    inst.phy_ok = nuts_phy_probe(&inst.phy);
    CHECK(inst.phy_ok && nuts_phy_host_sgmii(&inst.phy));
    CHECK(inst_phy_advertise(NP_SPD_UPTO_1G));
    CHECK(bridge_set_mode(BridgeModeSgmii));
    /* Establish session with peer */
    static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    CHECK(rfl_build(buf, sizeof(buf), bcast, inst.mac, RflHello, 0x99887766u, 0) == RFL_MIN);
    CHECK(hal_mac_tx(buf, RFL_MIN));
    CHECK(hal_mac_rx(buf, sizeof(buf)) == RFL_MIN);
    CHECK(rfl_parse(buf, RFL_MIN, &h) && h.kind == RflHere && h.peer_ctrl_ver == RFL_CTRL_VER);

    PeerDualSweep dsw;
    CHECK(peer_ctrl_run_il_fext(sim_peer_mac, 0x99887766u, 10u, 0, 0, 1, 10, 30, 5, 250, &dsw));
    CHECK(dsw.count == 5 && dsw.tx_pair == 0 && dsw.rx_pair == 0 && dsw.fext_pair == 1);
    CHECK(board.lan.peer_cmds == 1 && board.lan.peer_last_cmd.op == RflOpToneSweep);

    /* 4. Full Run All: 2-Board AQR113C -> 1G Peer Loss + Coordinated 10G Wire-Speed BERT! */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    board.b_link = true;
    aq_power_up();
    board.aq.ldpc_iter[0] = 800000;
    board.aq.ldpc_iter[1] = 8000;
    board.aq.traffic = true;
    board.lan.peer = true;
    board.lan.peer_r.ctrl_ver = RFL_CTRL_VER;
    board.lan.peer_r.caps = NP_CAP_DEEP_LOOPBACK | NP_CAP_RF_TONE | NP_CAP_PKTGEN;
    board.lan.peer_r.speeds = (uint16_t)NP_SPD_ALL;
    board.lan.peer_r.phy_kind = (uint8_t)NutsPhyAqr;
    board.lan.peer_r.mbps = 1000;
    inst_init();

    NpConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.ber_seconds = 1;
    board.deadline_ms = board.ms + 60000;
    board_start(NpTaskRunAll, &cfg);
    CHECK(board_run());
    CHECK(board.done.task == NpTaskRunAll && board.done.result == NpResultPass);

    const ResultBook* bk = suite_book();
    CHECK(bk->far_end == FarEndNutsPeer && bk->peer_ctrl_ver == RFL_CTRL_VER);
    CHECK(bk->loss_ran && bk->loss_rx == bk->loss_tx && bk->loss_tx > 0);
    CHECK(bk->bert_ran && bk->bert.mbps == 10000 && bk->bert.far_ok);
    CHECK(bk->bert.sent >= 800000u && bk->bert.sent_back == bk->bert.sent && np_bert_bad(&bk->bert) == 0);
    CHECK(bk->ldpc.window_ms >= 1000u && bk->ldpc.tx_good == bk->bert.sent);
    CHECK(bk->link_mbps == 10000); /* though the far end's counts came over 1G */
    CHECK(bk->ldpc_ran && bk->ldpc.good_frames == 808000u && bk->ldpc.uncorr == 0);
    CHECK(board.lan.peer_cmds == 1u + RflCounts);

    NpPage pg;
    bool saw_bert = false;
    for(uint8_t i = 0; i < bk->page_count; i++) {
        CHECK(suite_render_page(i, &pg));
        if(strstr(pg.body, "Wire BERT (10G")) saw_bert = true;
    }
    CHECK(saw_bert);
}

static bool bert_no_1g;
static void bert_run(uint32_t lose_out, uint32_t lose_back, bool no_count, uint8_t ver) {
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    board.b_link = true;
    aq_power_up();
    board.aq.ldpc_iter[0] = 800000;
    board.aq.traffic = true;
    board.aq.fails_1g = bert_no_1g;
    board.aq.lose_out = lose_out;
    board.aq.lose_back = lose_back;
    board.lan.peer = true;
    board.lan.peer_no_count = no_count;
    board.lan.peer_r.ctrl_ver = ver;
    board.lan.peer_r.caps = NP_CAP_PKTGEN;
    board.lan.peer_r.speeds = (uint16_t)NP_SPD_ALL;
    board.lan.peer_r.phy_kind = (uint8_t)NutsPhyAqr;
    inst_init();
    NpConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.ber_seconds = 3;
    board.deadline_ms = board.ms + 60000;
    board_start(NpTaskBert10g, &cfg);
    CHECK(board_run());
}

static void test_bert10g(void) {
    bert_run(0, 0, false, RFL_CTRL_VER);
    const NpBert* b = &board.bert;
    CHECK(board.done.result == NpResultPass && b->done && b->far_ok && b->mbps == 10000 && b->total_s == 3);
    CHECK(b->sent >= 2400000u && b->sent_back == b->sent && np_bert_bad(b) == 0);

    /* lost on the way out: only the far end can tell */
    bert_run(12, 0, false, RFL_CTRL_VER);
    CHECK(board.done.result == NpResultFail && b->bad_out == 12 && b->bad_back == 0 && np_bert_bad(b) == 12);
    bert_run(0, 5, false, RFL_CTRL_VER);
    CHECK(board.done.result == NpResultFail && b->bad_out == 0 && b->bad_back == 5);

    /* no word from it: no verdict on the way out */
    bert_run(12, 0, true, RFL_CTRL_VER);
    CHECK(board.done.result == NpResultInfo && b->done && !b->far_ok && b->sent_back > 0);

    bert_run(0, 0, false, 1);
    CHECK(board.done.result == NpResultFail && strstr(board.report, "firmware version") != NULL);

    /* split pairs: 10G and 100M link, 1G does not. The two boards agree at 100M */
    bert_no_1g = true;
    bert_run(0, 5, false, RFL_CTRL_VER);
    CHECK(board.done.result == NpResultFail && b->done && b->far_ok && b->mbps == 10000 && b->bad_back == 5);
    CHECK(inst.no_1g && aq_link_speed() == 100);

    /* the link is kept for the next test, and 1G asked for by itself says what is wrong */
    NpConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    memset(board.lan.peer_count, 0, sizeof(board.lan.peer_count)); /* each run counts from 0 */
    uint32_t t0 = board.ms;
    board.deadline_ms = board.ms + 60000;
    board_start(NpTaskBert10g, &cfg);
    CHECK(board_run() && board.done.result == NpResultPass);
    CHECK(board.ms - t0 < 20000); /* no second wait for 1G */
    cfg.ber_speeds = NP_SPD_1000F;
    board.deadline_ms = board.ms + 60000;
    board_start(NpTaskLoss, &cfg);
    CHECK(board_run());
    CHECK(board.done.result == NpResultFail && strstr(board.report, "Far end found") != NULL &&
          strstr(board.report, "up to 1G") != NULL);

    /* Run All goes on as well, and names it next to the speed */
    memset(&cfg, 0, sizeof(cfg));
    board.deadline_ms = board.ms + 120000;
    board_start(NpTaskRunAll, &cfg);
    CHECK(board_run());
    const ResultBook* bk = suite_book();
    CHECK(bk->far_end == FarEndNutsPeer && bk->bert_ran && bk->no_1g && bk->link_mbps == 10000 && bk->tdr_ran);
    CHECK(bk->loss_ran && bk->loss_mbps == 100);
    NpMetrics m;
    memset(&m, 0, sizeof(m));
    m.flags = NP_METRIC_LINK_UP | NP_METRIC_DOWNSHIFT;
    m.link_mbps = 10000;
    CHECK(strcmp(np_link_note(&m), "1G fails") == 0);
    bert_no_1g = false;
}

/* type at the terminal, and let the screen settle */
static void tui_feed(const char* s) {
    con_clear();
    for(const char* p = s; *p; p++) console_take(HalHostUsb, (uint8_t)*p);
    board.ms += 60;
    console_poll();
}

static void tui_wait(uint32_t max_ms) { /* for the running test */
    board.deadline_ms = board.ms + max_ms;
    for(int i = 0; i < 400000 && (inst.task != NpTaskNone || inst.pending); i++) inst_poll();
    board.deadline_ms = 0;
    board.ms += 300;
    console_poll();
}

/* let a live test run for a while, then stop it */
static void run_for(uint32_t ms) {
    board.deadline_ms = board.ms + ms;
    for(int i = 0; i < 400000 && (inst.task != NpTaskNone || inst.pending); i++) inst_poll();
    board.deadline_ms = 0;
    board.deadline_hit = false;
    board.ms += 300;
    console_poll();
}

static void idle_for(uint32_t ms) {
    for(uint32_t t0 = board.ms; board.ms - t0 < ms;) {
        inst_poll();
        hal_delay_ms(5);
    }
}

static void tui_board(SimModule module) {
    memset(&board, 0, sizeof(board));
    memset(&vt, 0, sizeof(vt));
    np_decoder_init(&board.dec);
    np_decoder_init(&board.dec_usb);
    board.module = module;
    board.b_link = true;
    if(module == ModMultigig) aq_power_up();
    inst_init();
    CHECK(inst_module_open("tui", false)); /* so that its capabilities are known */
}

/* put the cursor of the Run 1 list on a test, by name */
static bool run1_select(const char* name) {
    char want[24];
    snprintf(want, sizeof(want), " %s ", name);
    tui_feed("\x1b[A\x1b[B"); /* some row */
    for(int i = 0; i < 20; i++) {
        int r = vt_find(want);
        if(r >= 0 && vt.color[r][3] == 80) return true;
        tui_feed("\x1b[B");
    }
    return false;
}

static void test_phase4_tui(void) {
    tui_board(ModCopper1G);

    /* a terminal that opens the port gets the menus without a key */
    CHECK(!tui_active());
    board.term_open = true;
    console_poll();
    CHECK(!tui_active());
    board.ms += 600;
    console_poll();
    CHECK(tui_active() && vt_find("Run All") == 3 && vt_find("Run 1") == 5 && vt_find("Settings") == 7);
    CHECK(vt_find("FCLF8521P2BTL") >= 0);
    vt_show("Home, 80 x 24");
    /* its size, as it answered: a larger screen */
    tui_feed("\x1b[40;120R");
    CHECK(term_cols() == 120 && term_rows() == 40 && tui_active());
    vt_show("Home");

    /* an idle screen sends nothing; one key sends little, and never clears the screen */
    con_clear();
    for(int i = 0; i < 20; i++) {
        board.ms += 100;
        console_poll();
    }
    CHECK(board.term_len < 200);
    tui_feed("\x1b[B");
    CHECK(board.term_len > 0 && board.term_len < 400 && strstr(board.term, "\x1b[2J") == NULL);

    /* Run All, its pages, and back to where it started */
    tui_feed("1");
    tui_wait(60000);
    CHECK(tui_active() && vt_find("Summary") == 0 && vt_find("Far end") >= 0);
    vt_show("Run All summary, 1G copper");
    int pages = suite_book()->page_count;
    CHECK(pages >= 3);
    for(int i = 1; i < pages; i++) {
        tui_feed("\x1b[C");
        char t[40];
        NpPage pg;
        CHECK(suite_render_page((uint8_t)i, &pg));
        snprintf(t, sizeof(t), "%s", pg.title);
        CHECK(vt_find(t) == 0);
        vt_show(t);
    }
    tui_feed("q");
    CHECK(vt_find("Firmware") >= 0);

    /* Run 1: a test, then q returns to the list it was picked from, on the same line */
    tui_feed("2");
    CHECK(vt_find("Run 1") == 0 && vt_find("TDR") >= 0 && vt_find("10G BERT") < 0);
    vt_show("Run 1");
    CHECK(run1_select("TDR"));
    tui_feed("\r");
    tui_wait(20000);
    CHECK(vt_find("Short") >= 0 && vt_find("3.3 m") >= 0 && vt_find(" FAIL ") >= 0);
    vt_show("TDR, 1G copper");
    tui_feed("q");
    int r = vt_find(" TDR ");
    CHECK(vt_find("Link") >= 0 && r >= 0 && vt.color[r][3] == 80);

    /* Esc alone is Back too, and an arrow is not an Esc */
    tui_feed("\x1b");
    CHECK(vt_find("Firmware") >= 0);

    /* a live test: updates change cells, not the screen */
    tui_feed("2");
    CHECK(run1_select("Link"));
    tui_feed("\r");
    con_clear();
    run_for(4000);
    CHECK(vt_find("Duplex") >= 0 && vt_find("Stopped") >= 0 && strstr(board.term, "\x1b[2J") == NULL);
    /* a terminal that stops reading for a while misses output: nothing stale stays on screen */
    board.usb_stuck = true;
    tui_feed("q");
    CHECK(vt_find("Stopped") >= 0);
    board.usb_stuck = false;
    for(int i = 0; i < 700; i++) {
        inst_poll();
        hal_delay_ms(1);
    }
    CHECK(vt_find("Stopped") < 0 && vt_find("Duplex") < 0 && vt_find("Packet Loss") >= 0);
    vt_show("Link, 1G copper");

    /* settings: a choice, an address typed in, a wrong one refused; kept through a reboot */
    tui_feed("q3");
    vt_show("Settings");
    CHECK(vt_find("IP Mode") >= 0 && vt_find("DHCP") >= 0 && vt_find("Link Hold") >= 0 && vt_find("Self Test") >= 0);
    tui_feed("\x1b[B\x1b[C"); /* IP Mode: Static */
    CHECK(settings()->cfg.static_ip == 1);
    tui_feed("\x1b[B\r\x15");
    tui_feed("10.20.30.400\r");
    CHECK(vt_find("not an address") >= 0);
    tui_feed("\x7f\r");
    CHECK(vt_find("10.20.30.40") >= 0 && memcmp(settings()->cfg.ip, (uint8_t[]){10, 20, 30, 40}, 4) == 0);
    for(int i = 0; i < 1200; i++) {
        inst_poll();
        hal_delay_ms(1);
    }
    CHECK(board.nv_saves == 1);
    memset(settings(), 0, sizeof(NpSettings));
    settings_load();
    CHECK(settings()->cfg.static_ip == 1 && settings()->cfg.ip[0] == 10 && settings()->stored == 1);
    settings()->cfg.static_ip = 0;
    settings_touch();

    /* what Run All runs */
    tui_feed("\x1b[A\x1b[A\r");
    CHECK(vt_find("Run All Tests") == 0 && vt_find("Not with this module") >= 0);
    vt_show("Run All Tests");
    uint32_t mask = settings()->cfg.run_all_mask;
    tui_feed("\r");
    CHECK(settings()->cfg.run_all_mask == (mask ^ NP_TEST_LINK));
    tui_feed("d");
    CHECK(settings()->cfg.run_all_mask == NP_TEST_DEFAULT_RUN_ALL);

    /* Ctrl-] leaves for the command line, `tui` returns, q on Home leaves too */
    tui_feed("\x1d");
    CHECK(!tui_active() && strstr(board.term, "nuts> ") != NULL);
    tui_feed("tui\r\n");
    CHECK(tui_active() && inst.task == NpTaskNone && !inst.pending);
    tui_feed("q");
    CHECK(!tui_active() && strstr(board.term, "nuts> ") != NULL);

    /* the port closes: the next terminal starts at the menus again */
    board.term_open = false;
    console_poll();
    CHECK(!console_on());
    board.term_open = true;
    console_poll();
    board.ms += 600;
    console_poll();
    CHECK(tui_active());

    /* optical 1G: no cable test, no bit errors to count */
    tui_board(ModOptical1G);
    tui_feed("x");
    CHECK(tui_active());
    tui_feed("2");
    CHECK(vt_find("Link") >= 0 && vt_find("IP Config") >= 0 && vt_find("TDR") < 0 && vt_find("Bit errors") < 0);

    /* the blinker, first thing after a start: a link for the switch, not only light */
    CHECK(run1_select("Port Blinker"));
    tui_feed("\r");
    run_for(4000);
    CHECK((board.b_chip & 7) == 1 && vt_find("Link: 1G") >= 0);
    vt_show("Optical blinker");

    /* and Link shows its light, then the lack of it */
    tui_board(ModOptical1G);
    board.opt_hidden_dom = true;
    inst_forget_module();
    CHECK(inst_module_open("tui", false) && inst.sfp.has_dom);
    tui_feed("x");
    tui_feed("\x1b[40;120R2");
    CHECK(run1_select("Link"));
    tui_feed("\r");
    run_for(3000);
    CHECK(vt_find("Light in") >= 0 && vt_find("-8.0 dBm") >= 0 && vt_find("-6.0 dBm") >= 0 && vt_find("Full") >= 0);
    CHECK(inst.sfp.rx_fair_x10 == -170);
    vt_show("Optical link");
    board.opt_dark = true;
    board.b_link = false;
    tui_feed("q");
    CHECK(run1_select("Link"));
    tui_feed("\r");
    run_for(3000);
    CHECK(vt_find("No link") >= 0 && vt_find("none") >= 0 && vt_find("-8.0 dBm") < 0);
    vt_show("Dark fiber");
}

/* every result view, on the screen and as an event */
static void test_views(void) {
    static const struct {
        const char* name;
        uint8_t evt;
        const char* shows;
        uint32_t run_ms; /* a live one: stop after this */
    } t[] = {
        {"Link", NP_EVT_METRICS, "SNR margin", 4000},
        {"BER", NP_EVT_BER, "bit errors", 0},
        {"TDR", NP_EVT_TDR, "up: more ohms", 0},
        {"Crosstalk", NP_EVT_XTALK, "250 MHz", 0},
        {"Noise", NP_EVT_NOISE, "RMS", 0},
        {"Switch Info", NP_EVT_SWITCH, "MAC", 0},
        {"IP Config", NP_EVT_NET, "Gateway", 0},
        {"Ping", NP_EVT_PING, "Average", 6000},
        {"DNS", NP_EVT_DNS, "74.125.250.129", 0},
        {"Watch", NP_EVT_WATCH, "Nothing happened", 20000},
        {"External IP", NP_EVT_NET, "Public address", 0},
        {"Sniffer", NP_EVT_TALKERS, "Address", 6000},
    };
    tui_board(ModMultigig);
    tui_feed("x");
    tui_feed("\x1b[40;120R2");
    for(size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
        CHECK(run1_select(t[i].name));
        tui_feed("\r");
        if(t[i].evt == NP_EVT_SWITCH) {
            board.wire_n = 1;
            board.wire_pos = 0;
            board.wire[0].len = lldp_frame(board.wire[0].f);
            board.wire[0].at_ms = board.ms + 20000;
        }
        run_for(t[i].run_ms ? t[i].run_ms : 60000);
        if(vt_find(t[i].shows) < 0) printf("%s does not show \"%s\"\n", t[i].name, t[i].shows);
        CHECK(vt_find(t[i].shows) >= 0);
        vt_show(t[i].name);
        /* the same as text to copy, and back to the result */
        tui_feed("s");
        CHECK(strstr(board.term, "Tester          nuts ") && strstr(board.term, t[i].name) && strstr(board.term, "Copy the text above"));
        if(getenv("NUTS_SCREENS")) printf("%s\n", board.term);
        tui_feed("x");
        CHECK(vt_find(t[i].shows) >= 0);
        tui_feed("q");
        CHECK(vt_find("Run 1") == 0);
    }
}

/* Fiber without a link: the reason depends on the light and on what the module is. */
static void test_fiber_no_link(void) {
    NpSettings d;
    np_settings_default(&d);
    NpConfig c = d.cfg;
    for(int dom = 0; dom < 2; dom++) {
        for(int k = 0; k < 4; k++) { /* dark or lit, a 1G or a 10G module */
            bool dark = k & 1, fast = k & 2;
            tui_board(ModOptical1G);
            board.opt_hidden_dom = dom;
            board.opt_dark = dark;
            board.opt_10g_optics = fast;
            board.b_link = false;
            inst_forget_module();
            board.deadline_ms = board.ms + 600000;
            uint32_t t0 = board.ms;
            board_start(NpTaskIp, &c);
            CHECK(board_run() && board.done.result == NpResultFail);
            const char* say = dark ? "No light comes in" : fast ? "links at 1G only" : "Is the far end\nset to 1G?";
            if(!strstr(board.report, say)) printf("dom %d case %d: %s\n", dom, k, board.report);
            CHECK(strstr(board.report, say) != NULL && strstr(board.report, "data side") == NULL);
            CHECK(fast ? board.ms - t0 < 12000 : board.ms - t0 >= 15000);

            for(int up = 0; up < 2; up++) { /* Link names the board's limit only while it matters */
                board.b_link = up;
                board_start(NpTaskLink, &c);
                board_cmd(NP_CMD_STOP, NULL, 0, 3000);
                CHECK(board_run() && !strstr(board.report, "links at 1G only") == (up || !fast));
            }
            board.b_link = false;
            inst_link_gone();

            board_start(NpTaskRunAll, &c);
            CHECK(board_run() && !board.last_metrics.negotiating);
            CHECK_STR(np_link_down(&board.last_metrics), fast && dom && !dark ? "Light only" : "No link");
        }
    }
}

/* A 10G copper module without access to its PHY: its link is unknown, not missing. */
static void test_hidden_link(void) {
    NpSettings d;
    np_settings_default(&d);
    NpConfig c = d.cfg;
    tui_board(ModMultigig);
    board.rb_busy_until = 0xFFFFFFFFu;
    board.b_link = false;
    inst_forget_module();
    board.deadline_ms = board.ms + 600000;
    board_start(NpTaskLink, &c);
    board_cmd(NP_CMD_STOP, NULL, 0, 60000);
    CHECK(board_run() && inst_link_hidden());
    CHECK(strstr(board.report, "Link unknown") != NULL && strstr(board.report, "LOST") == NULL);
    CHECK_STR(np_link_down(&board.last_metrics), "Unknown");
    CHECK_STR(np_link_note(&board.last_metrics), "Module hides its link");
    board_start(NpTaskRunAll, &c);
    CHECK(board_run() && board.done.result == NpResultInfo);
    CHECK(strstr(board.report, "Link: unknown") != NULL && strstr(board.report, "DOWN") == NULL);
    CHECK_STR(np_link_down(&board.last_metrics), "Unknown");
    uint32_t t0 = board.ms;
    board_start(NpTaskWatch, &c); /* no long wait for it */
    CHECK(board_run() && board.ms - t0 < 15000 && strstr(board.report, "does not\nshow its link") != NULL);
}

/* A stop, or the next test, gets through while a module answers slowly. */
static void test_slow_module_stop(void) {
    NpSettings d;
    np_settings_default(&d);
    NpConfig c = d.cfg;
    tui_board(ModMultigig);
    board.aq.id1_ovr = 0x3590u;
    board.aq.id2_ovr = 0x5081u;
    board.aq.txdis = 0;
    inst_forget_module();
    board.deadline_ms = board.ms + 3600000;
    board_start(NpTaskLink, &c);
    board_cmd(NP_CMD_STOP, NULL, 0, 30000);
    CHECK(board_run() && inst.phy.kind == NutsPhyBcm84891);
    board.rb_slow_ms = 376; /* as measured on the Wiitek's bridge */
    for(uint32_t at = 20000; at < 32000; at += 1300) { /* wherever in the status it lands */
        uint32_t t0 = board.ms;
        board_start(NpTaskLink, &c);
        board_cmd(NP_CMD_STOP, NULL, 0, at);
        CHECK(board_run() && board.done.result == NpResultStopped);
        if(board.ms - t0 - at >= 7000) printf("stop at %u took %u ms\n", (unsigned)at, (unsigned)(board.ms - t0 - at));
        CHECK(board.ms - t0 - at < 7000 && strstr(board.report, "read error") == NULL);
    }
}

/* VLAN, DNS and 802.1X, as the tests and Run All see them. */
static void test_network_extras(void) {
    tui_board(ModCopper1G);
    NpSettings d;
    np_settings_default(&d);
    NpConfig c = d.cfg;
    board.deadline_ms = board.ms + 600000;

    board_start(NpTaskDns, &c);
    CHECK(board_run() && board.done.result == NpResultPass);
    CHECK(board.dns.done && board.dns.n == 2 && board.dns.row[0].state == NpDnsOk && board.dns.row[1].state == NpDnsOk);
    CHECK(board.dns.row[1].ip[0] == 9 && board.dns.row[0].answer[0] == 74 && board.dns.vlan == 0);
    board.lan.dns_rcode = 3; /* a closed network's server: it works, but knows no such name */
    board_start(NpTaskDns, &c);
    CHECK(board_run() && board.done.result == NpResultInfo && board.dns.row[0].state == NpDnsNoName);
    board.lan.dns_rcode = 2;
    board_start(NpTaskDns, &c);
    CHECK(board_run() && board.done.result == NpResultFail && board.dns.row[0].state == NpDnsError);
    board.lan.dns_rcode = 0;
    board.lan.dns_dead = true;
    board_start(NpTaskRunAll, &c);
    CHECK(board_run() && board.done.result == NpResultFail && board.net.ok && board.net.dns_state == NpDnsNoAnswer);
    board.lan.dns_dead = false;
    board_start(NpTaskRunAll, &c);
    CHECK(board_run() && board.done.result == NpResultPass && board.net.dns_state == NpDnsOk && !board.net.login);

    /* the network in VLAN 20: the setting decides, also right after a test in another one */
    board.lan.vlan = 20;
    board_start(NpTaskIp, &c);
    CHECK(board_run() && board.done.result == NpResultFail && !board.net.ok);
    CHECK_STR(board.net.error, "No DHCP answer");
    c.vlan = 20;
    static const uint8_t with_vlan[] = {NpTaskIp, NpTaskDns, NpTaskExtIp, NpTaskRunAll};
    for(size_t i = 0; i < sizeof(with_vlan); i++) {
        memset(&board.net, 0, sizeof(board.net));
        board_start(with_vlan[i], &c);
        CHECK(board_run() && board.done.result == NpResultPass);
        CHECK(with_vlan[i] == NpTaskDns ? board.dns.vlan == 20 : board.net.vlan == 20 && board.net.ok);
    }
    /* that VLAN is the port's own, untagged one: said so, if the switch told */
    board.lan.vlan = 0;
    inst.neighbor_valid = true;
    inst.neighbor.vlan = 20;
    board_start(NpTaskIp, &c);
    CHECK(board_run() && board.done.result == NpResultFail);
    CHECK_STR(board.net.error, "VLAN is untagged here");
    inst.neighbor_valid = false;
    /* the switch says nothing, but others' traffic has no tag: said so, also where the port
     * asks for a login and lets that traffic through all the same */
    for(int login = 0; login < 2; login++) {
        inst_link_gone();
        board.lan.login = login;
        board_start(NpTaskIp, &c);
        board.wire_n = 1;
        board.wire_pos = 0;
        memset(board.wire[0].f, 0, 60);
        memset(board.wire[0].f, 0xFF, 6);
        memset(board.wire[0].f + 6, 0x02, 6);
        board.wire[0].f[12] = 0x08; /* a broadcast */
        board.wire[0].len = 60;
        board.wire[0].at_ms = board.ms + 6000;
        CHECK(board_run() && board.done.result == NpResultFail && board.net.login == login);
        CHECK_STR(board.net.error, "All traffic is untagged");
    }
    board.lan.login = false;
    board.lan.login_asks = 0;
    inst_link_gone();
    c.vlan = 0;

    /* a port that wants a login: every way to need an address says so */
    board.lan.login = true;
    board_start(NpTaskIp, &c);
    CHECK(board_run() && board.done.result == NpResultFail && board.net.login && board.lan.login_asks == 1);
    CHECK_STR(board.net.error, "802.1X login required");
    inst_link_gone();
    board_start(NpTaskDns, &c);
    CHECK(board_run() && strstr(board.report, "802.1X login required"));
    inst_link_gone();
    board_start(NpTaskRunAll, &c);
    CHECK(board_run() && board.done.result == NpResultFail && board.net.login && board.sw.login);
    CHECK_STR(board.net.error, "802.1X login required");
    /* a static address there: the gateway's silence is explained, too */
    inst_link_gone();
    NpConfig s = c;
    s.static_ip = 1;
    memcpy(s.gw, sim_gw_ip, 4);
    static const uint8_t ip[4] = {192, 168, 7, 60};
    memcpy(s.ip, ip, 4);
    board_start(NpTaskIp, &s);
    CHECK(board_run() && board.done.result == NpResultFail && board.net.ok && board.net.login);
    board.lan.login = false;
    inst_link_gone();
    board_start(NpTaskIp, &c); /* a new link knows nothing of the old port */
    CHECK(board_run() && board.done.result == NpResultPass && !board.net.login);

    /* who speaks EAPOL: the switch's side only */
    uint8_t f[60];
    CHECK(port_login_ask(f, sim_gw_mac) == 60 && !port_login_frame(f, 60) && port_frame(f, 60, 0) == PortFrameNone);
    f[15] = 0;
    f[18] = 1;
    CHECK(port_login_frame(f, 60) && !port_login_frame(f, 20));
    f[18] = 2; /* a client's response */
    CHECK(!port_login_frame(f, 60));
    /* a frame in our VLAN shows that the port is open, one in another does not */
    w16(f + 12, 0x8100);
    w16(f + 14, 20);
    f[0] = 0x02;
    CHECK(port_frame(f, 60, 20) == PortFrameOpen && port_frame(f, 60, 21) == PortFrameNone);
    board.deadline_ms = 0;
}

/* at 10G: 40 and 9 errors two seconds apart, later the cable out, a partner at 1G, then no module */
static void watch_script(void) {
    static uint32_t t0;
    static int step;
    if(!(board.have >> (NP_EVT_WATCH - 0x80) & 1u)) {
        t0 = board.ms;
        step = 0;
        return;
    }
    static const uint32_t at[] = {10000, 12000, 30000, 34000, 60000};
    if(step >= 5 || board.ms - t0 < at[step]) return;
    switch(step++) {
    case 0: board.aq.ldpc_uncorr += 40; break;
    case 1: board.aq.ldpc_uncorr += 9; break;
    case 2: board.aq.no_link = true; break;
    case 3:
        board.aq.no_link = false;
        board.aq.partner_max = 1000;
        break;
    case 4: board.module = ModNone; break;
    }
}

static void test_watch(void) {
    /* the log halves its resolution when full, and forgets nothing */
    static NpWatch w;
    memset(&w, 0, sizeof(w));
    for(int i = 0; i < 1000; i++) watch_log(&w, i == 7 || i == 900 ? 2 : 0, i == 500, i == 300 ? 11 : 40);
    CHECK(w.step_s == 32 && w.log_n == 32); /* 1000 s in steps of 32 */
    unsigned err = 0, down = 0, low = 0;
    for(int i = 0; i < w.log_n; i++) {
        err += w.log[i] & 0x7Fu;
        down += (w.log[i] & NP_WATCH_DOWN) != 0;
        low += w.snr_log[i] == 11;
    }
    CHECK(err == 4 && down == 1 && low == 1 && w.log[0] == 2 && (w.log[500 / 32] & NP_WATCH_DOWN));
    for(int i = 0; i < 20; i++) watch_event(&w, NpWatchErrors, (uint32_t)i);
    CHECK(w.ev_n == NP_WATCH_EVENTS && w.ev_total == 20 && w.ev[NP_WATCH_EVENTS - 1].n == 19 && w.ev[0].n == 8);

    char b[40];
    np_duration(b, sizeof(b), 59);
    CHECK_STR(b, "59 s");
    np_duration(b, sizeof(b), 3599);
    CHECK_STR(b, "59 min 59 s");
    np_duration(b, sizeof(b), 3 * 3600 + 300);
    CHECK_STR(b, "3 h 05 min");
    np_duration(b, sizeof(b), 50 * 3600);
    CHECK_STR(b, "2 d 2 h");

    /* a 1G module: the cable out for 3 s, once */
    tui_board(ModCopper1G);
    NpSettings d;
    np_settings_default(&d);
    board.deadline_ms = board.ms + 600000;
    board.cable_out_from = board.ms + 20000;
    board.cable_out_to = board.cable_out_from + 3000;
    board_start(NpTaskWatch, &d.cfg);
    board_cmd(NP_CMD_STOP, NULL, 0, 60000);
    CHECK(board_run() && board.done.result == NpResultStopped);
    CHECK(board.watch.done && board.watch.up && board.watch.mbps == 1000 && board.watch.drops == 1);
    CHECK(board.watch.ev_n == 1 && board.watch.ev[0].kind == NpWatchDown);
    CHECK(board.watch.ev[0].n >= 28 && board.watch.ev[0].n <= 34 && board.watch.down_ds == board.watch.ev[0].n);
    CHECK(board.watch.elapsed_s >= 50 && board.watch.log_n >= 30);

    /* a multi-gig module at 10G: margin and temperature, errors in a burst, then the far end
     * comes back slower, and at last the module is pulled out */
    tui_board(ModMultigig);
    board.deadline_ms = board.ms + 600000;
    board_start(NpTaskWatch, &d.cfg);
    board.script = watch_script;
    board.aq.ldpc_clears = true;
    board.aq.ldpc_uncorr = 1687; /* from the training, as on the bench */
    CHECK(board_run() && board.done.result == NpResultFail);
    board.script = NULL;
    const NpWatch* r = &board.watch;
    CHECK(r->done && !r->up && r->drops == 1 && r->errors == 49 && r->error_s == 2 && r->temp_valid);
    CHECK(r->ev_n == 4 && r->ev[0].kind == NpWatchErrors && r->ev[0].n == 49 && r->ev[1].kind == NpWatchDown);
    CHECK(r->ev[1].n >= 38 && r->ev[1].n <= 45 && r->ev[2].kind == NpWatchSpeed && r->ev[2].n == 1000);
    CHECK(r->ev[3].kind == NpWatchModule && r->ev[3].at_s >= 55 && r->mbps == 1000);
    CHECK(r->snr_min_x10 > 0 && r->snr_log[5] != NP_WATCH_NO_SNR);
    if(g_fail)
        for(int i = 0; i < r->ev_n; i++) printf("%u s kind %u n %u\n", r->ev[i].at_s, r->ev[i].kind, r->ev[i].n);
    board.deadline_ms = 0;
}

/* Every kind of result as text: no line is empty, none runs into the next. */
static void rep_cap(const char* s, size_t n, void* ctx) {
    char* t = ctx;
    size_t k = strlen(t);
    if(k + n < 4000) memcpy(t + k, s, n), t[k + n] = 0;
}

static void test_report(void) {
    static NpResults r;
    static char t[4000];
    memset(&r, 0, sizeof(r));
    NpReport o = {.emit = rep_cap, .ctx = t, .clock = 23u * 3600u + 59u * 60u + 50u};
    NpCaps c;
    memset(&c, 0, sizeof(c));
    strcpy(c.part, "ASF-10G2-T");
    strcpy(c.chipset, "AQR113C");
    np_report_head(&o, "Rack 2 port 14", "2026-12-22 14:30", NpTaskRunAll, NpResultFail, &c, "0.5");
    CHECK_STR(t, "Rack 2 port 14\n\n  Test            Run All, FAIL\n  Date            2026-12-22 14:30\n"
                 "  Module          ASF-10G2-T (AQR113C)\n  Tester          nuts 0.5\n");
    r.have = 0xFFFF;
    r.watch.elapsed_s = 7300;
    r.watch.mbps = 10000;
    r.watch.drops = 1;
    r.watch.down_ds = 32;
    r.watch.ev_n = r.watch.ev_total = 2;
    r.watch.ev[0].kind = NpWatchDown;
    r.watch.ev[0].at_s = 5;
    r.watch.ev[0].n = 32;
    r.watch.ev[1].kind = NpWatchErrors;
    r.watch.ev[1].at_s = 70;
    r.watch.ev[1].n = 1;
    t[0] = 0;
    np_report_view(&o, &r, NpViewWatch, "Watch", "");
    CHECK(strstr(t, "\nWatch\n  Time            2 h 01 min\n") == t);
    CHECK(strstr(t, "  23:59:55        Link down 3.2 s\n") && strstr(t, "  00:01:00 +1 d   1 error\n"));
    t[0] = 0;
    np_report_view(&o, &r, NpViewText, "SFP Module", "one\ntwo");
    CHECK_STR(t, "\nSFP Module\n  one\n  two\n");
    for(int fillv = 0; fillv < 2; fillv++) { /* all zero, and nonsense: nothing may overrun */
        if(fillv) memset(&r, 0x7F, sizeof(r));
        r.have = 0xFFFF;
        for(uint8_t v = 1; v < NpViewCount; v++) {
            t[0] = 0;
            if(fillv) { /* names are always terminated */
                r.sw.name[31] = r.sw.port[31] = r.sw.descr[31] = r.sw.platform[39] = r.sw.vlan_name[15] = r.sw.speed[17] = 0;
                r.net.domain[23] = r.net.error[23] = r.tdr.msg[27] = 0;
            }
            np_report_view(&o, &r, v, "T", "");
            CHECK(strlen(t) > 3 && t[strlen(t) - 1] == '\n');
        }
    }
}

static void test_next_name(void) {
    static const char* const t[][2] = {{"rack2_port14", "rack2_port15"}, {"p09", "p10"}, {"a99", "a100"}, {"office", "office 2"}, {"9", "10"}};
    char b[32];
    for(size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
        strcpy(b, t[i][0]);
        CHECK(np_next_name(b, sizeof(b)));
        CHECK_STR(b, t[i][1]);
    }
    strcpy(b, "a99");
    CHECK(!np_next_name(b, 4));
}

/* The Flipper and a computer at the same time: each gets its own answers. */
static void test_two_hosts(void) {
    tui_board(ModCopper1G);
    NpConfig cfg = settings()->cfg;
    /* the computer talks the wire protocol; both say hello */
    board.frames_from = HalHostUsb;
    board_cmd(NP_CMD_HELLO, NULL, 0, 0);
    inst_poll();
    board.frames_from = HalHostFlipper;
    board_cmd(NP_CMD_HELLO, NULL, 0, 0);
    inst_poll();
    CHECK(inst.host[HalHostUsb - 1].framed);

    /* the Flipper runs a live test; the computer's STOP a second later is not for it */
    memset(board.dones_to, 0, sizeof(board.dones_to));
    uint32_t t0 = board.ms;
    board_start(NpTaskLink, &cfg);
    board.frames_from = HalHostUsb;
    board_cmd(NP_CMD_STOP, NULL, 0, 1000);
    /* two seconds later the computer starts its own: the Flipper is told that its test ended */
    NpStart st = {.task = NpTaskSelfTest, .cfg = cfg};
    board_cmd(NP_CMD_START, &st, sizeof(st), 3000);
    for(int i = 0; i < 1000 && !board.dones_to[HalHostUsb]; i++) inst_poll();
    CHECK(board.dones_to[HalHostFlipper] == 1 && board.dones_to[HalHostUsb] == 1);
    CHECK(board.done_ms[HalHostFlipper] - t0 >= 3000 && board.done_ms[HalHostUsb] >= board.done_ms[HalHostFlipper]);
    CHECK(board.done.task == NpTaskSelfTest);

    /* a setting changed on one side shows up on the other */
    NpSettings ns = *settings();
    ns.cfg.nvp_pct = 71;
    board.have = 0;
    board_cmd(NP_CMD_SET_SETTINGS, &ns, sizeof(ns), 0);
    inst_poll();
    CHECK((board.have >> (NP_EVT_SETTINGS - 0x80) & 1u) && board.settings.cfg.nvp_pct == 71);
    CHECK(board.nv_saves == 1); /* at once */
}

/* Tests one after another share the link; an idle one is held, then let go. */
static void test_link_hold(void) {
    tui_board(ModCopper1G);
    NpConfig cfg = settings()->cfg;
    cfg.ber_seconds = 1;
    settings()->hold_min = 1;
    board_start(NpTaskBer, &cfg);
    CHECK(board_run() && inst.ext_mbps == 1000 && inst.link_seen);
    int an = board.an_restarts;
    board_start(NpTaskIp, &cfg);
    CHECK(board_run() && board.done.result == NpResultPass);
    board_start(NpTaskNeighbor, &cfg);
    board.deadline_ms = board.ms + 3000;
    CHECK(board_run());
    board.deadline_ms = 0;
    CHECK(board.an_restarts == an && inst.ext_mbps == 1000); /* never negotiated again */
    /* 50 s idle: still there; past a minute: asleep */
    idle_for(50000);
    CHECK(!inst.phy_sleeping && inst.ext_mbps == 1000);
    idle_for(15000);
    CHECK(inst.phy_sleeping && inst.ext_mbps == 0);
}

/* The menus' tables: every setting can be stepped through all its choices. */
/* The Flipper prints its system log on the header's UART while no app uses it. That must
 * neither open a terminal there nor keep one from the USB port. */
static void test_uart_log(void) {
    static const char log[] = "\r\n\x1b[0;32m53120 [I][Loader] Application stopped\x1b[0m\r\n";
    console_reset();
    con_clear();
    board.term_open = false;
    board_type(log, 0);
    board.cmd[(board.cmd_tail + 3) % 4].from = HalHostFlipper;
    for(int i = 0; i < 50; i++) inst_poll();
    CHECK(!console_on());
    board_type("\r", 0); /* a key at the USB port: the menus */
    for(int i = 0; i < 50; i++) inst_poll();
    CHECK(console_on_host(HalHostUsb) && tui_active());
    console_reset();
    /* Ctrl-] does open one there, until the USB port opens */
    hal_delay_ms(1100); /* what is left of the log's text is dropped */
    con_clear();
    board_type("\x1d", 0);
    board.cmd[(board.cmd_tail + 3) % 4].from = HalHostFlipper;
    for(int i = 0; i < 50; i++) inst_poll();
    CHECK(console_on_host(HalHostFlipper));
    con_clear();
    board.term_open = true;
    CHECK(term_until("Run All", 3000));
    CHECK(console_on_host(HalHostUsb));
    board.term_open = false;
    for(int i = 0; i < 50; i++) inst_poll();
    console_reset();
}

/* A 10 ft patch cable between two AQR113C boards, 36 samples from number 36 (the far module
 * unpowered) and 44 (powered), as read from the PHY: the end's echo is mostly larger than the launch. */
static const int32_t tdr_far_off[4][36] = {
    {-81, 114, -103, -16, 109, -121, -125, -121, 98, -107, 88, -129, 127, -126, 125, -123, 113, 77, -300, -2635, -339, -1291, 626, -1560, -230, -1427, 10345, 11827, -6839, 920, -561, 1161, 125, 823, 261, 659},
    {-90, -119, 86, 127, 54, 113, -119, 95, -114, 258, -130, -132, 304, -620, 1471, -2763, 5447, -18495, -4970, 11548, -5260, 2993, -4730, 1601, -7150, 22104, 32584, -19740, 3771, -2625, 3323, -995, 2379, 370, 1595, 839},
    {-124, -87, -124, 60, -71, -107, -121, 127, -126, 131, -129, 381, -385, 640, -640, 895, -894, 132, -12673, 8835, -126, 896, -894, 126, -384, -896, 9088, 4992, -3480, 895, -181, 634, 128, 384, 133, 252},
    {-13, -57, -64, 17, -62, -53, -62, -63, 63, -64, 64, -191, 192, -320, 372, -449, 575, -577, 194, -7997, 5183, -960, 1127, -704, -830, -89, -62, 12352, -1089, -1344, 134, 448, 63, 447, 448, 193},
};
static const int32_t tdr_far_on[4][36] = {
    {-105, -58, -98, 81, -127, -119, -123, -82, -107, -128, 126, -128, 128, -128, 381, -1154, -897, -386, -385, 178, -1154, 128, 884, 10074, -954, -1678, 380, 382, 127, 383, 128, 382, 367, 381, 166, 376},
    {-64, 64, -65, 192, -193, 318, -441, 447, -448, 191, -6977, 4317, -960, 571, -576, -705, 62, -894, 12374, -695, -2249, 320, 320, 63, 404, 192, 398, 192, 320, 192, 315, 203, 192, 191, 191, 192},
    {-59, -62, 63, -65, 64, -64, -64, 191, -434, 784, -1384, 2713, -9576, -2315, 7672, -1902, 1018, -904, -65, -703, 2613, 11481, -2710, -441, -192, 576, -63, 555, 191, 320, 218, 293, 252, 220, 198, 192},
    {64, -62, 64, -185, 191, -321, 331, -449, 575, -577, 216, -7905, 5183, -963, 1215, -705, -833, -65, 63, 12479, -1089, -1458, 191, 447, 63, 446, 447, 193, 191, 319, 191, 199, 318, 192, 303, 191},
};

/* Read from the PHY in tens: a good pair, a pair with a wire missing at the far end of 10 ft
 * (its launch is a thirteenth of its echo), and two open ones, the last with the smallest launch
 * seen, a 35th of its echo (only their larger samples). */
static const int16_t tdr_ends[6][48] = {
    {-10, -11, -11, -12, 11, -12, 10, -10, -12, 12, -12, 20, -38, 64, -294, -166, 64, -117, 63, -64, 63, -38, 987, 12, -217, 38, 13, 12, 38, 12, 38, 19, 37, 12, 28, 13, 13, 13, 12, 12, 13, 12, 12, 12, 12, 12, 12, 12},
    {11, 0, 12, -13, 12, -12, 8, 12, -38, 38, -109, 217, -780, -166, 447, -64, -217, 463, -780, 1190, -10135, -2514, 4185, -345, 422, -217, 268, -678, 1405, -192, -140, 38, 64, -13, -12, 166, -89, 64, 63, 64, 12, 64, 12, 64, 63, 38, 38, 12},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -760, 0, 840, 0, 0, 0, 0, 890, -4370, -7300, 4490, 0, 670, 0, 0, 0, 610, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 13, -64, 140, -389, 12, -222, 296, -499, 653, -781, 459, -13513, 2058, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    /* two good ones: ringing before the launch, and a tail that is not back at zero */
    {-11, 9, 8, -11, -11, -11, 11, -8, -9, 12, -11, 10, -11, -12, 12, -12, 37, -52, 89, -349, -239, 115, -61, -12, -12, -38, 26, 1070, -63, -221, 56, 12, 28, 38, 12, 38, 29, 37, 25, 26, 19, 19, 20, 15, 18, 15, 16, 13},
    {0, -7, -11, -11, -8, -10, -11, -8, 8, -10, 12, -18, 36, -43, 57, -58, 68, -57, -25, -1404, 223, -58, -8, -164, 160, -533, 1755, 1991, -1262, 162, -97, 202, -11, 137, 32, 102, 67, 76, 66, 69, 60, 63, 58, 60, 56, 59, 57, 59},
};

/* Pairs B, C and D of a 50 ft chain with an open end, in tens: the echo's peak overflowed. */
static const int16_t tdr_wrapped[3][92] = {
    {-2, 5, 6, -2, -2, -3, 6, -6, 6, -19, 20, -32, 45, -58, 70, -82, 44, -1081, 697, -108, 70, -83, 44,
     -108, 6, -173, 151, 19, 70, -221, 70, 19, 83, 108, -147, 70, 47, -44, 19, -185, 185, 57, -32, -6,
     6, -19, 6, -32, 83, -19, -32, 134, -326, 748, 1785, 249, 2412, -211, 351, -326, 121, -255, 146,
     -121, -6, -70, -6, -19, -35, -96, 109, -11, 6, -32, -19, 19, 70, -96, -7, -32, 73, 6, -72, 5, 70,
     70, 32, -6, 57, -19, 19, 70},
    {12, -12, 12, -37, 38, -64, 78, -90, 115, -115, 64, -1753, 1267, -13, 89, -115, 89, -140, 64, -63,
     63, 12, 38, -89, -140, 268, -294, 192, -51, 12, 38, 12, -38, 63, -89, 64, 12, -12, -3, 12, 12,
     -64, 64, -12, 89, -191, 319, -499, 806, -139, 2623, 2164, -217, 192, -191, -12, -114, -63, 28,
     -64, -12, -12, 12, -38, 13, 12, -12, 12, -12, -12, 12, 17, -12, 64, -89, 89, 12, -38, -13, -12,
     37, 38, 38, 23, 12, 38, -12, 371, 345, 12, 64, 38},
    {-11, -12, 11, -12, 12, -12, 12, -38, 48, -64, 89, -89, 63, -1113, 703, -89, 89, -89, 63, -166,
     140, -142, -218, 115, 115, -243, 192, -38, 242, -14, -38, 12, -12, 12, -63, -64, 166, -64, -4, 12,
     38, -38, -12, -13, 140, -191, 294, -499, 837, -12, 2393, 2265, -243, 217, -217, -12, -71, -12, 0,
     -65, -13, -13, -12, -140, 64, 38, -12, 12, -12, 12, -13, -115, -12, -38, 89, -64, -12, 115, 38,
     12, 38, 12, -12, 38, -12, 371, 294, 12, 64, 38, 63, 40},
};

static void test_length_estimate(void) {
    char b[24];
    np_port_short(b, sizeof(b), "GigabitEthernet1/0/39");
    CHECK(strcmp(b, "Gi1/0/39") == 0);
    np_port_short(b, sizeof(b), "ge-0/0/3");
    CHECK(strcmp(b, "ge-0/0/3") == 0);
    NutsPhy ph = {.advertised = NP_SPD_ALL};
    NutsPhyStatus pst = {.link = true, .lp_valid = true, .speed = 100, .lp_adv = NP_SPD_UPTO_1G};
    CHECK(nuts_phy_slower(&ph, &pst)); /* both can do 1G */
    pst.speed = 1000;
    CHECK(!nuts_phy_slower(&ph, &pst));
    ph.advertised = NP_SPD_UPTO_100; /* asked for no more */
    pst.speed = 100;
    CHECK(!nuts_phy_slower(&ph, &pst));
    np_vlan_text(b, sizeof(b), 30, "VLAN 0030");
    CHECK(strcmp(b, "30") == 0);
    np_vlan_text(b, sizeof(b), 30, "VLAN0300");
    CHECK(strcmp(b, "30 VLAN0300") == 0);
    np_vlan_text(b, sizeof(b), 30, "Staff");
    CHECK(strcmp(b, "30 Staff") == 0);
    np_vlan_text(b, sizeof(b), 30, "");
    CHECK(strcmp(b, "30") == 0);
    np_fmt_cable_length(b, sizeof(b), 30, false);
    CHECK_STR(b, "~30 m");
    np_fmt_cable_length(b, sizeof(b), NP_LEN_CLASS, false);
    CHECK_STR(b, "<50 m");
    np_fmt_cable_length(b, sizeof(b), NP_LEN_CLASS + 4, true);
    CHECK_STR(b, ">460 ft");
    np_fmt_cable_length(b, sizeof(b), NP_LEN_CLASS + 5, true);
    CHECK_STR(b, "?");
    np_fmt_length(b, sizeof(b), 4, false);
    CHECK(strcmp(b, "~4 m") == 0);
    np_fmt_length(b, sizeof(b), 4, true);
    CHECK(strcmp(b, "~13 ft") == 0);
}

/* The four pairs of a 2 ft cable and three of a 3 ft one, in tens, from 6 samples before the launch: the
 * end's echo runs into it, and the largest thing after them is its ringing (read as 5 ft, and 16 ft once). */
static const int16_t tdr_short[7][30] = {
    {6, -6, 5, 6, -19, 19, -697, 149, 1368, -436, 18, -55, 70, -19, 53, 6, 31, 18, 27, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19},
    {6, 29, -70, 147, -288, 544, -3206, 185, 4233, -1183, 274, -314, 172, -82, 70, 6, 19, 19, 19, 31, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19},
    {-12, 36, -64, 140, -268, 473, -3596, 115, 4979, -1114, 141, -320, 166, -89, 89, -12, 38, 12, 12, 13, 12, 12, 12, 12, 12, 12, 13, 12, 12, 12},
    {12, -12, 38, -64, 140, -625, -755, 1389, 934, -448, -13, -38, 63, -12, 38, 12, 37, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12},
    {-6, 25, -53, 95, -151, 265, -794, -185, 236, 1311, -82, -238, 19, 44, -6, 57, -6, 45, 6, 32, 19, 23, 19, 19, 19, 19, 19, 19, 19, 19},
    {-12, 12, -64, 115, -192, 371, -1267, -243, 1113, 781, 217, -345, 100, -13, 38, 38, 12, 38, 12, 38, 13, 12, 12, 12, 12, 12, 12, 12, 12, 12},
    {-10, 12, -52, 109, -196, 380, -1173, -460, 475, 1464, 778, -697, 201, -64, 90, 30, 38, 53, 30, 42, 34, 37, 36, 36, 36, 33, 34, 36, 35, 34},
};

/* 3,6 of a 70 ft chain into a router's port, in tens, from 6 samples before the launch, which two dips
 * nearly alike lead up to. */
static const int16_t tdr_dips[60] = {
    -25, 41, -75, 76, -76, 25, -1033, 486, -16, 25, -301, 179, -28, -25, -128, 383, -127, 25, -76, 76, -88, -76, 25, 281, -146, 25, -25, -76, 177, -209, 25, -128, 76, 230, -76, -76, -127, 281, -25, -25, 25, -25, 25, -76, 76, 76, -27, 25, -35, 82, -314, -426, 974, 113, -52, 8, 72, -24, 62, 25};

static void test_tdr_analyze(void) {
    NpTdrPair q;
    int8_t trace[40];
    uint32_t t0;
    for(int run = 0; run < 2; run++) {
        const int32_t(*cap)[36] = run ? tdr_far_on : tdr_far_off;
        uint32_t from = run ? 44u : 36u;
        for(int p = 0; p < 4; p++) {
            int32_t v[60];
            for(int i = 0; i < 60; i++) v[i] = i < 36 ? cap[p][i] : 128; /* the quiet tail */
            CHECK(aqr_tdr_analyze(v, 60, 66, 1, 32, &q, trace, &t0));
            CHECK(from + t0 >= 53 && from + t0 <= 60);
            CHECK(q.status == NpTdrShort && q.distance_dm >= 26 && q.distance_dm <= 36); /* 30.5; a port: fewer ohms */
            CHECK(q.amplitude < -60);
            int top = 0;
            for(int k = 0; k < 32; k++)
                if(trace[k] < trace[top]) top = k;
            CHECK(top >= 5 && top <= 7);
        }
        /* the same cable with a coupler and 10 m more: the first echo is not the end */
        int32_t v[80];
        for(int i = 0; i < 80; i++) v[i] = i < 36 ? cap[2][i] / (i > 22 ? 3 : 1) : 128 / 3;
        for(int i = 30; i < 80; i++) v[i] = 42;
        v[49] = 4000;
        v[50] = 9000;
        v[51] = -2000;
        CHECK(aqr_tdr_analyze(v, 80, 66, 1, 32, &q, trace, &t0));
        CHECK(q.distance_dm > 130 && q.distance_dm < 190);
    }
    for(int p = 0; p < 6; p++) { /* an open end points up, whatever is left of the launch */
        int32_t v[48];
        for(int i = 0; i < 48; i++) v[i] = tdr_ends[p][i] * 10;
        CHECK(aqr_tdr_analyze(v, 48, 66, 1, 24, &q, trace, &t0));
        static const uint8_t at[6] = {14, 12, 10, 6, 19, 19};
        bool open = p >= 1 && p <= 3;
        CHECK(t0 == at[p]);
        CHECK(q.status == (open ? NpTdrOpen : NpTdrShort) && q.distance_dm >= 26 && q.distance_dm <= 36);
        CHECK(q.amplitude == (open ? 100 : -100));
        int top = 0;
        for(int k = 0; k < 24; k++)
            if((trace[k] < 0 ? -trace[k] : trace[k]) > (trace[top] < 0 ? -trace[top] : trace[top])) top = k;
        CHECK(top >= 5 && top <= 7 && (trace[top] > 0) == open);
    }
    for(int p = 0; p < 3; p++) { /* read right, it is where the pair's other captures had it */
        static const uint16_t at[3] = {177, 180, 170};
        int32_t v[92];
        for(int i = 0; i < 92; i++) v[i] = tdr_wrapped[p][i] * 10;
        CHECK(aqr_tdr_analyze(v, 92, 66, 2, 40, &q, trace, &t0) && q.status == NpTdrShort);
        CHECK(aqr_tdr_unwrap(v, 92, t0));
        CHECK(aqr_tdr_analyze(v, 92, 66, 2, 40, &q, trace, &t0) && q.status == NpTdrOpen);
        CHECK(q.distance_dm + 3 >= at[p] && q.distance_dm <= at[p] + 3);
        CHECK(!aqr_tdr_unwrap(v, 92, t0)); /* once */
    }
    for(int p = 0; p < 7; p++) { /* too short to tell: no length, not a wrong one */
        int32_t v[60];
        for(int i = 0; i < 60; i++) v[i] = i < 10 ? 0 : tdr_short[p][i < 40 ? i - 10 : 29] * 10;
        CHECK(aqr_tdr_analyze(v, 60, 66, 1, 32, &q, trace, &t0));
        CHECK(t0 == 16 && q.distance_dm == 0 && q.status == NpTdrOk);
        /* a coupler there and a weak end far behind it: that end */
        v[46] = v[59] + (tdr_short[p][29] - tdr_short[p][6]) * 10 / 12;
        CHECK(aqr_tdr_analyze(v, 60, 66, 1, 32, &q, trace, &t0));
        CHECK(q.status == NpTdrShort && q.distance_dm >= 136 && q.distance_dm <= 143); /* 30 samples */
    }
    for(int p = 0; p < 8; p++) { /* the 10 ft captures with the end moved in, to 6 samples: 2.0 m */
        const int32_t* cap = p < 4 ? tdr_far_on[p] : tdr_far_off[p - 4];
        int32_t v[60], w[60];
        for(int i = 0; i < 60; i++) v[i] = i < 36 ? cap[i] : 128;
        CHECK(aqr_tdr_analyze(v, 60, 66, 1, 32, &q, trace, &t0));
        uint32_t end = t0 + 5u;
        for(uint32_t i = end; i < 36u; i++)
            if(v[i] > v[end]) end = i;
        for(uint32_t i = 0; i < 60u; i++) w[i] = i < t0 + 4u ? v[i] : i + end - t0 - 6u < 60u ? v[i + end - t0 - 6u] : 128;
        CHECK(aqr_tdr_analyze(w, 60, 66, 1, 32, &q, trace, &t0));
        CHECK(q.status == NpTdrShort && q.distance_dm >= 15 && q.distance_dm <= 25);
    }
    for(int more = -10; more <= 20; more += 10) { /* the second dip deeper, as deep, or less: the same launch */
        int32_t v[90];
        for(int i = 0; i < 90; i++) v[i] = i < 10 ? 0 : i < 70 ? tdr_dips[i - 10] * 10 : 250;
        v[14] = v[12] + more;
        CHECK(aqr_tdr_analyze(v, 90, 66, 2, 40, &q, trace, &t0));
        CHECK(t0 == 16 && q.distance_dm >= 215 && q.distance_dm <= 223); /* 238 read */
    }
    /* into the built-in test's result: the same echo gets finer, another one stays */
    NpTdr b, wv;
    memset(&b, 0, sizeof(b));
    memset(&wv, 0, sizeof(wv));
    b.pair[0].distance_dm = 60;
    b.pair[1].distance_dm = 200;
    b.pair[1].status = NpTdrShort;
    wv.pair[0].distance_dm = wv.pair[1].distance_dm = wv.pair[2].distance_dm = 53;
    wv.pair[1].status = NpTdrOpen;
    aqr_tdr_merge(&b, &wv);
    CHECK(b.pair[0].distance_dm == 53 && b.pair[1].distance_dm == 200 && b.pair[1].status == NpTdrShort);
    CHECK(b.pair[2].distance_dm == 53 && b.pair[3].distance_dm == 0);

    /* 70 ft through many couplers, one of them stronger on 1,2 than its end */
    static const struct { uint16_t in[4], out[4]; } lens[] = {
        {{93, 214, 219, 207}, {0, 214, 219, 207}},
        {{93, 95, 219, 207}, {0, 0, 219, 207}},
        {{27, 33, 34, 30}, {27, 33, 34, 30}}, /* 10 ft */
        {{27, 30, 31, 219}, {27, 30, 31, 219}}, /* one alone proves nothing */
        {{93, 0, 0, 0}, {93, 0, 0, 0}},
    };
    for(unsigned k = 0; k < 5; k++) {
        memset(&b, 0, sizeof(b));
        memset(&wv, 0, sizeof(wv));
        for(int i = 0; i < 4; i++) wv.pair[i].distance_dm = lens[k].in[i];
        aqr_tdr_merge(&b, &wv);
        for(int i = 0; i < 4; i++) CHECK(b.pair[i].distance_dm == lens[k].out[i]);
    }
    memset(&b, 0, sizeof(b)); /* a fault nearer than the end stays where it is */
    b.pair[0].status = NpTdrOpen;
    b.pair[0].distance_dm = 90;
    wv.pair[0].distance_dm = 93;
    wv.pair[1].distance_dm = wv.pair[2].distance_dm = wv.pair[3].distance_dm = 210;
    aqr_tdr_merge(&b, &wv);
    CHECK(b.pair[0].distance_dm == 93 && b.pair[1].distance_dm == 210);

    int32_t none[60] = {0};
    CHECK(!aqr_tdr_analyze(none, 60, 66, 1, 32, &q, trace, &t0) && q.distance_dm == 0);
}

static void test_shared_formats(void) {
    char b[16];
    CHECK(strcmp(nuts_fmt_count(b, sizeof(b), 999), "999") == 0);
    CHECK(strcmp(nuts_fmt_count(b, sizeof(b), 1005), "1,005") == 0);
    CHECK(strcmp(nuts_fmt_count(b, sizeof(b), 8369473), "8,369,473") == 0);
    CHECK(strcmp(nuts_fmt_count(b, sizeof(b), 4294967295u), "4,294,967,295") == 0);

    NpNet n = {.ip = {21, 168, 1, 250}, .mask = {255, 255, 255, 0}, .gw = {192, 168, 1, 1}};
    CHECK(np_gw_outside(&n));
    n.ip[0] = 192;
    CHECK(!np_gw_outside(&n));
    memset(n.gw, 0, 4); /* none set */
    CHECK(!np_gw_outside(&n));

    /* crosstalk limits rise with frequency, without steps, fair always below poor */
    NpRange last = np_range_next(10);
    CHECK(last.fair == -40 && last.poor == -25);
    for(uint16_t f = 11; f <= 300; f++) {
        NpRange r = np_range_next(f);
        CHECK(r.fair >= last.fair && r.fair - last.fair <= 1 && r.poor >= last.poor && r.fair < r.poor);
        last = r;
    }
    CHECK(last.fair == -21 && last.poor == -15);

    /* how far to capture: known ends, a pair without one, nothing known */
    NpTdr t;
    memset(&t, 0, sizeof(t));
    for(int i = 0; i < 4; i++) t.pair[i].distance_dm = (uint16_t)(100 + i);
    CHECK(aqr_tdr_hint(&t, 0) == 103);
    t.pair[2].distance_dm = 0;
    CHECK(aqr_tdr_hint(&t, 0) == 0);
    CHECK(aqr_tdr_hint(&t, 50) == 103);
    CHECK(aqr_tdr_hint(&t, 400) == 400);
}

static void test_options(void) {
    NpSettings a;
    np_settings_default(&a);
    for(uint8_t i = 0; i < NpSetCount; i++) {
        char t[24] = "";
        CHECK(np_set_name(i)[0] && np_set_hint(i)[0]);
        np_set_text(&a, i, t, sizeof(t));
        CHECK(t[0]);
        for(uint8_t c = 0; c < np_set_choices(i); c++) {
            np_set_pick(&a, i, c);
            CHECK(np_set_index(&a, i) == c);
        }
    }
    uint8_t ip[4] = {1, 2, 3, 4};
    CHECK(!np_parse_ip("1.2.3", ip) && !np_parse_ip("1.2.3.256", ip) && !np_parse_ip("1.2.3.4.", ip) && !np_parse_ip("", ip));
    CHECK(ip[0] == 1 && np_parse_ip("192.168.0.9", ip) && ip[0] == 192 && ip[3] == 9);
    char d[16];
    np_fmt_dist(d, sizeof(d), 33, false);
    CHECK_STR(d, "3.3 m");
    np_fmt_dist(d, sizeof(d), 305, true);
    CHECK_STR(d, "100 ft");
    np_fmt_dist(d, sizeof(d), NP_TDR_NEAR, true);
    CHECK_STR(d, "<3 ft");
    np_fmt_dist(d, sizeof(d), NP_TDR_NEAR, false);
    CHECK_STR(d, "<1 m");
    /* the trace ends shortly after the cable, whatever was sampled beyond it */
    NpTdr t;
    memset(&t, 0, sizeof(t));
    t.trace_len = NP_TDR_TRACE_MAX;
    t.trace_step_dm = 5;
    t.pair[2].distance_dm = 100;
    CHECK(np_tdr_end_dm(&t) == 100);
    CHECK(np_tdr_points(&t) * 5 >= 110 && np_tdr_points(&t) * 5 <= 140);
    t.pair[2].distance_dm = 0;
    t.trace[1][20] = 60;
    t.trace[1][50] = 6; /* noise */
    CHECK(np_tdr_points(&t) == 24);
}

/* The reference ranges against bench cables of known condition (AQR113C captures). */
static void test_ranges(void) {
    /* worst pair at 10/100/250 MHz, dBm */
    static const struct {
        const char* cable;
        int16_t next[3];
        int16_t snr, ldpc;
        NpZone z_next100, z_snr, z_ldpc;
    } c[] = {
        {"Cat6 control", {-60, -32, -27}, 41, 1327, NpZoneGood, NpZoneGood, NpZoneGood},
        {"22 ft", {-60, -32, -27}, 36, 1057, NpZoneGood, NpZoneGood, NpZoneGood},
        {"untwisted plug", {-55, -24, -25}, 39, 1362, NpZoneFair, NpZoneGood, NpZoneGood},
        {"vintage Cat5", {-60, -32, -27}, 29, 1776, NpZoneGood, NpZoneFair, NpZoneFair},
        {"split pair", {-9, -11, -13}, 0, 2500, NpZonePoor, NpZonePoor, NpZonePoor},
    };
    for(size_t i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        NpRange r = np_range_next(100);
        CHECK(np_zone(&r, c[i].next[1]) == c[i].z_next100);
        CHECK(np_zone(&np_range_snr, c[i].snr) == c[i].z_snr);
        CHECK(np_zone(&np_range_ldpc, c[i].ldpc) == c[i].z_ldpc);
    }
    NpRange r10 = np_range_next(10), r250 = np_range_next(250);
    CHECK(np_zone(&r10, -60) == NpZoneGood && np_zone(&r10, -9) == NpZonePoor);
    CHECK(np_zone(&r250, -27) == NpZoneGood && np_zone(&r250, -13) == NpZonePoor);
    CHECK(np_zone(&np_range_noise, 60) == NpZoneGood && np_zone(&np_range_noise, 1600) == NpZonePoor);
    CHECK(np_zone(&np_range_rx_dbm, -60) == NpZoneGood && np_zone(&np_range_rx_dbm, -210) == NpZonePoor);
    CHECK(np_scale(&np_range_snr, 40, 100) == 50 && np_scale(&np_range_snr, -5, 100) == 0 &&
          np_scale(&np_range_snr, 200, 100) == 100);
    for(uint8_t t = 1; t < NpTaskCount; t++) CHECK(np_task_name(t)[0] != 0);

    /* Run All opens with the plain facts */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModCopper1G;
    board.b_link = true;
    inst_init();
    NpConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.ber_seconds = 1;
    board.deadline_ms = board.ms + 30000;
    board_start(NpTaskRunAll, &cfg);
    CHECK(board_run());
    NpPage pg;
    CHECK(suite_render_page(0, &pg) && pg.kind == NpPageSummary);
    CHECK(strstr(pg.body, "Link: 1G") != NULL && strstr(pg.body, "Bit errors: 0") != NULL);
}

static void test_sfplab_updates(void) {
    /* 1. Broadcom BCM84891L (10Gtek ASF-10G-T80 / Wiitek UF-RJ45-10G-100):
     *    RollBall V13 + universal *.xx64 guard + 7.FFF9 speed + MDIO Cmd Handler + ECD */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    aq_power_up();
    board.aq.id1_ovr = 0x3590u;
    board.aq.id2_ovr = 0x5081u;
    board.aq.txdis = 0; /* BCM84891L powers up with transmitters enabled (unlike AQR113C) */
    board.ms = 8000;
    board.powered = true;
    SfpInfo info;
    CHECK(sfp_read_info(&info));
    NutsPhy phy;
    CHECK(nuts_phy_probe(&phy));
    CHECK(phy.kind == NutsPhyBcm84891);
    CHECK_STR(phy.name, "BCM84891L");
    CHECK((phy.caps & (NP_CAP_TDR_BASIC | NP_CAP_ABS_SNR | NP_CAP_DIE_TEMP)) ==
          (NP_CAP_TDR_BASIC | NP_CAP_ABS_SNR | NP_CAP_DIE_TEMP));
    CHECK((phy.caps & NP_CAP_TDR_WAVE) == 0);

    /* Universal RollBall *.xx64 safety guard must be auto-armed for non-AQR RollBall PHYs */
    uint16_t dummy = 0;
    CHECK(!sfp_mdio_read(SfpMdioRollball, 1, 0x0064u, &dummy));
    CHECK(!sfp_mdio_read(SfpMdioRollball, 3, 0xC864u, &dummy));

    /* Speed decode via 7.FFF9 Aux Status Summary across all 5 copper speeds */
    CHECK(nuts_phy_start(&phy, NUTS_SPD_ALL));
    NutsPhyStatus st;
    static const uint16_t bcm_codes[5] = {0xFD1Cu, 0xFF1Cu, 0xF81Cu, 0xF91Cu, 0xFA1Cu};
    static const uint16_t bcm_mbps[5] = {100u, 1000u, 2500u, 5000u, 10000u};
    for(int i = 0; i < 5; i++) {
        board.aq.bcm_aux_spd = bcm_codes[i];
        CHECK(nuts_phy_status(&phy, &st));
        CHECK(st.link && st.speed == bcm_mbps[i]);
    }
    board.aq.bcm_aux_spd = 0;

    /* Broadcom CMD_GET_SNR (0x8030) must populate abs_snr_db_x10 and ignore pinned 0x8080 IEEE SNR */
    CHECK(nuts_phy_status(&phy, &st));
    CHECK(!st.snr_valid && st.abs_snr_valid);
    CHECK(st.abs_snr_db_x10[0] == 333 && st.abs_snr_db_x10[3] == 339);

    /* Broadcom CMD_GET_TEMP (0x8031) -> 53.0 C */
    int16_t temp_x10 = 0;
    CHECK(nuts_phy_die_temp(&phy, &temp_x10));
    CHECK(temp_x10 == 530);

    /* Broadcom Enhanced Cable Diagnostics (ECD/TDR: 1E.4006 + 1.A896..1.A89A + 7.901A APD) */
    board.aq.bcm_apd = 0x2930u;
    NpTdr bcm_tdr;
    CHECK(nuts_phy_tdr(&phy, &bcm_tdr, 66));
    CHECK(bcm_tdr.pair[0].status == NpTdrOk && bcm_tdr.pair[0].distance_dm == 0);
    CHECK(bcm_tdr.pair[1].status == NpTdrOpen && bcm_tdr.pair[1].distance_dm == 40);
    CHECK(bcm_tdr.pair[2].status == NpTdrShort && bcm_tdr.pair[2].distance_dm == 30);
    CHECK(bcm_tdr.pair[3].status == NpTdrCrossA && bcm_tdr.pair[3].distance_dm == 50);
    CHECK(board.aq.bcm_apd == 0x2930u); /* APD restored after ECD */

    /* V13 light-load 1->0 MDIO bit-drop recovery on probe + ECD (~40 ft cable, 0x0490 -> 0x0090) */
    board.aq.bcm_drop_bits = true;
    board.aq.bcm_rd_seq = 0;
    NutsPhy phy_v13;
    CHECK(nuts_phy_probe(&phy_v13));
    CHECK(phy_v13.kind == NutsPhyBcm84891 && phy_v13.id == 0x35905081u);
    board.aq.bcm_ecd_status = 0x2222u;
    board.aq.bcm_ecd_len[0] = 1167u;
    board.aq.bcm_ecd_len[1] = 1168u;
    board.aq.bcm_ecd_len[2] = 1173u;
    board.aq.bcm_ecd_len[3] = 1173u;
    CHECK(nuts_phy_tdr(&phy_v13, &bcm_tdr, 66));
    CHECK(bcm_tdr.pair[1].status == NpTdrOpen && bcm_tdr.pair[1].distance_dm == 117);
    /* Short open-cable (<3 m) blind-zone hint */
    board.aq.bcm_ecd_len[0] = 24u;
    board.aq.bcm_ecd_len[1] = 15u;
    board.aq.bcm_ecd_len[2] = 9u;
    board.aq.bcm_ecd_len[3] = 1u;
    CHECK(nuts_phy_tdr(&phy_v13, &bcm_tdr, 66));
    CHECK(strstr(bcm_tdr.msg, "blind") != NULL);
    board.aq.bcm_drop_bits = false;

    /* BCM84891L BMCR_PDOWN wake when MDIO reads blank 0x0000 while asleep */
    board.aq.bcm_pdown_blank = true;
    CHECK(nuts_phy_power_down(&phy_v13, true));
    CHECK((board.aq.pma_ctrl1 & 0x0800u) != 0);
    CHECK(nuts_phy_power_down(&phy_v13, false));
    CHECK(board.aq.pma_ctrl1 == 0x2040u);
    board.aq.bcm_pdown_blank = false;

    /* V12 idle 0x0000 MDIO reads must be rejected (never locked in as "Multi-gig PHY") */
    board.aq.bcm_zero_id = true;
    NutsPhy phy_zero;
    CHECK(!nuts_phy_probe(&phy_zero));
    board.aq.bcm_zero_id = false;

    /* 2. Hidden-DOM Optical SFP (CXtec GLC-SX-MM-CX 2015 variant) */
    memset(&board, 0, sizeof(board));
    board.module = ModOptical1G;
    board.opt_hidden_dom = true;
    CHECK(sfp_read_info(&info));
    CHECK(!info.copper && info.has_dom && info.hidden_dom);
    SfpDom dom;
    CHECK(sfp_read_dom(&dom));
    CHECK(dom.temp_c_x10 == 350 && dom.vcc_mv == 3300);
    CHECK(dom.tx_dbm_x10 <= -59 && dom.tx_dbm_x10 >= -61);
    CHECK(dom.rx_dbm_x10 <= -79 && dom.rx_dbm_x10 >= -81);
    board.opt_dark = true;
    CHECK(sfp_read_dom(&dom) && dom.rx_dbm_x10 == INT16_MIN && dom.tx_dbm_x10 == -60);
    /* the light it needs: its own limits, unless the standard's are stricter or it has none */
    static const struct {
        bool fast;
        uint16_t alarm, warn;
        int16_t fair, poor;
    } lim[] = {
        {true, 407, 1023, -99, -139},    /* a 10GBASE-SR module by the standard */
        {true, 79, 100, -99, -139},      /* one with limits of no use: -21, -20 dBm */
        {true, 0, 0, -99, -139},         /* none */
        {true, 0xFFFF, 0xFFFF, -99, -139},
        {true, 1259, 1585, -80, -90},    /* stricter than the standard */
        {true, 1585, 1585, -80, -80},    /* warning and alarm the same */
        {false, 100, 200, -170, -200},   /* 1000BASE-SX, its alarm stricter */
        {false, 0, 0, -170, -210},
    };
    for(size_t i = 0; i < sizeof(lim) / sizeof(lim[0]); i++) {
        board.opt_10g_optics = lim[i].fast;
        board.opt_rx_alarm = lim[i].alarm;
        board.opt_rx_warn = lim[i].warn;
        CHECK(sfp_read_info(&info));
        if(info.rx_fair_x10 != lim[i].fair || info.rx_poor_x10 != lim[i].poor)
            printf("limits %u: %d %d\n", (unsigned)i, info.rx_fair_x10, info.rx_poor_x10);
        CHECK(info.rx_fair_x10 == lim[i].fair && info.rx_poor_x10 == lim[i].poor);
    }
    {
        NpMetrics m = {.dom_rx_fair_x10 = -99, .dom_rx_poor_x10 = -139};
        NpRange r = np_range_light(&m);
        CHECK(np_zone(&r, -43) == NpZoneGood && np_zone(&r, -120) == NpZoneFair && np_zone(&r, -140) == NpZonePoor);
    }

    /* 3. 4-bank raw AT24C08 Optical SFP (AMC GLC-SX-MM-AMC): MUST NOT write 0x51! */
    memset(&board, 0, sizeof(board));
    board.module = ModOptical1G;
    board.opt_at24c08 = true;
    CHECK(sfp_read_info(&info));
    CHECK(!info.has_dom && !info.hidden_dom);
    CHECK(sfp_mdio_detect() == SfpMdioNone);
    CHECK(!board.at24c08_written);

    /* 4. AQR113C off-diagonal 4x4 TDR crosstalk + fast 6-point RF NEXT probe */
    memset(&board, 0, sizeof(board));
    board.module = ModMultigig;
    aq_power_up();
    board.ms = 8000;
    board.powered = true;
    board.aq.xtalk_near = 4500;
    board.aq.xtalk_body = 1500;
    CHECK(sfp_read_info(&info));
    CHECK(nuts_phy_probe(&phy) && phy.kind == NutsPhyAqr);
    NpTdr wave;
    AqrTdrXtalk xtalk;
    CHECK(aqr_tdr_wave_xtalk(&phy, 66, &wave, &xtalk));
    CHECK(wave.pair[0].distance_dm == 60);
    CHECK(xtalk.bc_peak == 4500u && xtalk.bc_near_rms >= 1500u && xtalk.bc_body_rms >= 200u);

    static const uint16_t mhz[2] = {10, 250};
    NpXtalk nq;
    CHECK(aqr_next_scan(&phy, mhz, 2, &nq, NULL));
    CHECK(nq.done && nq.freqs == 2 && nq.mhz[1] == 250);
    for(int i = 0; i < 6; i++) CHECK(nq.dbm[i][0] < -30 && nq.dbm[i][1] < nq.dbm[i][0]);

    /* 6. Opaque 1G copper SFP with raw AT24C08 spoofing fake optical DOM (Baudcom BDTR-GB-P1RC) */
    memset(&board, 0, sizeof(board));
    board.module = ModOptical1G;
    board.opt_fake_dom_copper = true;
    CHECK(sfp_read_info(&info));
    CHECK(info.copper && !info.has_dom && !info.hidden_dom);
    NpCaps ocaps;
    nuts_phy_fill_caps(&info, NULL, true, true, true, false, &ocaps);
    CHECK_STR(ocaps.chipset, "Opaque Copper");

}

static void test_boot_anims(void) {
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModCopper1G;
    board.b_link = true;
    inst_init();

    uint8_t f[HAL_RGB_N][3];

    /* 1. Verify every concrete animation (0..5) renders distinctive frames and ends in Status */
    for(uint8_t a = 0; a < NpBootRandom; a++) {
        CHECK(leds_boot_anim_name(a) != NULL && strlen(leds_boot_anim_name(a)) <= 7);
        uint32_t t0 = board.ms;
        leds_set_boot_anim(a, true);
        CHECK(leds_get_boot_anim() == a && leds_active_boot_anim() == a);
        CHECK(leds_phase() == LedPhaseBoot);
        bool saw_lit = false;
        for(uint32_t dt = 100; dt <= 1600; dt += 150) {
            leds_render(t0 + dt, f);
            for(int k = 0; k < HAL_RGB_N; k++)
                if(f[k][0] || f[k][1] || f[k][2]) saw_lit = true;
        }
        CHECK(saw_lit);
        /* Must finish cleanly into status display by 3.0 s */
        leds_render(t0 + 3000, f);
        CHECK(leds_phase() == LedPhaseStatus);
    }

    /* 2. Spot-check signature visual frames for the 5 new animations */
    /* Scanner: crimson head sweeps across D5 at 520 ms, settles on D3 at 1460 ms */
    uint32_t t0 = board.ms;
    leds_preview_anim(NpBootScanner);
    leds_render(t0 + 520, f);
    CHECK(f[4][0] > 200 && f[4][2] <= 8 && f[0][0] == 0);
    leds_render(t0 + 1460, f);
    CHECK(f[2][0] > 200 && f[2][2] <= 8);

    /* Aurora: all 5 LEDs lit with cool northern-lights cyan/emerald/violet mid-wave */
    t0 = board.ms;
    leds_preview_anim(NpBootAurora);
    leds_render(t0 + 900, f);
    for(int k = 0; k < HAL_RGB_N; k++) CHECK(f[k][1] > 0 || f[k][2] > 0);

    /* Collide: Cyan on D1 and Magenta on D5 early, then bright warm-white core at D3 */
    t0 = board.ms;
    leds_preview_anim(NpBootCollide);
    leds_render(t0 + 140, f);
    CHECK(f[0][2] > f[0][0] && f[4][0] > f[4][1]); /* cyan left, magenta right */
    leds_render(t0 + 720, f);
    CHECK(f[2][0] == 255 && f[2][1] >= 200 && f[2][2] >= 150); /* collision flash at center */

    /* Sparkle: staggered glints (D1 lights before D4 early) */
    t0 = board.ms;
    leds_preview_anim(NpBootSparkle);
    leds_render(t0 + 200, f);
    CHECK(f[0][2] > 0 && f[3][2] == 0);

    /* Warp: center-out ignition (D3 first, then D2/D4, then D1/D5) */
    t0 = board.ms;
    leds_preview_anim(NpBootWarp);
    leds_render(t0 + 200, f);
    CHECK(f[2][0] > 0 && f[0][0] == 0 && f[0][2] == 0); /* center lit, outer off */
    leds_render(t0 + 900, f);
    CHECK(f[0][2] > 0 && f[4][2] > 0); /* outer rings ignited */

    /* 3. Random mode resolves to 0..5 and varies across replays */
    leds_set_boot_anim(NpBootRandom, true);
    uint8_t first = leds_active_boot_anim();
    CHECK(first < NpBootRandom);
    leds_start_boot();
    uint8_t second = leds_active_boot_anim();
    CHECK(second < NpBootRandom && second != first);

    /* 4. NV flash persistence survives a fresh leds_init() (reboot) */
    leds_set_boot_anim(NpBootAurora, false);
    hal_rgb_brightness(96);
    leds_save_prefs();
    leds_init();
    CHECK(leds_get_boot_anim() == NpBootAurora);
    CHECK(leds_active_boot_anim() == NpBootAurora);
    CHECK(hal_rgb_get_brightness() == 96);

    /* 5. Flipper wire command NP_CMD_LED_CFG saves anim/brightness & previews live */
    NpLedCfg lc = {.boot_anim = NpBootCollide, .brightness = 160, .flags = NP_LED_FLAG_BRIGHT | NP_LED_FLAG_PREVIEW};
    board_cmd(NP_CMD_LED_CFG, &lc, sizeof(lc), 0);
    inst_poll();
    CHECK(leds_get_boot_anim() == NpBootCollide);
    CHECK(leds_phase() == LedPhaseBoot);
    CHECK(hal_rgb_get_brightness() == 160);
    CHECK(settings()->boot_anim == NpBootCollide && settings()->led_bright == 160);
    for(int i = 0; i < 1500; i++) {
        inst_poll();
        hal_delay_ms(1);
    }
    CHECK(board.nv_saves >= 1);

    /* 6. USB TUI Settings menu includes Boot Animation and cycles + previews it */
    tui_feed("x");
    tui_feed("3");
    CHECK(vt_find("Boot Animation") >= 0 && vt_find("Collide") >= 0);
    for(int i = 0; i < NpSetBootAnim + 1; i++) tui_feed("\x1b[B");
    tui_feed("\x1b[C");
    CHECK(leds_get_boot_anim() == NpBootSparkle);
    CHECK(vt_find("Sparkle") >= 0);
    tui_feed("\x1d"); /* back to CLI */

    /* 7. Console CLI `led boot warp` and `led demo scanner` */
    tui_feed("led boot warp\r");
    CHECK(leds_get_boot_anim() == NpBootWarp);
    CHECK(strstr(board.term, "Warp") != NULL);
    tui_feed("led demo scanner\r");
    CHECK(leds_get_boot_anim() == NpBootWarp);       /* saved pref unchanged by demo */
    CHECK(leds_active_boot_anim() == NpBootScanner); /* active preview is Scanner */

    /* 8. Safe hot-plug SFP power sequencing (U4 TPS2553 soft-start + FAULT + pwr CLI) */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModNone; /* empty cage at boot -> U4 MUST stay OFF! */
    board.b_link = true;
    inst_init();
    CHECK(!hal_sfp_powered());

    /* Insert module: stays OFF during 150 ms mechanical seating debounce, then powers ON */
    board.module = ModOptical1G;
    inst_poll();
    CHECK(!hal_sfp_powered());
    board.ms += 100;
    inst_poll();
    CHECK(!hal_sfp_powered());
    board.ms += 60;
    inst_poll();
    CHECK(hal_sfp_powered());

    /* Remove module: cuts U4 power IMMEDIATELY so next hot-plug is into a cold cage */
    board.module = ModNone;
    inst_poll();
    CHECK(!hal_sfp_powered());

    /* Manual `pwr off` stays off even with a module seated, and `pwr` reports U4 FAULT */
    board.module = ModCopper1G;
    board.ms += 200;
    inst_poll();
    board.ms += 200;
    inst_poll();
    CHECK(hal_sfp_powered());
    tui_feed("\x1d");
    tui_feed("pwr off\r");
    CHECK(!hal_sfp_powered());
    board.ms += 500;
    inst_poll();
    CHECK(!hal_sfp_powered()); /* stays off until `pwr on` or re-insert */
    board.sfp_fault = true;
    tui_feed("pwr on\r");
    CHECK(hal_sfp_powered() && strstr(board.term, "TRIPPED") != NULL);
}

/* ======================= WCH-ISP UART Flasher ============================ */

typedef struct {
    uint8_t chip_id;
    uint8_t dev_type;
    uint8_t rdpr;
    uint8_t user;
    uint8_t uid[8];
    uint8_t flash[4096];
    uint8_t fw[3072];
    uint32_t fw_len;
    uint8_t key[8];
    bool key_set;
    uint32_t erased_sectors;
    bool got_commit;
    bool got_unprotect;
    bool got_end;
    bool corrupt_verify;
    bool inject_glitch;
    uint8_t rx_buf[128];
    size_t rx_pos;
    size_t rx_len;
} SimWchBoot;

static void sim_wch_reply(SimWchBoot* s, uint8_t cmd, uint8_t status, const uint8_t* p, uint16_t len) {
    s->rx_pos = 0;
    s->rx_len = 0;
    if(s->inject_glitch) {
        s->rx_buf[s->rx_len++] = 0x00u;
        s->rx_buf[s->rx_len++] = 0x55u; /* stray single 0x55 before real 0x55 0xAA */
        s->rx_buf[s->rx_len++] = 0x11u;
        s->inject_glitch = false;
    }
    s->rx_buf[s->rx_len++] = WCH_ISP_RSP_H0;
    s->rx_buf[s->rx_len++] = WCH_ISP_RSP_H1;
    s->rx_buf[s->rx_len++] = cmd;
    s->rx_buf[s->rx_len++] = status;
    s->rx_buf[s->rx_len++] = (uint8_t)(len & 0xFFu);
    s->rx_buf[s->rx_len++] = (uint8_t)(len >> 8);
    uint8_t sum = (uint8_t)(cmd + status + (len & 0xFFu) + (len >> 8));
    for(uint16_t i = 0; i < len; i++) {
        s->rx_buf[s->rx_len++] = p[i];
        sum = (uint8_t)(sum + p[i]);
    }
    s->rx_buf[s->rx_len++] = sum;
}

static void sim_wch_tx(void* ctx, const uint8_t* data, size_t len) {
    SimWchBoot* s = ctx;
    if(len < 6u || data[0] != WCH_ISP_REQ_H0 || data[1] != WCH_ISP_REQ_H1) return;
    uint8_t cmd = data[2];
    uint16_t plen = (uint16_t)data[3] | ((uint16_t)data[4] << 8);
    if(len != (size_t)plen + 6u) return;
    uint8_t sum = 0;
    for(size_t i = 2; i < len - 1u; i++) sum = (uint8_t)(sum + data[i]);
    if(sum != data[len - 1u]) return;
    const uint8_t* p = &data[5];

    if(cmd == WCH_CMD_IDENTIFY) {
        uint8_t r[2] = {s->chip_id, s->dev_type};
        sim_wch_reply(s, cmd, 0x00u, r, 2u);
    } else if(cmd == WCH_CMD_READ_CONFIG) {
        uint8_t r[26];
        memset(r, 0xFFu, sizeof(r));
        r[0] = p[0];
        r[1] = 0x00u;
        r[2] = s->rdpr;
        r[3] = (uint8_t)~s->rdpr;
        r[4] = s->user;
        r[5] = (uint8_t)~s->user;
        r[14] = 0x00u;
        r[15] = 0x02u;
        r[16] = 0x09u;
        r[17] = 0x00u;
        memcpy(&r[18], s->uid, 8u);
        sim_wch_reply(s, cmd, 0x00u, r, sizeof(r));
    } else if(cmd == WCH_CMD_WRITE_CONFIG) {
        s->got_unprotect = true;
        s->rdpr = p[2];
        uint8_t r[2] = {0x00u, 0x00u};
        sim_wch_reply(s, cmd, 0x00u, r, 2u);
    } else if(cmd == WCH_CMD_ERASE) {
        s->erased_sectors = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
                            ((uint32_t)p[3] << 24);
        memset(s->flash, 0xFFu, sizeof(s->flash));
        uint8_t r[2] = {0x00u, 0x00u};
        sim_wch_reply(s, cmd, 0x00u, r, 2u);
    } else if(cmd == WCH_CMD_ISP_KEY) {
        uint8_t ck = wch_isp_calc_xor_key(s->uid, s->chip_id, s->key);
        s->key_set = true;
        uint8_t r[2] = {ck, 0x00u};
        sim_wch_reply(s, cmd, 0x00u, r, 2u);
    } else if(cmd == WCH_CMD_PROGRAM) {
        uint32_t addr = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
                        ((uint32_t)p[3] << 24);
        uint16_t dlen = plen >= 5u ? (uint16_t)(plen - 5u) : 0u;
        if(dlen == 0) {
            s->got_commit = true;
        } else if(s->key_set && addr + dlen <= sizeof(s->flash)) {
            for(uint16_t i = 0; i < dlen; i++) s->flash[addr + i] = (uint8_t)(p[5u + i] ^ s->key[i % 8u]);
        }
        uint8_t r[2] = {0x00u, 0x00u};
        sim_wch_reply(s, cmd, 0x00u, r, 2u);
    } else if(cmd == WCH_CMD_VERIFY) {
        uint32_t addr = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
                        ((uint32_t)p[3] << 24);
        uint16_t dlen = plen >= 5u ? (uint16_t)(plen - 5u) : 0u;
        uint8_t ok_b = 0x00u;
        if(s->corrupt_verify && addr >= 1024u) ok_b = 0xFEu;
        for(uint16_t i = 0; i < dlen && ok_b == 0x00u; i++) {
            uint8_t plain = (uint8_t)(p[5u + i] ^ s->key[i % 8u]);
            if(addr + i >= sizeof(s->flash) || s->flash[addr + i] != plain) ok_b = 0xFEu;
        }
        uint8_t r[2] = {ok_b, 0x00u};
        sim_wch_reply(s, cmd, 0x00u, r, 2u);
    } else if(cmd == WCH_CMD_ISP_END) {
        s->got_end = true;
        uint8_t r[2] = {0x00u, 0x00u};
        sim_wch_reply(s, cmd, 0x00u, r, 2u);
    }
}

static bool sim_wch_rx(void* ctx, uint8_t* out, uint32_t timeout_ms) {
    (void)timeout_ms;
    SimWchBoot* s = ctx;
    if(s->rx_pos >= s->rx_len) return false;
    *out = s->rx_buf[s->rx_pos++];
    return true;
}

static void sim_wch_flush(void* ctx) {
    SimWchBoot* s = ctx;
    s->rx_pos = s->rx_len;
}

static void sim_wch_delay(void* ctx, uint32_t ms) {
    (void)ctx;
    (void)ms;
}

static bool sim_wch_read_fw(void* ctx, uint32_t offset, uint8_t* buf, size_t len) {
    SimWchBoot* s = ctx;
    if(offset + len > s->fw_len) return false;
    memcpy(buf, s->fw + offset, len);
    return true;
}

static void test_wch_isp(void) {
    /* 1. Key math, UID check, flash limit decoding */
    uint8_t uid[8] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x99, 0xCC}; /* 2211+4433+6655 = CC99 */
    CHECK(wch_isp_verify_uid(uid));
    uint8_t key[8];
    uint8_t cksum = wch_isp_calc_xor_key(uid, 0x73u, key);
    uint8_t s_uid = (uint8_t)(0x11 + 0x22 + 0x33 + 0x44 + 0x55 + 0x66 + 0x99 + 0xCC);
    CHECK(key[0] == s_uid && key[6] == s_uid && key[7] == (uint8_t)(s_uid + 0x73u));
    CHECK(cksum == (uint8_t)(s_uid * 8u + 0x73u));
    CHECK(wch_isp_flash_limit(0x3Fu) == 192u * 1024u);
    CHECK(wch_isp_flash_limit(0xFFu) == 288u * 1024u);
    CHECK_STR(wch_isp_chip_name(0x73u, 0x17u), "CH32V307WCU6");

    /* 2. Full end-to-end flash of non-aligned 2500 B image with reset glitch + unprotect */
    SimWchBoot sim;
    memset(&sim, 0, sizeof(sim));
    sim.chip_id = 0x73u;
    sim.dev_type = 0x17u;
    sim.rdpr = 0x00u; /* simulate protected chip -> triggers WRITE_CONFIG unprotect */
    sim.user = 0x3Fu; /* 192 KB Flash / 128 KB RAM */
    memcpy(sim.uid, uid, 8u);
    sim.fw_len = 2500u;
    for(uint32_t i = 0; i < sim.fw_len; i++) sim.fw[i] = (uint8_t)((i * 37u + 13u) & 0xFFu);
    sim.inject_glitch = true;

    WchIspIo io = {
        .ctx = &sim,
        .tx = sim_wch_tx,
        .rx_byte = sim_wch_rx,
        .flush_rx = sim_wch_flush,
        .delay_ms = sim_wch_delay,
        .read_fw = sim_wch_read_fw,
    };
    WchIspResult res;
    CHECK(wch_isp_flash(&io, sim.fw_len, &res));
    CHECK(res.ok && res.chip_id == 0x73u && res.device_type == 0x17u);
    CHECK_STR(res.chip_name, "CH32V307WCU6");
    CHECK(res.bytes_written == 2500u);
    CHECK(sim.got_unprotect && sim.rdpr == 0xA5u);
    CHECK(sim.erased_sectors == WCH_ISP_MIN_SECTORS);
    CHECK(sim.got_commit && sim.got_end);
    CHECK(memcmp(sim.flash, sim.fw, sim.fw_len) == 0);
    /* Sector-boundary zero padding (2500..3072) */
    bool pad_ok = true;
    for(uint32_t i = sim.fw_len; i < 3072u; i++)
        if(sim.flash[i] != 0) pad_ok = false;
    CHECK(pad_ok);

    /* 3. Error paths: oversized image, wrong MCU family, verify mismatch */
    CHECK(!wch_isp_flash(&io, 200u * 1024u, &res) && !res.ok && strstr(res.error, "192 KB") != NULL);

    sim.corrupt_verify = true;
    CHECK(!wch_isp_flash(&io, sim.fw_len, &res) && !res.ok && strstr(res.error, "Verify mismatch") != NULL);
    sim.corrupt_verify = false;

    sim.dev_type = 0x19u;
    CHECK(!wch_isp_flash(&io, sim.fw_len, &res) && !res.ok && strstr(res.error, "Wrong MCU") != NULL);

    /* 4. Idle SFP hot-plug auto-detection (empty -> insert -> remove pushes NP_EVT_CAPS) */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModNone;
    inst_init();
    CHECK(!inst.present && !inst.module);
    board.caps_evts = 0;
    board.module = ModCopper1G; /* user inserts a 1G copper SFP while idle */
    for(int step = 0; step < 30 && !inst.phy_ok; step++) {
        board.ms += 250u;
        inst_poll();
    }
    CHECK(inst.module && inst.phy_ok && board.caps_evts >= 1);
    CHECK((board.last_caps.flags & (NP_CAPS_FLAG_PRESENT | NP_CAPS_FLAG_READY)) ==
          (NP_CAPS_FLAG_PRESENT | NP_CAPS_FLAG_READY));
    int prev_ce = board.caps_evts;
    board.module = ModNone; /* user pulls SFP while idle */
    board.ms += 600u;
    inst_poll();
    CHECK(!inst.present && !inst.module && board.caps_evts > prev_ce);
    CHECK((board.last_caps.flags & NP_CAPS_FLAG_PRESENT) == 0);

    /* 5. NP_CFG_FEET propagates to Run All TDR page text */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModCopper1G;
    board.b_link = false;
    board.cable_out_from = 0;
    board.cable_out_to = 0xFFFFFFFFu;
    inst_init();
    NpConfig fcfg;
    memset(&fcfg, 0, sizeof(fcfg));
    fcfg.tdr_always = NP_CFG_FEET;
    board.deadline_ms = board.ms + 30000;
    board_start(NpTaskRunAll, &fcfg);
    CHECK(board_run());
    const ResultBook* fbk = suite_book();
    bool saw_ft = false;
    for(uint8_t i = 0; i < fbk->page_count; i++) {
        NpPage fpg;
        if(suite_render_page(i, &fpg) && fpg.kind == NpPageTdr && strstr(fpg.body, "ft") != NULL)
            saw_ft = true;
    }
    CHECK(saw_ft);

    /* 6. Open-ended AQR113C Run All must emit Crosstalk and Noise / EMI result pages */
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    board.b_link = false;
    aq_power_up();
    board.aq.no_link = true;
    inst_init();
    NpConfig ocfg;
    memset(&ocfg, 0, sizeof(ocfg));
    board.deadline_ms = board.ms + 45000;
    board_start(NpTaskRunAll, &ocfg);
    CHECK(board_run());
    const ResultBook* obk = suite_book();
    bool saw_tdr = false, saw_link = false, saw_xtalk = false, saw_noise = false, saw_sum = false;
    for(uint8_t i = 0; i < obk->page_count; i++) {
        NpPage opg;
        if(!suite_render_page(i, &opg)) continue;
        if(opg.kind == NpPageTdr) saw_tdr = true;
        if(opg.kind == NpPageLink) saw_link = true;
        if(opg.kind == NpPageCrosstalk && strstr(opg.body, "B->C") != NULL &&
           strstr(opg.body, "TD-NEXT") != NULL)
            saw_xtalk = true;
        if(opg.kind == NpPageNoise && strstr(opg.body, "A:") != NULL &&
           strstr(opg.body, "D:") != NULL)
            saw_noise = true;
        if(opg.kind == NpPageSummary) saw_sum = true;
    }
    CHECK(obk->page_count == 5u && saw_tdr && saw_link && saw_xtalk && saw_noise && saw_sum);
}

typedef struct {
    char buf[16384];
    size_t len;
} LlmCap;

static void llm_cap_emit(const char* s, size_t n, void* ctx) {
    LlmCap* c = (LlmCap*)ctx;
    if(c->len + n >= sizeof(c->buf)) n = sizeof(c->buf) - 1u - c->len;
    memcpy(c->buf + c->len, s, n);
    c->len += n;
    c->buf[c->len] = '\0';
}

static void test_llm_dump(void) {
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModMultigig;
    board.b_link = true;
    aq_power_up();
    board.aq.ldpc_iter[0] = 480000;
    board.aq.ldpc_iter[1] = 12000;
    inst_init();

    /* Even if user restricted run_all_mask to NP_TEST_LINK only, Deep Dump MUST capture everything */
    NpConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.run_all_mask = NP_TEST_LINK;
    cfg.ber_seconds = 1;
    board.deadline_ms = board.ms + 60000;
    board_start(NpTaskLlmDump, &cfg);
    CHECK(board_run());

    const ResultBook* bk = suite_book();
    CHECK(bk->deep_run);
    CHECK(bk->link_up && bk->link_mbps == 10000);
    CHECK(bk->ldpc_ran && bk->tdr_ran && bk->tdr_ok);
    CHECK(bk->tdr.trace_len == NP_TDR_TRACE_MAX);
    CHECK(bk->tdr_xtalk_ok && bk->xtalk_ok && bk->noise_psd_ok);
    CHECK(bk->aqr_fw_ok);
    /* PHY must park cleanly in low-power standby after Deep Dump completes */
    CHECK(inst.phy_sleeping && inst.ext_mbps == 0);

    LlmCap cap;
    memset(&cap, 0, sizeof(cap));
    CHECK(suite_emit_llm_prompt(llm_cap_emit, &cap));
    CHECK(cap.len > 1500u);
    CHECK(memchr(cap.buf, 0x1B, cap.len) == NULL); /* strictly ANSI-free plaintext */
    CHECK(strstr(cap.buf, "=== BEGIN NUTS LLM DIAGNOSTIC PROMPT ===") != NULL);
    CHECK(strstr(cap.buf, "[Tester & Measurement Context]") != NULL);
    CHECK(strstr(cap.buf, "[Hardware & Test Setup]") != NULL);
    CHECK(strstr(cap.buf, "LLM Deep Dump") != NULL);
    CHECK(strstr(cap.buf, "[Link & PHY Diagnostics]") != NULL);
    CHECK(strstr(cap.buf, "SNR Margin (dB):") != NULL);
    CHECK(strstr(cap.buf, "[BER, LDPC & Wire-Speed Traffic]") != NULL);
    CHECK(strstr(cap.buf, "LDPC Iter1..4:") != NULL);
    CHECK(strstr(cap.buf, "[TDR & 200 MSPS Reflection Waveforms]") != NULL);
    CHECK(strstr(cap.buf, "Trace A:") != NULL && strstr(cap.buf, "Trace D:") != NULL);
    CHECK(strstr(cap.buf, "[4x4 Time-Domain Crosstalk (TD-NEXT)]") != NULL);
    CHECK(strstr(cap.buf, "[6-Pair RF Crosstalk Sweep (NEXT)]") != NULL);
    CHECK(strstr(cap.buf, "[Wideband ADC Noise Floor / EMI (PSD)]") != NULL);
    CHECK(strstr(cap.buf, "Grade") == NULL);
    CHECK(strstr(cap.buf, "=== END NUTS LLM DIAGNOSTIC PROMPT ===") != NULL);

    /* CLI `prompt` command re-emits the cached prompt without re-testing */
    con_clear();
    board_type("\x1dprompt\r", 0);
    CHECK(term_until("=== END NUTS LLM DIAGNOSTIC PROMPT ===", 2000));
    CHECK(strstr(board.term, "=== BEGIN NUTS LLM DIAGNOSTIC PROMPT ===") != NULL);

    /* TUI Run 1 lists LLM Dump */
    tui_enter();
    CHECK(tui_active());
    tui_feed("2"); /* Run 1 */
    CHECK(vt_find("LLM Dump") >= 0);
    tui_exit();
}

#ifdef SIM_STDIO
/* sim_board [copper|optical|none] [usb]: the instrument core against the
 * simulated module, bridge and LAN, speaking the wire protocol on stdio */
int main(int argc, char** argv) {
    memset(&board, 0, sizeof(board));
    np_decoder_init(&board.dec);
    board.module = ModCopper1G;
    board.b_link = true;
    for(int i = 1; i < argc; i++) {
        if(!strcmp(argv[i], "optical")) board.module = ModOptical1G;
        if(!strcmp(argv[i], "none")) board.module = ModNone;
        if(!strcmp(argv[i], "multigig")) {
            board.module = ModMultigig;
            aq_power_up();
        }
        if(!strcmp(argv[i], "usb")) board.usb = true;
        if(!strcmp(argv[i], "peer")) { /* a Nuts remote peer at the far end of the cable */
            board.lan.peer = true;
            board.lan.peer_r.phy_err_valid = true;
        }
    }
    fcntl(0, F_SETFL, fcntl(0, F_GETFL) | O_NONBLOCK);
    inst_init();
    while(!sim_eof) {
        inst_poll();
        hal_delay_ms(1);
    }
    return 0;
}
#else
static int g_part = 1, g_parts = 1, g_test;
int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if(argc > 1 && (sscanf(argv[1], "%d/%d", &g_part, &g_parts) != 2 || g_parts < 1 || g_part < 1 || g_part > g_parts)) {
        fprintf(stderr, "test_main [part/parts]\n");
        return 2;
    }
    RUN(test_lldp);
    RUN(test_cdp);
    RUN(test_talkers);
    RUN(test_ustack);
    RUN(test_fmt);
    RUN(test_proto);
    RUN(test_instrument);
    RUN(test_remote);
    RUN(test_reflect);
    RUN(test_loss);
    RUN(test_remote_reflect);
    RUN(test_console);
    RUN(test_multigig);
    RUN(test_data_path_100);
    RUN(test_multigig_far);
    RUN(test_leds);
    RUN(test_phase1_suite);
    RUN(test_phase2_aqr);
    RUN(test_phase3_peer_ctrl);
    RUN(test_bert10g);
    RUN(test_phase4_tui);
    RUN(test_views);
    RUN(test_fiber_no_link);
    RUN(test_hidden_link);
    RUN(test_slow_module_stop);
    RUN(test_network_extras);
    RUN(test_watch);
    RUN(test_report);
    RUN(test_next_name);
    RUN(test_two_hosts);
    RUN(test_link_hold);
    RUN(test_options);
    RUN(test_shared_formats);
    RUN(test_uart_log);
    RUN(test_length_estimate);
    RUN(test_tdr_analyze);
    RUN(test_ranges);
    RUN(test_sfplab_updates);
    RUN(test_boot_anims);
    RUN(test_wch_isp);
    RUN(test_llm_dump);
    printf("\n%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
#endif
