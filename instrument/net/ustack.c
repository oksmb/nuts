#include "ustack.h"

#include <string.h>

#define ETH_HDR  14
#define IP_HDR   20
#define UDP_HDR  8
#define ICMP_HDR 8

#define ET_IP  0x0800
#define ET_ARP 0x0806
#define ET_VLAN 0x8100

#define DHCP_DISCOVER 1
#define DHCP_OFFER    2
#define DHCP_REQUEST  3
#define DHCP_ACK      5
#define DHCP_NAK      6

static const uint8_t mac_bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static const uint8_t ip_bcast[4] = {255, 255, 255, 255};
static const uint8_t ip_zero[4] = {0, 0, 0, 0};
static const uint8_t mac_zero[6] = {0, 0, 0, 0, 0, 0};

static void wr16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}
static void wr32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}
static uint16_t rd16(const uint8_t* p) {
    return (uint16_t)((p[0] << 8) | p[1]);
}
static uint32_t rd32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static uint32_t us_rand(UStack* us) {
    /* xorshift32 */
    uint32_t x = us->rng ? us->rng : 0x6E757473u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    us->rng = x;
    return x;
}

static bool us_stop(UStack* us) {
    return us->drv.should_stop && us->drv.should_stop(us->drv.ctx);
}

uint16_t us_checksum(const uint8_t* data, size_t len, uint32_t sum) {
    size_t i;
    for(i = 0; i + 1 < len; i += 2) sum += (uint32_t)((data[i] << 8) | data[i + 1]);
    if(len & 1) sum += (uint32_t)(data[len - 1] << 8);
    while(sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint16_t)~sum;
}

const char* us_status_str(UsStatus s) {
    switch(s) {
    case UsOk:
        return "OK";
    case UsTimeout:
        return "Timeout";
    case UsNoRoute:
        return "No ARP reply";
    case UsStopped:
        return "Stopped";
    case UsNak:
        return "DHCP NAK";
    case UsBadReply:
        return "Bad reply";
    case UsNoConfig:
        return "No IP config";
    case UsTxFail:
        return "TX failed";
    }
    return "?";
}

void us_init(UStack* us, const UsDriver* drv, const uint8_t mac[6], uint32_t seed) {
    memset(us, 0, sizeof(*us));
    us->drv = *drv;
    memcpy(us->mac, mac, 6);
    us->rng = seed ? seed : 0x6E757473u;
    us->ip_id = (uint16_t)us_rand(us);
}

void us_set_vlan(UStack* us, uint16_t vid) {
    if(vid > 4094u) vid = 0;
    if(us->vlan == vid) return;
    us->vlan = vid;
    us->cfg.valid = false;
    memset(us->arp, 0, sizeof(us->arp));
}

void us_set_static(
    UStack* us,
    const uint8_t ip[4],
    const uint8_t mask[4],
    const uint8_t gw[4],
    const uint8_t dns[4]) {
    memset(&us->cfg, 0, sizeof(us->cfg));
    memcpy(us->cfg.ip, ip, 4);
    memcpy(us->cfg.mask, mask, 4);
    memcpy(us->cfg.gw, gw, 4);
    memcpy(us->cfg.dns[0], dns, 4);
    us->cfg.valid = true;
    us->cfg.from_dhcp = false;
    memset(us->arp, 0, sizeof(us->arp));
}

/* ---- transmit ----------------------------------------------------------- */

static bool us_send(UStack* us, size_t len) {
    /* Pad to the Ethernet minimum (60 bytes without FCS). */
    while(len < 60) us->tx[len++] = 0;
    if(us->vlan) {
        memmove(us->tx + ETH_HDR - 2 + US_TAG, us->tx + ETH_HDR - 2, len - (ETH_HDR - 2));
        wr16(us->tx + 12, ET_VLAN);
        wr16(us->tx + 14, us->vlan);
        len += US_TAG;
    }
    return us->drv.tx(us->drv.ctx, us->tx, len);
}

static void us_eth_hdr(UStack* us, const uint8_t dst[6], uint16_t ethertype) {
    memcpy(us->tx, dst, 6);
    memcpy(us->tx + 6, us->mac, 6);
    wr16(us->tx + 12, ethertype);
}

