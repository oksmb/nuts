/**
 * Micro IPv4 stack for the tester: ARP, ICMP echo, UDP, DHCP client, DNS and
 * STUN - just enough to answer "does this drop give me an address, can I
 * reach the gateway/Internet, and what is my public IP".
 *
 * It talks raw Ethernet frames through a tiny driver interface, so it does
 * not care which MAC is underneath (W5500 in MACRAW mode today) and can be
 * unit-tested on the host against a simulated network.
 *
 * Everything is synchronous and polled from one worker thread. No TCP, no
 * IPv6, no fragmentation: not needed for the job.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define US_FRAME_MAX 1514 /* and US_TAG more with a VLAN tag */
#define US_TAG       4

typedef struct {
    /** Send one Ethernet frame (no FCS). */
    bool (*tx)(void* ctx, const uint8_t* frame, size_t len);
    /** Receive one frame if available. Returns its length or 0. */
    size_t (*rx)(void* ctx, uint8_t* buf, size_t max);
    /** Millisecond clock (may wrap). */
    uint32_t (*now_ms)(void* ctx);
    /** Free running cycle counter and its rate, for sub-ms round trip times. */
    uint32_t (*cycles)(void* ctx);
    uint32_t cycles_per_us;
    /** Give up the CPU for about `ms` milliseconds. */
    void (*idle)(void* ctx, uint32_t ms);
    /** Abort request from the UI. Optional. */
    bool (*should_stop)(void* ctx);
    /** Sees every received frame (LLDP capture, sniffer). Optional. */
    void (*tap)(void* ctx, const uint8_t* frame, size_t len);
    void* ctx;
} UsDriver;

typedef struct {
    bool valid;
    bool from_dhcp;
    uint8_t ip[4];
    uint8_t mask[4];
    uint8_t gw[4];
    uint8_t dns[2][4];
    /* DHCP details */
    uint8_t server[4];
    uint32_t lease_s;
    char domain[32];
} UsIpConfig;

typedef enum {
    UsOk = 0,
    UsTimeout,
    UsNoRoute, /* ARP for the next hop failed */
    UsStopped, /* aborted by the user */
    UsNak, /* DHCP server refused */
    UsBadReply,
    UsNoConfig, /* no IP configuration yet */
    UsTxFail,
} UsStatus;

typedef struct {
    uint8_t ip[4];
    uint8_t mac[6];
    bool valid;
} UsArpEntry;

#define US_ARP_SLOTS 4

typedef struct {
    UsDriver drv;
    uint8_t mac[6];
    uint16_t vlan; /* us_set_vlan() */
    UsIpConfig cfg;
    UsArpEntry arp[US_ARP_SLOTS];
    uint8_t arp_next;
    uint16_t ip_id;
    uint32_t rng;

    /* one pending ICMP echo */
    struct {
        bool active, done;
        uint16_t id, seq;
        uint8_t ttl;
        uint32_t rx_cycles;
    } ping;
    /* one pending UDP receive */
    struct {
        bool active, done, any_dst;
        uint16_t port;
        uint8_t* buf;
        size_t max, len;
        uint8_t from[4];
        uint32_t tx_cycles, rx_cycles;
    } udp;
    /* one pending ARP probe (address conflict detection) */
    struct {
        bool active, hit;
        uint8_t ip[4];
        uint8_t mac[6];
    } probe;

    uint8_t tx[US_FRAME_MAX + US_TAG];
    uint8_t rx[US_FRAME_MAX + US_TAG];
} UStack;

void us_init(UStack* us, const UsDriver* drv, const uint8_t mac[6], uint32_t seed);

/** Tag everything with this VLAN and hear only that one; 0: untagged. What was learnt in
 * another VLAN is forgotten. */
void us_set_vlan(UStack* us, uint16_t vid);

/** Receive and handle at most one frame. Returns true if one was handled. */
bool us_poll(UStack* us);

/** Apply a static configuration. */
void us_set_static(
    UStack* us,
    const uint8_t ip[4],
    const uint8_t mask[4],
    const uint8_t gw[4],
    const uint8_t dns[4]);

/** Run DHCP (DISCOVER/OFFER/REQUEST/ACK). On success us->cfg is valid. */
UsStatus us_dhcp(UStack* us, uint32_t timeout_ms);

/** Is somebody else already using `ip`? If so their MAC is copied out. */
bool us_ip_in_use(UStack* us, const uint8_t ip[4], uint8_t mac_out[6], uint32_t timeout_ms);

/** One ICMP echo. rtt_us and ttl are filled on success. */
UsStatus us_ping(
    UStack* us,
    const uint8_t dst[4],
    uint16_t seq,
    uint16_t payload_len,
    uint32_t timeout_ms,
    uint32_t* rtt_us,
    uint8_t* ttl);

/** Send a UDP datagram and wait for an answer on the source port. */
UsStatus us_udp_exchange(
    UStack* us,
    const uint8_t dst[4],
    uint16_t dport,
    const uint8_t* req,
    size_t req_len,
    uint8_t* resp,
    size_t resp_max,
    size_t* resp_len,
    uint32_t timeout_ms);

/** Resolve an A record (or a TXT record holding a dotted quad). */
UsStatus us_dns_query(
    UStack* us,
    const uint8_t server[4],
    const char* name,
    bool txt,
    uint8_t ip_out[4],
    uint32_t timeout_ms);

/** Ask one server for a name's address and time it. UsOk: it answered; rcode says what (0:
 * the address is in ip_out, 3: no such name, others: it can not or will not say). */
UsStatus us_dns_check(
    UStack* us,
    const uint8_t server[4],
    const char* name,
    uint8_t ip_out[4],
    uint8_t* rcode,
    uint32_t* rtt_us,
    uint32_t timeout_ms);

/** Find the public (post-NAT) address. `how` receives a short method name. */
UsStatus us_external_ip(UStack* us, uint8_t ip_out[4], const char** how);

const char* us_status_str(UsStatus s);

/* ---- wire format helpers, exposed for unit tests ------------------------ */

uint16_t us_checksum(const uint8_t* data, size_t len, uint32_t sum);
size_t us_dns_build(uint8_t* buf, size_t max, uint16_t id, const char* name, uint16_t qtype);
bool us_dns_parse(const uint8_t* msg, size_t len, uint16_t id, uint16_t qtype, uint8_t ip_out[4]);
size_t us_stun_build(uint8_t* buf, const uint8_t txn[12]);
bool us_stun_parse(const uint8_t* msg, size_t len, const uint8_t txn[12], uint8_t ip_out[4]);

typedef struct {
    uint8_t type; /* DHCP message type, 0 if none */
    uint8_t yiaddr[4];
    uint8_t mask[4];
    uint8_t router[4];
    uint8_t dns[2][4];
    uint8_t server[4];
    uint32_t lease_s;
    char domain[32];
} UsDhcpReply;

size_t us_dhcp_build(
    uint8_t* buf,
    size_t max,
    uint8_t msg_type,
    uint32_t xid,
    const uint8_t mac[6],
    const uint8_t* req_ip,
    const uint8_t* server_ip);
bool us_dhcp_parse(
    const uint8_t* msg,
    size_t len,
    uint32_t xid,
    const uint8_t mac[6],
    UsDhcpReply* out);

#ifdef __cplusplus
}
#endif
