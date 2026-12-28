#include "neighbor.h"

#include <stdio.h>
#include <string.h>

static uint16_t rd16(const uint8_t* p) {
    return (uint16_t)((p[0] << 8) | p[1]);
}

/* Copy printable text, stop at the first line break, always terminate. */
static void copy_text(char* dst, size_t dst_size, const uint8_t* src, size_t len) {
    size_t n = 0;
    for(size_t i = 0; i < len && n + 1 < dst_size; i++) {
        uint8_t c = src[i];
        if(c == '\r' || c == '\n' || c == 0) break;
        dst[n++] = (c >= 0x20 && c < 0x7F) ? (char)c : '.';
    }
    dst[n] = 0;
}

static void copy_mac(char* dst, size_t dst_size, const uint8_t* mac) {
    snprintf(
        dst,
        dst_size,
        "%02X:%02X:%02X:%02X:%02X:%02X",
        mac[0],
        mac[1],
        mac[2],
        mac[3],
        mac[4],
        mac[5]);
}

/* LLDP chassis/port IDs carry a subtype byte that says how to print them. */
static void copy_lldp_id(char* dst, size_t dst_size, const uint8_t* v, size_t len, bool port) {
    if(len < 2) {
        dst[0] = 0;
        return;
    }
    uint8_t subtype = v[0];
    const uint8_t* id = v + 1;
    size_t id_len = len - 1;
    bool is_mac = port ? (subtype == 3) : (subtype == 4);
    bool is_net = port ? (subtype == 4) : (subtype == 5);
    if(is_mac && id_len == 6) {
        copy_mac(dst, dst_size, id);
    } else if(is_net && id_len == 5 && id[0] == 1) {
        snprintf(dst, dst_size, "%u.%u.%u.%u", id[1], id[2], id[3], id[4]);
    } else {
        copy_text(dst, dst_size, id, id_len);
    }
}

const char* neighbor_mau_str(uint16_t mau) {
    switch(mau) {
    case 10:
        return "10BASE-T HD";
    case 11:
        return "10BASE-T FD";
    case 15:
        return "100BASE-TX HD";
    case 16:
        return "100BASE-TX FD";
    case 29:
        return "1000BASE-T HD";
    case 30:
        return "1000BASE-T FD";
    case 54:
        return "10GBASE-T";
    default:
        return NULL;
    }
}