static bool us_arp_send(
    UStack* us,
    uint16_t oper,
    const uint8_t dst_mac[6],
    const uint8_t spa[4],
    const uint8_t tha[6],
    const uint8_t tpa[4]) {
    uint8_t* a = us->tx + ETH_HDR;
    us_eth_hdr(us, dst_mac, ET_ARP);
    wr16(a, 1); /* Ethernet */
    wr16(a + 2, ET_IP);
    a[4] = 6;
    a[5] = 4;
    wr16(a + 6, oper);
    memcpy(a + 8, us->mac, 6);
    memcpy(a + 14, spa, 4);
    memcpy(a + 18, tha, 6);
    memcpy(a + 24, tpa, 4);
    return us_send(us, ETH_HDR + 28);
}

/* Fill Ethernet + IPv4 header; returns pointer to the L4 area. */
static uint8_t* us_ip_hdr(
    UStack* us,
    const uint8_t dst_mac[6],
    const uint8_t src[4],
    const uint8_t dst[4],
    uint8_t proto,
    uint16_t l4_len) {
    uint8_t* ip = us->tx + ETH_HDR;
    us_eth_hdr(us, dst_mac, ET_IP);
    ip[0] = 0x45;
    ip[1] = 0;
    wr16(ip + 2, (uint16_t)(IP_HDR + l4_len));
    wr16(ip + 4, us->ip_id++);
    wr16(ip + 6, 0x4000); /* don't fragment */
    ip[8] = 64;
    ip[9] = proto;
    wr16(ip + 10, 0);
    memcpy(ip + 12, src, 4);
    memcpy(ip + 16, dst, 4);
    wr16(ip + 10, us_checksum(ip, IP_HDR, 0));
    return ip + IP_HDR;
}

static bool us_udp_send(
    UStack* us,
    const uint8_t dst_mac[6],
    const uint8_t src[4],
    const uint8_t dst[4],
    uint16_t sport,
    uint16_t dport,
    const uint8_t* payload,
    size_t len) {
    if(len > US_FRAME_MAX - ETH_HDR - IP_HDR - UDP_HDR) return false;
    uint8_t* udp = us_ip_hdr(us, dst_mac, src, dst, 17, (uint16_t)(UDP_HDR + len));
    wr16(udp, sport);
    wr16(udp + 2, dport);
    wr16(udp + 4, (uint16_t)(UDP_HDR + len));
    wr16(udp + 6, 0);
    memcpy(udp + UDP_HDR, payload, len);
    /* pseudo header */
    uint32_t sum = 17u + (uint32_t)(UDP_HDR + len);
    sum += rd16(src) + rd16(src + 2) + rd16(dst) + rd16(dst + 2);
    uint16_t cs = us_checksum(udp, UDP_HDR + len, sum);
    wr16(udp + 6, cs ? cs : 0xFFFF);
    return us_send(us, ETH_HDR + IP_HDR + UDP_HDR + len);
}

/* ---- receive ------------------------------------------------------------ */

static void us_arp_learn(UStack* us, const uint8_t ip[4], const uint8_t mac[6]) {
    if(memcmp(ip, ip_zero, 4) == 0) return;
    for(uint8_t i = 0; i < US_ARP_SLOTS; i++) {
        if(us->arp[i].valid && memcmp(us->arp[i].ip, ip, 4) == 0) {
            memcpy(us->arp[i].mac, mac, 6);
            return;
        }
    }
    UsArpEntry* e = &us->arp[us->arp_next];
    us->arp_next = (uint8_t)((us->arp_next + 1) % US_ARP_SLOTS);
    memcpy(e->ip, ip, 4);
    memcpy(e->mac, mac, 6);
    e->valid = true;
}

static bool us_arp_lookup(UStack* us, const uint8_t ip[4], uint8_t mac[6]) {
    for(uint8_t i = 0; i < US_ARP_SLOTS; i++) {
        if(us->arp[i].valid && memcmp(us->arp[i].ip, ip, 4) == 0) {
            memcpy(mac, us->arp[i].mac, 6);
            return true;
        }
    }
    return false;
}

static void us_handle_arp(UStack* us, const uint8_t* a, size_t len) {
    if(len < 28 || rd16(a) != 1 || rd16(a + 2) != ET_IP) return;
    uint16_t oper = rd16(a + 6);
    const uint8_t* sha = a + 8;
    const uint8_t* spa = a + 14;
    const uint8_t* tpa = a + 24;
    if(memcmp(sha, us->mac, 6) == 0) return; /* our own frame echoed back */

    if(us->probe.active && memcmp(spa, us->probe.ip, 4) == 0) {
        us->probe.hit = true;
        memcpy(us->probe.mac, sha, 6);
    }
    /* Only cache hosts that talk to us; otherwise a busy LAN would flush the
     * four-entry table constantly. */
    if(us->cfg.valid && memcmp(tpa, us->cfg.ip, 4) == 0) {
        us_arp_learn(us, spa, sha);
        if(oper == 1) {
            uint8_t rq_mac[6], rq_ip[4];
            memcpy(rq_mac, sha, 6);
            memcpy(rq_ip, spa, 4);
            us_arp_send(us, 2, rq_mac, us->cfg.ip, rq_mac, rq_ip);
        }
    }
}

