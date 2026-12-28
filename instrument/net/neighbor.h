/**
 * LLDP and CDP frame parsers (hardware independent, unit-tested on the host).
 *
 * Both protocols answer the same question for a field tech: "which switch and
 * which port am I plugged into, and on what VLAN?".
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NeighborProtoNone = 0,
    NeighborProtoLldp,
    NeighborProtoCdp,
} NeighborProto;

typedef struct {
    NeighborProto proto;
    bool both; /* an LLDP record completed with what CDP said */
    uint8_t src_mac[6];
    char sys_name[40]; /* LLDP System Name / CDP Device ID */
    char port_id[40]; /* LLDP Port ID / CDP Port ID */
    char port_desc[40]; /* LLDP Port Description */
    char chassis[24]; /* LLDP Chassis ID */
    char platform[48]; /* CDP Platform / LLDP System Description (first line) */
    char software[48]; /* CDP Software Version (first line) */
    char vlan_name[20]; /* LLDP 802.1 VLAN name */
    uint8_t mgmt_ip[4];
    bool has_mgmt_ip;
    uint16_t vlan; /* LLDP PVID / CDP native VLAN, 0 = not announced */
    uint16_t voice_vlan; /* LLDP-MED network policy / CDP VoIP VLAN, 0 = none */
    uint16_t ttl;
    /* 802.3 MAC/PHY TLV */
    bool has_macphy;
    bool autoneg_enabled;
    uint16_t pmd_adv; /* PMD auto-negotiation advertised capability (raw) */
    uint16_t mau_type; /* operational MAU type */
    int8_t duplex; /* CDP: 1 full, 0 half, -1 unknown */
    /* Power via MDI */
    bool has_poe;
    bool poe_pse; /* port is a PSE */
    bool poe_enabled;
    uint8_t poe_class; /* 0-4, 0xFF unknown */
    uint8_t poe_type; /* 802.3at power type 1/2, 3/4 for bt, 0 unknown */
    uint16_t poe_allocated_dw; /* PSE allocated power, 0.1 W */
    uint32_t poe_available_mw; /* CDP power available */
} Neighbor;

/** Classify and parse a raw Ethernet frame (starting at the destination MAC).
 * @return true if the frame was LLDP or CDP and `out` has been filled */
bool neighbor_parse_frame(const uint8_t* frame, size_t len, Neighbor* out);

bool neighbor_parse_lldp(const uint8_t* pdu, size_t len, Neighbor* out);
bool neighbor_parse_cdp(const uint8_t* pdu, size_t len, Neighbor* out);

/** Complete an LLDP record with a CDP one from the same port: a switch that speaks both names
 * its model only in CDP. */
void neighbor_merge(Neighbor* lldp, const Neighbor* cdp);
/** "LLDP", "CDP" or "LLDP + CDP". */
const char* neighbor_proto_name(const Neighbor* n);

/** Spanning tree, the standard kind or Cisco's per-VLAN one: the BPDU in an LLC frame's
 * payload (what follows the length field), or NULL. */
const uint8_t* stp_bpdu(const uint8_t* llc, size_t len);

typedef enum {
    PortFrameNone, /* says nothing: the port sends it before it passes traffic, too */
    PortFrameStp, /* spanning tree runs on this port */
    PortFrameOpen, /* the port passes traffic */
} PortFrame;
/** What a received frame says about the switch port. A port with spanning tree passes no
 * traffic for up to 30 s after its link comes up. */
PortFrame port_frame(const uint8_t* frame, size_t len, uint16_t vlan); /* the tag we use, or 0 */

/** A frame by which a switch port asks for an 802.1X login, or says how one went. */
bool port_login_frame(const uint8_t* frame, size_t len);
/** Our request to the port to ask now, not at its next turn (EAPOL-Start); its length. */
size_t port_login_ask(uint8_t frame[60], const uint8_t mac[6]);

/** Speed name for an operational MAU type ("1000BASE-T FD"), NULL if unknown. */
const char* neighbor_mau_str(uint16_t mau_type);

#ifdef __cplusplus
}
#endif