bool neighbor_parse_lldp(const uint8_t* p, size_t len, Neighbor* out) {
    size_t off = 0;
    bool got_chassis = false, got_port = false;
    uint16_t name_vid = 0;
    out->proto = NeighborProtoLldp;
    out->duplex = -1;
    out->poe_class = 0xFF;

    while(off + 2 <= len) {
        uint16_t hdr = rd16(p + off);
        uint8_t type = (uint8_t)(hdr >> 9);
        uint16_t tl = hdr & 0x1FF;
        off += 2;
        if(off + tl > len) break;
        const uint8_t* v = p + off;
        off += tl;

        switch(type) {
        case 0: /* End of LLDPDU */
            off = len;
            break;
        case 1:
            copy_lldp_id(out->chassis, sizeof(out->chassis), v, tl, false);
            got_chassis = true;
            break;
        case 2:
            copy_lldp_id(out->port_id, sizeof(out->port_id), v, tl, true);
            got_port = true;
            break;
        case 3:
            if(tl >= 2) out->ttl = rd16(v);
            break;
        case 4:
            copy_text(out->port_desc, sizeof(out->port_desc), v, tl);
            break;
        case 5:
            copy_text(out->sys_name, sizeof(out->sys_name), v, tl);
            break;
        case 6:
            copy_text(out->platform, sizeof(out->platform), v, tl);
            break;
        case 8: /* Management address: len, subtype, address... */
            if(tl >= 6 && v[0] == 5 && v[1] == 1 && !out->has_mgmt_ip) {
                memcpy(out->mgmt_ip, v + 2, 4);
                out->has_mgmt_ip = true;
            }
            break;
        case 127: { /* Organizationally specific */
            if(tl < 4) break;
            uint32_t oui = ((uint32_t)v[0] << 16) | ((uint32_t)v[1] << 8) | v[2];
            uint8_t sub = v[3];
            const uint8_t* d = v + 4;
            uint16_t dl = (uint16_t)(tl - 4);
            if(oui == 0x0080C2) { /* IEEE 802.1 */
                if(sub == 1 && dl >= 2) {
                    out->vlan = rd16(d);
                } else if(sub == 3 && dl >= 3) {
                    uint8_t nl = d[2];
                    if(nl > dl - 3) nl = (uint8_t)(dl - 3);
                    /* the port VLAN's name; until that VLAN is known, the first one */
                    if(rd16(d) == out->vlan || (!out->vlan && !name_vid)) {
                        copy_text(out->vlan_name, sizeof(out->vlan_name), d + 3, nl);
                        name_vid = rd16(d);
                    }
                }
            } else if(oui == 0x00120F) { /* IEEE 802.3 */
                if(sub == 1 && dl >= 5) {
                    out->has_macphy = true;
                    out->autoneg_enabled = (d[0] & 0x02) != 0;
                    out->pmd_adv = rd16(d + 1);
                    out->mau_type = rd16(d + 3);
                } else if(sub == 2 && dl >= 3) {
                    out->has_poe = true;
                    out->poe_pse = (d[0] & 0x01) != 0;
                    out->poe_enabled = (d[0] & 0x04) != 0;
                    out->poe_class = d[2] ? (uint8_t)(d[2] - 1) : 0xFF;
                    if(dl >= 8) {
                        /* 802.3at extension: type/source/priority, requested, allocated */
                        uint8_t t = d[3] >> 6; /* 0: T2 PSE, 1: T2 PD, 2: T1 PSE, 3: T1 PD */
                        out->poe_type = (t <= 1) ? 2 : 1;
                        out->poe_allocated_dw = rd16(d + 6);
                    }
                    if(dl >= 25) {
                        /* 802.3bt extension. Layout after "allocated": req A/B,
                         * alloc A/B, power status(2), system setup(1), ...
                         * Power type ext is bits 3:1 of the system setup byte. */
                        uint8_t ext = (d[18] >> 1) & 0x07;
                        out->poe_type = (ext == 0 || ext == 2 || ext == 3) ? 3 : 4;
                    }
                }
            } else if(oui == 0x0012BB) { /* TIA LLDP-MED */
                if(sub == 2 && dl >= 4 && d[0] == 1) { /* network policy, app = voice */
                    uint32_t pol = ((uint32_t)d[1] << 16) | ((uint32_t)d[2] << 8) | d[3];
                    bool unknown = (pol & 0x800000) != 0;
                    uint16_t vid = (uint16_t)((pol >> 9) & 0xFFF);
                    if(!unknown && vid) out->voice_vlan = vid;
                }
            }
            break;
        }
        default:
            break;
        }
    }
    if(name_vid != out->vlan) out->vlan_name[0] = 0; /* some switches name another VLAN */
    return got_chassis && got_port;
}