static void us_handle_ip(UStack* us, const uint8_t* eth, size_t len) {
    const uint8_t* ip = eth + ETH_HDR;
    if(len < ETH_HDR + IP_HDR) return;
    if((ip[0] >> 4) != 4) return;
    size_t ihl = (size_t)(ip[0] & 0x0F) * 4;
    size_t total = rd16(ip + 2);
    if(ihl < IP_HDR || total < ihl || ETH_HDR + total > len) return;
    if(rd16(ip + 6) & 0x3FFF) return; /* fragment: not supported */
    const uint8_t* src = ip + 12;
    const uint8_t* dst = ip + 16;
    const uint8_t* l4 = ip + ihl;
    size_t l4_len = total - ihl;
    bool to_us = us->cfg.valid && memcmp(dst, us->cfg.ip, 4) == 0;

    if(ip[9] == 1 && l4_len >= ICMP_HDR) {
        if(l4[0] == 8 && to_us) {
            /* Echo request: answer it so the tester itself is pingable. */
            uint8_t peer_mac[6], peer_ip[4];
            memcpy(peer_mac, eth + 6, 6);
            memcpy(peer_ip, src, 4);
            if(l4_len > US_FRAME_MAX - ETH_HDR - IP_HDR) return;
            /* rx and tx buffers are distinct, so copying is safe */
            uint8_t* out = us_ip_hdr(us, peer_mac, us->cfg.ip, peer_ip, 1, (uint16_t)l4_len);
            memcpy(out, l4, l4_len);
            out[0] = 0;
            wr16(out + 2, 0);
            wr16(out + 2, us_checksum(out, l4_len, 0));
            us_send(us, ETH_HDR + IP_HDR + l4_len);
        } else if(l4[0] == 0 && us->ping.active && !us->ping.done) {
            if(rd16(l4 + 4) == us->ping.id && rd16(l4 + 6) == us->ping.seq) {
                us->ping.rx_cycles = us->drv.cycles ? us->drv.cycles(us->drv.ctx) : 0;
                us->ping.ttl = ip[8];
                us->ping.done = true;
            }
        }
    } else if(ip[9] == 17 && l4_len >= UDP_HDR) {
        if(!us->udp.active || us->udp.done) return;
        if(rd16(l4 + 2) != us->udp.port) return;
        if(!(to_us || us->udp.any_dst)) return;
        size_t ulen = rd16(l4 + 4);
        if(ulen < UDP_HDR || ulen > l4_len) return;
        size_t n = ulen - UDP_HDR;
        if(n > us->udp.max) n = us->udp.max;
        memcpy(us->udp.buf, l4 + UDP_HDR, n);
        us->udp.len = n;
        memcpy(us->udp.from, src, 4);
        us->udp.rx_cycles = us->drv.cycles ? us->drv.cycles(us->drv.ctx) : 0;
        us->udp.done = true;
    }
}

bool us_poll(UStack* us) {
    size_t len = us->drv.rx(us->drv.ctx, us->rx, sizeof(us->rx));
    if(len == 0) return false;
    if(us->drv.tap) us->drv.tap(us->drv.ctx, us->rx, len);
    if(len < ETH_HDR) return true;
    bool for_us = memcmp(us->rx, us->mac, 6) == 0 || memcmp(us->rx, mac_bcast, 6) == 0;
    if(!for_us) return true;
    uint8_t* f = us->rx;
    uint16_t vid = 0; /* a tag with VLAN 0 carries only a priority */
    if(rd16(f + 12) == ET_VLAN) {
        if(len < ETH_HDR + US_TAG) return true;
        vid = rd16(f + 14) & 0x0FFFu;
        memmove(f + US_TAG, f, 12);
        f += US_TAG;
        len -= US_TAG;
    }
    if(vid != us->vlan) return true;
    uint16_t et = rd16(f + 12);
    if(et == ET_ARP)
        us_handle_arp(us, f + ETH_HDR, len - ETH_HDR);
    else if(et == ET_IP)
        us_handle_ip(us, f, len);
    return true;
}

/* Poll until *flag becomes true. Busy-polls for the first `busy_ms` so that
 * round trip measurements are not quantised by the scheduler tick. */