bool neighbor_parse_cdp(const uint8_t* p, size_t len, Neighbor* out) {
    /* version(1) ttl(1) checksum(2) then TLVs: type(2) length(2, incl. header) */
    if(len < 4) return false;
    out->proto = NeighborProtoCdp;
    out->duplex = -1;
    out->poe_class = 0xFF;
    out->ttl = p[1];
    size_t off = 4;
    bool got = false;

    while(off + 4 <= len) {
        uint16_t type = rd16(p + off);
        uint16_t tl = rd16(p + off + 2);
        if(tl < 4 || off + tl > len) break;
        const uint8_t* v = p + off + 4;
        uint16_t vl = (uint16_t)(tl - 4);
        off += tl;

        switch(type) {
        case 0x0001:
            copy_text(out->sys_name, sizeof(out->sys_name), v, vl);
            got = true;
            break;
        case 0x0003:
            copy_text(out->port_id, sizeof(out->port_id), v, vl);
            got = true;
            break;
        case 0x0005:
            copy_text(out->software, sizeof(out->software), v, vl);
            break;
        case 0x0006:
            copy_text(out->platform, sizeof(out->platform), v, vl);
            break;
        case 0x000A:
            if(vl >= 2) out->vlan = rd16(v);
            break;
        case 0x000B:
            if(vl >= 1) out->duplex = v[0] ? 1 : 0;
            break;
        case 0x000E: /* VoIP VLAN reply: data(1) vlan(2) */
            if(vl >= 3) out->voice_vlan = rd16(v + 1);
            break;
        case 0x001A: /* Power available: req id(2) mgmt id(2) available(4, mW) ... */
            if(vl >= 8) {
                out->has_poe = true;
                out->poe_pse = true;
                out->poe_enabled = true;
                out->poe_available_mw = ((uint32_t)v[4] << 24) | ((uint32_t)v[5] << 16) |
                                        ((uint32_t)v[6] << 8) | v[7];
            }
            break;
        case 0x0002: /* Addresses */
        case 0x0016: { /* Management addresses */
            /* count(4) then: ptype(1) plen(1) proto(plen) alen(2) addr(alen) */
            if(vl < 4 || (out->has_mgmt_ip && type == 0x0002)) break;
            size_t o = 4;
            if(o + 2 > vl) break;
            uint8_t ptype = v[o], plen = v[o + 1];
            o += 2;
            if(o + plen + 2 > vl) break;
            bool is_ip = (ptype == 1 && plen == 1 && v[o] == 0xCC);
            o += plen;
            uint16_t alen = rd16(v + o);
            o += 2;
            if(is_ip && alen == 4 && o + 4 <= vl) {
                memcpy(out->mgmt_ip, v + o, 4);
                out->has_mgmt_ip = true;
            }
            break;
        }
        default:
            break;
        }
    }
    return got;
}

bool neighbor_parse_frame(const uint8_t* f, size_t len, Neighbor* out) {
    if(len < 22) return false;
    size_t off = 12;
    uint16_t et = rd16(f + off);
    /* Skip one 802.1Q / 802.1ad tag if present. */
    if(et == 0x8100 || et == 0x88A8) {
        off += 4;
        if(off + 2 > len) return false;
        et = rd16(f + off);
    }
    off += 2;

    Neighbor n;
    memset(&n, 0, sizeof(n));
    memcpy(n.src_mac, f + 6, 6);
    bool ok = false;

    if(et == 0x88CC) {
        ok = neighbor_parse_lldp(f + off, len - off, &n);
    } else if(et <= 1500) {
        /* 802.3 length + LLC/SNAP AA AA 03, OUI 00 00 0C, PID 20 00 = CDP */
        static const uint8_t snap[8] = {0xAA, 0xAA, 0x03, 0x00, 0x00, 0x0C, 0x20, 0x00};
        if(len >= off + 8 && memcmp(f + off, snap, 8) == 0) {
            size_t pdu = et >= 8 ? (size_t)(et - 8) : 0;
            if(pdu > len - off - 8) pdu = len - off - 8;
            ok = neighbor_parse_cdp(f + off + 8, pdu, &n);
        }
    }
    if(ok) *out = n;
    return ok;
}

void neighbor_merge(Neighbor* l, const Neighbor* c) {
    l->both = true;
    if(c->platform[0]) {
        memcpy(l->software, l->platform[0] ? l->platform : c->software, sizeof(l->software));
        memcpy(l->platform, c->platform, sizeof(l->platform));
    }
    if(!l->sys_name[0]) memcpy(l->sys_name, c->sys_name, sizeof(l->sys_name));
    if(!l->port_id[0]) memcpy(l->port_id, c->port_id, sizeof(l->port_id));
    if(!l->vlan) l->vlan = c->vlan;
    if(!l->voice_vlan) l->voice_vlan = c->voice_vlan;
    if(!l->has_mgmt_ip) {
        l->has_mgmt_ip = c->has_mgmt_ip;
        memcpy(l->mgmt_ip, c->mgmt_ip, 4);
    }
    if(l->duplex < 0) l->duplex = c->duplex;
    if(!l->has_poe && c->has_poe) {
        l->has_poe = true;
        l->poe_pse = c->poe_pse;
        l->poe_enabled = c->poe_enabled;
        l->poe_class = c->poe_class;
        l->poe_type = c->poe_type;
        l->poe_allocated_dw = c->poe_allocated_dw;
    }
    if(!l->poe_available_mw && !l->poe_allocated_dw) l->poe_available_mw = c->poe_available_mw;
}

const char* neighbor_proto_name(const Neighbor* n) {
    return n->both ? "LLDP + CDP" : n->proto == NeighborProtoCdp ? "CDP" : "LLDP";
}

const uint8_t* stp_bpdu(const uint8_t* p, size_t len) {
    static const uint8_t pvst[8] = {0xAA, 0xAA, 0x03, 0x00, 0x00, 0x0C, 0x01, 0x0B};
    if(len >= 3 + 4 && p[0] == 0x42 && p[1] == 0x42) return p + 3;
    if(len >= 8 + 4 && memcmp(p, pvst, 8) == 0) return p + 8;
    return NULL;
}

#define ET_EAPOL 0x888E

bool port_login_frame(const uint8_t* f, size_t len) {
    if(len < 22 || rd16(f + 12) != ET_EAPOL) return false;
    /* EAP packets (type 0) of the switch's side: request, success, failure. Responses and
     * EAPOL-Start come from a client, behind a small switch for example. */
    return f[15] == 0 && (f[18] == 1 || f[18] == 3 || f[18] == 4);
}

size_t port_login_ask(uint8_t f[60], const uint8_t mac[6]) {
    static const uint8_t to[6] = {0x01, 0x80, 0xC2, 0x00, 0x00, 0x03};
    memset(f, 0, 60);
    memcpy(f, to, 6);
    memcpy(f + 6, mac, 6);
    f[12] = (uint8_t)(ET_EAPOL >> 8);
    f[13] = (uint8_t)(ET_EAPOL & 0xFF);
    f[14] = 1; /* version: the one every switch knows */
    f[15] = 1; /* EAPOL-Start, no body */
    return 60;
}

PortFrame port_frame(const uint8_t* f, size_t len, uint16_t vlan) {
    if(len < 22) return PortFrameNone;
    static const uint8_t ieee[5] = {0x01, 0x80, 0xC2, 0x00, 0x00};
    static const uint8_t cisco[3] = {0x01, 0x00, 0x0C};
    uint16_t et = rd16(f + 12);
    if(memcmp(f, ieee, 5) == 0 || memcmp(f, cisco, 3) == 0) {
        const uint8_t* b = et <= 1500 ? stp_bpdu(f + 14, len - 14) : NULL;
        if(!b) return PortFrameNone; /* LLDP, CDP, pause ... */
        /* a rapid spanning tree BPDU carries the port's state: bit 5 is forwarding */
        return b + 5 <= f + len && b[3] == 0x02 && (b[4] & 0x20) ? PortFrameOpen : PortFrameStp;
    }
    /* other VLANs' frames on a trunk do not speak for ours; 0x9000 is the switch's own
     * loop check, sent in every state */
    if(et == 0x8100 && vlan && (rd16(f + 14) & 0x0FFFu) == vlan) return PortFrameOpen;
    if(et == 0x8100 || et == 0x88A8 || et == 0x9000 || et == ET_EAPOL) return PortFrameNone;
    return PortFrameOpen;
}