static UsStatus us_wait(UStack* us, const bool* flag, uint32_t timeout_ms, uint32_t busy_ms) {
    uint32_t t0 = us->drv.now_ms(us->drv.ctx);
    for(;;) {
        if(*flag) return UsOk;
        if(us_stop(us)) return UsStopped;
        uint32_t elapsed = us->drv.now_ms(us->drv.ctx) - t0;
        if(elapsed >= timeout_ms) return UsTimeout;
        if(!us_poll(us) && elapsed >= busy_ms && us->drv.idle) us->drv.idle(us->drv.ctx, 1);
    }
}

/* ---- ARP ---------------------------------------------------------------- */

static UsStatus us_resolve(UStack* us, const uint8_t dst[4], uint8_t mac[6]) {
    if(memcmp(dst, ip_bcast, 4) == 0) {
        memcpy(mac, mac_bcast, 6);
        return UsOk;
    }
    /* Next hop: direct if on-link, else the gateway. */
    uint8_t hop[4];
    bool onlink = true;
    for(int i = 0; i < 4; i++)
        if((dst[i] & us->cfg.mask[i]) != (us->cfg.ip[i] & us->cfg.mask[i])) onlink = false;
    if(onlink || memcmp(us->cfg.gw, ip_zero, 4) == 0)
        memcpy(hop, dst, 4);
    else
        memcpy(hop, us->cfg.gw, 4);

    if(us_arp_lookup(us, hop, mac)) return UsOk;
    for(int attempt = 0; attempt < 3; attempt++) {
        if(!us_arp_send(us, 1, mac_bcast, us->cfg.ip, mac_zero, hop)) return UsTxFail;
        uint32_t t0 = us->drv.now_ms(us->drv.ctx);
        while(us->drv.now_ms(us->drv.ctx) - t0 < 400) {
            if(us_stop(us)) return UsStopped;
            if(!us_poll(us) && us->drv.idle) us->drv.idle(us->drv.ctx, 1);
            if(us_arp_lookup(us, hop, mac)) return UsOk;
        }
    }
    return UsNoRoute;
}

bool us_ip_in_use(UStack* us, const uint8_t ip[4], uint8_t mac_out[6], uint32_t timeout_ms) {
    us->probe.active = true;
    us->probe.hit = false;
    memcpy(us->probe.ip, ip, 4);
    /* RFC 5227 probe: sender address 0.0.0.0 so nobody's cache is polluted. */
    us_arp_send(us, 1, mac_bcast, ip_zero, mac_zero, ip);
    us_wait(us, &us->probe.hit, timeout_ms, 0);
    us->probe.active = false;
    if(us->probe.hit && mac_out) memcpy(mac_out, us->probe.mac, 6);
    return us->probe.hit;
}

/* ---- ICMP --------------------------------------------------------------- */

UsStatus us_ping(
    UStack* us,
    const uint8_t dst[4],
    uint16_t seq,
    uint16_t payload_len,
    uint32_t timeout_ms,
    uint32_t* rtt_us,
    uint8_t* ttl) {
    if(!us->cfg.valid) return UsNoConfig;
    if(payload_len > 1472) payload_len = 1472;
    uint8_t mac[6];
    UsStatus st = us_resolve(us, dst, mac);
    if(st != UsOk) return st;

    uint16_t l4_len = (uint16_t)(ICMP_HDR + payload_len);
    uint8_t* icmp = us_ip_hdr(us, mac, us->cfg.ip, dst, 1, l4_len);
    us->ping.id = (uint16_t)us_rand(us);
    us->ping.seq = seq;
    us->ping.done = false;
    us->ping.active = true;
    icmp[0] = 8;
    icmp[1] = 0;
    wr16(icmp + 2, 0);
    wr16(icmp + 4, us->ping.id);
    wr16(icmp + 6, seq);
    for(uint16_t i = 0; i < payload_len; i++) icmp[ICMP_HDR + i] = (uint8_t)('a' + (i % 23));
    wr16(icmp + 2, us_checksum(icmp, l4_len, 0));

    uint32_t c0 = us->drv.cycles ? us->drv.cycles(us->drv.ctx) : 0;
    if(!us_send(us, ETH_HDR + IP_HDR + l4_len)) {
        us->ping.active = false;
        return UsTxFail;
    }
    st = us_wait(us, &us->ping.done, timeout_ms, 20);
    us->ping.active = false;
    if(st == UsOk) {
        if(rtt_us)
            *rtt_us = us->drv.cycles_per_us ? (us->ping.rx_cycles - c0) / us->drv.cycles_per_us :
                                              0;
        if(ttl) *ttl = us->ping.ttl;
    }
    return st;
}

/* ---- UDP request/response ---------------------------------------------- */

UsStatus us_udp_exchange(
    UStack* us,
    const uint8_t dst[4],
    uint16_t dport,
    const uint8_t* req,
    size_t req_len,
    uint8_t* resp,
    size_t resp_max,
    size_t* resp_len,
    uint32_t timeout_ms) {
    if(!us->cfg.valid) return UsNoConfig;
    uint8_t mac[6];
    UsStatus st = us_resolve(us, dst, mac);
    if(st != UsOk) return st;

    uint16_t sport = (uint16_t)(49152u + (us_rand(us) % 16000u));
    us->udp.port = sport;
    us->udp.buf = resp;
    us->udp.max = resp_max;
    us->udp.len = 0;
    us->udp.any_dst = false;
    us->udp.done = false;
    us->udp.active = true;
    us->udp.tx_cycles = us->drv.cycles ? us->drv.cycles(us->drv.ctx) : 0;
    if(!us_udp_send(us, mac, us->cfg.ip, dst, sport, dport, req, req_len)) {
        us->udp.active = false;
        return UsTxFail;
    }
    st = us_wait(us, &us->udp.done, timeout_ms, 20);
    us->udp.active = false;
    if(st == UsOk && resp_len) *resp_len = us->udp.len;
    return st;
}

/* ---- DHCP --------------------------------------------------------------- */

#define DHCP_FIXED 236
static const uint8_t dhcp_magic[4] = {0x63, 0x82, 0x53, 0x63};

size_t us_dhcp_build(
    uint8_t* b,
    size_t max,
    uint8_t msg_type,
    uint32_t xid,
    const uint8_t mac[6],
    const uint8_t* req_ip,
    const uint8_t* server_ip) {
    if(max < 300) return 0;
    memset(b, 0, 300);
    b[0] = 1; /* BOOTREQUEST */
    b[1] = 1; /* Ethernet */
    b[2] = 6;
    wr32(b + 4, xid);
    wr16(b + 10, 0x8000); /* ask for a broadcast reply: we have no address yet */
    memcpy(b + 28, mac, 6);
    memcpy(b + DHCP_FIXED, dhcp_magic, 4);
    uint8_t* o = b + DHCP_FIXED + 4;
    *o++ = 53;
    *o++ = 1;
    *o++ = msg_type;
    *o++ = 61; /* client identifier */
    *o++ = 7;
    *o++ = 1;
    memcpy(o, mac, 6);
    o += 6;
    *o++ = 12; /* host name */
    *o++ = 4;
    memcpy(o, "Nuts", 4);
    o += 4;
    if(req_ip) {
        *o++ = 50;
        *o++ = 4;
        memcpy(o, req_ip, 4);
        o += 4;
    }
    if(server_ip) {
        *o++ = 54;
        *o++ = 4;
        memcpy(o, server_ip, 4);
        o += 4;
    }
    *o++ = 55; /* parameter request list */
    *o++ = 5;
    *o++ = 1; /* subnet mask */
    *o++ = 3; /* router */
    *o++ = 6; /* DNS */
    *o++ = 15; /* domain */
    *o++ = 51; /* lease time */
    *o++ = 255;
    size_t len = (size_t)(o - b);
    return len < 300 ? 300 : len;
}

bool us_dhcp_parse(
    const uint8_t* m,
    size_t len,
    uint32_t xid,
    const uint8_t mac[6],
    UsDhcpReply* out) {
    memset(out, 0, sizeof(*out));
    if(len < DHCP_FIXED + 4) return false;
    if(m[0] != 2 || rd32(m + 4) != xid) return false;
    if(memcmp(m + 28, mac, 6) != 0) return false;
    if(memcmp(m + DHCP_FIXED, dhcp_magic, 4) != 0) return false;
    memcpy(out->yiaddr, m + 16, 4);
    size_t off = DHCP_FIXED + 4;
    while(off < len) {
        uint8_t code = m[off++];
        if(code == 0) continue;
        if(code == 255) break;
        if(off >= len) break;
        uint8_t ol = m[off++];
        if(off + ol > len) break;
        const uint8_t* v = m + off;
        switch(code) {
        case 1:
            if(ol >= 4) memcpy(out->mask, v, 4);
            break;
        case 3:
            if(ol >= 4) memcpy(out->router, v, 4);
            break;
        case 6:
            if(ol >= 4) memcpy(out->dns[0], v, 4);
            if(ol >= 8) memcpy(out->dns[1], v + 4, 4);
            break;
        case 15: {
            size_t n = ol < sizeof(out->domain) - 1 ? ol : sizeof(out->domain) - 1;
            for(size_t i = 0; i < n; i++) out->domain[i] = (v[i] >= 0x20 && v[i] < 0x7F) ? (char)v[i] : '.';
            if(n && out->domain[n - 1] == '.') n--; /* the root's dot, or a NUL the server counted */
            out->domain[n] = 0;
            break;
        }
        case 51:
            if(ol >= 4) out->lease_s = rd32(v);
            break;
        case 53:
            if(ol >= 1) out->type = v[0];
            break;
        case 54:
            if(ol >= 4) memcpy(out->server, v, 4);
            break;
        default:
            break;
        }
        off += ol;
    }
    return out->type != 0;
}

/* Send a DHCP message and wait for a reply of one of two types. */
static UsStatus us_dhcp_round(
    UStack* us,
    uint8_t msg_type,
    uint32_t xid,
    const uint8_t* req_ip,
    const uint8_t* server_ip,
    uint8_t want_a,
    uint8_t want_b,
    UsDhcpReply* reply,
    uint32_t timeout_ms) {
    static const uint32_t backoff[] = {1500, 3000, 6000};
    uint32_t t0 = us->drv.now_ms(us->drv.ctx);
    uint8_t resp[576];

    for(unsigned attempt = 0;; attempt++) {
        uint8_t msg[300];
        size_t n = us_dhcp_build(msg, sizeof(msg), msg_type, xid, us->mac, req_ip, server_ip);
        us->udp.port = 68;
        us->udp.buf = resp;
        us->udp.max = sizeof(resp);
        us->udp.any_dst = true;
        us->udp.done = false;
        us->udp.active = true;
        if(!us_udp_send(us, mac_bcast, ip_zero, ip_bcast, 68, 67, msg, n)) {
            us->udp.active = false;
            return UsTxFail;
        }
        uint32_t wait = backoff[attempt < 3 ? attempt : 2];
        uint32_t round_start = us->drv.now_ms(us->drv.ctx);
        for(;;) {
            uint32_t now = us->drv.now_ms(us->drv.ctx);
            if(now - t0 >= timeout_ms) {
                us->udp.active = false;
                return UsTimeout;
            }
            if(now - round_start >= wait) break; /* retransmit */
            uint32_t left = wait - (now - round_start);
            UsStatus st = us_wait(us, &us->udp.done, left, 0);
            if(st == UsStopped) {
                us->udp.active = false;
                return st;
            }
            if(st != UsOk) continue;
            if(us_dhcp_parse(resp, us->udp.len, xid, us->mac, reply) &&
               (reply->type == want_a || reply->type == want_b)) {
                us->udp.active = false;
                return UsOk;
            }
            us->udp.done = false; /* somebody else's packet: keep listening */
        }
    }
}

UsStatus us_dhcp(UStack* us, uint32_t timeout_ms) {
    uint32_t xid = us_rand(us);
    UsDhcpReply offer, ack;

    us->cfg.valid = false;
    memset(us->arp, 0, sizeof(us->arp));

    UsStatus st =
        us_dhcp_round(us, DHCP_DISCOVER, xid, NULL, NULL, DHCP_OFFER, DHCP_OFFER, &offer, timeout_ms);
    if(st != UsOk) return st;
    st = us_dhcp_round(
        us, DHCP_REQUEST, xid, offer.yiaddr, offer.server, DHCP_ACK, DHCP_NAK, &ack, timeout_ms);
    if(st != UsOk) return st;
    if(ack.type == DHCP_NAK) return UsNak;

    memset(&us->cfg, 0, sizeof(us->cfg));
    memcpy(us->cfg.ip, ack.yiaddr, 4);
    memcpy(us->cfg.mask, ack.mask, 4);
    memcpy(us->cfg.gw, ack.router, 4);
    memcpy(us->cfg.dns, ack.dns, sizeof(us->cfg.dns));
    memcpy(us->cfg.server, ack.server, 4);
    us->cfg.lease_s = ack.lease_s;
    memcpy(us->cfg.domain, ack.domain, sizeof(us->cfg.domain));
    us->cfg.valid = true;
    us->cfg.from_dhcp = true;
    return UsOk;
}

/* ---- DNS ---------------------------------------------------------------- */

size_t us_dns_build(uint8_t* b, size_t max, uint16_t id, const char* name, uint16_t qtype) {
    size_t nlen = strlen(name);
    if(max < 12 + nlen + 2 + 4) return 0;
    memset(b, 0, 12);
    wr16(b, id);
    wr16(b + 2, 0x0100); /* recursion desired */
    wr16(b + 4, 1);
    size_t off = 12;
    const char* p = name;
    while(*p) {
        const char* dot = strchr(p, '.');
        size_t ll = dot ? (size_t)(dot - p) : strlen(p);
        if(ll == 0 || ll > 63) return 0;
        b[off++] = (uint8_t)ll;
        memcpy(b + off, p, ll);
        off += ll;
        p += ll;
        if(*p == '.') p++;
    }
    b[off++] = 0;
    wr16(b + off, qtype);
    wr16(b + off + 2, 1); /* IN */
    return off + 4;
}

static bool dns_skip_name(const uint8_t* m, size_t len, size_t* off) {
    size_t o = *off;
    while(o < len) {
        uint8_t l = m[o];
        if((l & 0xC0) == 0xC0) {
            o += 2;
            *off = o;
            return o <= len;
        }
        if(l == 0) {
            *off = o + 1;
            return true;
        }
        o += 1u + l;
    }
    return false;
}

static bool parse_dotted_quad(const uint8_t* s, size_t len, uint8_t ip[4]) {
    unsigned part = 0, val = 0, digits = 0;
    for(size_t i = 0; i <= len; i++) {
        if(i < len && s[i] >= '0' && s[i] <= '9') {
            val = val * 10 + (unsigned)(s[i] - '0');
            if(++digits > 3 || val > 255) return false;
        } else if(i == len || s[i] == '.') {
            if(digits == 0 || part > 3) return false;
            ip[part++] = (uint8_t)val;
            val = 0;
            digits = 0;
        } else {
            return false;
        }
    }
    return part == 4;
}

bool us_dns_parse(const uint8_t* m, size_t len, uint16_t id, uint16_t qtype, uint8_t ip_out[4]) {
    if(len < 12 || rd16(m) != id) return false;
    uint16_t flags = rd16(m + 2);
    if(!(flags & 0x8000) || (flags & 0x000F)) return false;
    uint16_t qd = rd16(m + 4), an = rd16(m + 6);
    size_t off = 12;
    for(uint16_t i = 0; i < qd; i++) {
        if(!dns_skip_name(m, len, &off)) return false;
        off += 4;
    }
    for(uint16_t i = 0; i < an; i++) {
        if(!dns_skip_name(m, len, &off)) return false;
        if(off + 10 > len) return false;
        uint16_t type = rd16(m + off);
        uint16_t rdlen = rd16(m + off + 8);
        off += 10;
        if(off + rdlen > len) return false;
        if(type == qtype) {
            if(type == 1 && rdlen == 4) {
                memcpy(ip_out, m + off, 4);
                return true;
            }
            if(type == 16 && rdlen >= 1) {
                uint8_t tl = m[off];
                if(tl <= rdlen - 1 && parse_dotted_quad(m + off + 1, tl, ip_out)) return true;
            }
        }
        off += rdlen;
    }
    return false;
}

UsStatus us_dns_query(
    UStack* us,
    const uint8_t server[4],
    const char* name,
    bool txt,
    uint8_t ip_out[4],
    uint32_t timeout_ms) {
    uint8_t q[96], r[300];
    uint16_t qtype = txt ? 16 : 1;
    UsStatus st = UsTimeout;
    for(int attempt = 0; attempt < 2; attempt++) {
        uint16_t id = (uint16_t)us_rand(us);
        size_t qn = us_dns_build(q, sizeof(q), id, name, qtype);
        if(!qn) return UsBadReply;
        size_t rn = 0;
        st = us_udp_exchange(us, server, 53, q, qn, r, sizeof(r), &rn, timeout_ms);
        if(st == UsOk) return us_dns_parse(r, rn, id, qtype, ip_out) ? UsOk : UsBadReply;
        if(st != UsTimeout) return st;
    }
    return st;
}

UsStatus us_dns_check(
    UStack* us,
    const uint8_t server[4],
    const char* name,
    uint8_t ip_out[4],
    uint8_t* rcode,
    uint32_t* rtt_us,
    uint32_t timeout_ms) {
    uint8_t q[96], r[300];
    UsStatus st = UsTimeout;
    for(int attempt = 0; attempt < 2 && st == UsTimeout; attempt++) {
        uint16_t id = (uint16_t)us_rand(us);
        size_t rn = 0, qn = us_dns_build(q, sizeof(q), id, name, 1);
        if(!qn) return UsBadReply;
        st = us_udp_exchange(us, server, 53, q, qn, r, sizeof(r), &rn, timeout_ms);
        if(st != UsOk) continue;
        if(rn < 12 || rd16(r) != id || !(r[2] & 0x80)) return UsBadReply;
        *rcode = r[3] & 0x0Fu;
        *rtt_us = us->drv.cycles_per_us ? (us->udp.rx_cycles - us->udp.tx_cycles) / us->drv.cycles_per_us : 0;
        if(!*rcode && !us_dns_parse(r, rn, id, 1, ip_out)) *rcode = 3; /* a name without an address */
    }
    return st;
}

/* ---- STUN --------------------------------------------------------------- */

#define STUN_MAGIC 0x2112A442u

size_t us_stun_build(uint8_t* b, const uint8_t txn[12]) {
    wr16(b, 0x0001); /* Binding Request */
    wr16(b + 2, 0);
    wr32(b + 4, STUN_MAGIC);
    memcpy(b + 8, txn, 12);
    return 20;
}

bool us_stun_parse(const uint8_t* m, size_t len, const uint8_t txn[12], uint8_t ip_out[4]) {
    if(len < 20 || rd16(m) != 0x0101) return false;
    if(memcmp(m + 8, txn, 12) != 0) return false;
    size_t end = 20 + (size_t)rd16(m + 2);
    if(end > len) end = len;
    size_t off = 20;
    bool found = false;
    while(off + 4 <= end) {
        uint16_t type = rd16(m + off);
        uint16_t al = rd16(m + off + 2);
        const uint8_t* v = m + off + 4;
        if(off + 4 + al > end) break;
        if(al >= 8 && v[1] == 0x01) {
            if(type == 0x0020) { /* XOR-MAPPED-ADDRESS */
                wr32(ip_out, rd32(v + 4) ^ STUN_MAGIC);
                return true;
            }
            if(type == 0x0001) { /* MAPPED-ADDRESS (RFC 3489 servers) */
                memcpy(ip_out, v + 4, 4);
                found = true;
            }
        }
        off += 4u + ((al + 3u) & ~3u);
    }
    return found;
}

/* ---- external address --------------------------------------------------- */

static bool ip_is_public(const uint8_t ip[4]) {
    if(ip[0] == 0 || ip[0] == 10 || ip[0] == 127 || ip[0] >= 224) return false;
    if(ip[0] == 192 && ip[1] == 168) return false;
    if(ip[0] == 172 && (ip[1] & 0xF0) == 16) return false;
    if(ip[0] == 169 && ip[1] == 254) return false;
    return true;
}

UsStatus us_external_ip(UStack* us, uint8_t ip_out[4], const char** how) {
    static const uint8_t opendns[4] = {208, 67, 222, 222};
    static const uint8_t google_ns1[4] = {216, 239, 32, 10};
    UsStatus st;

    /* 1. OpenDNS answers "myip.opendns.com" with the address the query came from. */
    st = us_dns_query(us, opendns, "myip.opendns.com", false, ip_out, 1500);
    if(st == UsOk && ip_is_public(ip_out)) {
        if(how) *how = "OpenDNS";
        return UsOk;
    }
    if(st == UsStopped || st == UsNoConfig || st == UsNoRoute) return st;

    /* 2. Google's authoritative server does the same with a TXT record. */
    st = us_dns_query(us, google_ns1, "o-o.myaddr.l.google.com", true, ip_out, 1500);
    if(st == UsOk && ip_is_public(ip_out)) {
        if(how) *how = "Google DNS";
        return UsOk;
    }
    if(st == UsStopped) return st;

    /* 3. Outbound DNS is filtered: fall back to STUN via the local resolver. */
    uint8_t stun_ip[4];
    st = us_dns_query(us, us->cfg.dns[0], "stun.l.google.com", false, stun_ip, 2000);
    if(st != UsOk) return st;
    uint8_t txn[12], req[20], resp[128];
    for(int i = 0; i < 12; i++) txn[i] = (uint8_t)us_rand(us);
    size_t rn = 0;
    us_stun_build(req, txn);
    for(int attempt = 0; attempt < 2; attempt++) {
        st = us_udp_exchange(us, stun_ip, 19302, req, 20, resp, sizeof(resp), &rn, 1500);
        if(st != UsTimeout) break;
    }
    if(st != UsOk) return st;
    if(!us_stun_parse(resp, rn, txn, ip_out)) return UsBadReply;
    if(how) *how = "STUN";
    return UsOk;
}
