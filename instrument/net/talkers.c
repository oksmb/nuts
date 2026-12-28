#include "talkers.h"
#include "neighbor.h"

#include <string.h>

void talkers_reset(Talkers* t) {
    memset(t, 0, sizeof(*t));
}

static bool ip_is_host(const uint8_t* ip) {
    if(ip[0] == 0) return false; /* 0.0.0.0/8: DHCP clients without address */
    if(ip[0] >= 224) return false; /* multicast and broadcast */
    return true;
}

static void talkers_account(Talkers* t, const uint8_t* ip, uint32_t bytes) {
    if(!ip_is_host(ip)) return;
    Talker* min = NULL;
    for(uint8_t i = 0; i < t->used; i++) {
        Talker* s = &t->slot[i];
        if(memcmp(s->ip, ip, 4) == 0) {
            s->packets++;
            s->bytes += bytes;
            return;
        }
        if(!min || s->bytes < min->bytes) min = s;
    }
    if(t->used < TALKERS_SLOTS) {
        Talker* s = &t->slot[t->used++];
        memcpy(s->ip, ip, 4);
        s->packets = 1;
        s->bytes = bytes;
        return;
    }
    /* Space-Saving: replace the quietest entry, keep its counts as the
     * (over-)estimate for the newcomer. */
    memcpy(min->ip, ip, 4);
    min->packets++;
    min->bytes += bytes;
}

void talkers_feed(Talkers* t, const uint8_t* f, size_t len) {
    if(len < 14) return;
    t->frames++;
    t->bytes += (uint32_t)len;

    static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    if(memcmp(f, bcast, 6) == 0)
        t->broadcast++;
    else if(f[0] & 0x01)
        t->multicast++;

    size_t off = 12;
    uint16_t et = (uint16_t)((f[off] << 8) | f[off + 1]);
    if(et == 0x8100 || et == 0x88A8) {
        if(len < 18) return;
        uint16_t vid = (uint16_t)(((f[14] << 8) | f[15]) & 0x0FFF);
        bool seen = false;
        for(uint8_t i = 0; i < t->vlan_count; i++)
            if(t->vlan[i] == vid) seen = true;
        if(!seen && t->vlan_count < TALKERS_VLANS) t->vlan[t->vlan_count++] = vid;
        off += 4;
        et = (uint16_t)((f[off] << 8) | f[off + 1]);
    }
    off += 2;

    if(et == 0x0800) {
        t->ipv4++;
        if(len >= off + 20 && (f[off] >> 4) == 4) {
            talkers_account(t, f + off + 12, (uint32_t)len);
            /* a frame for everybody has no host as its destination: 10.0.0.255 */
            if(!(f[0] & 1)) talkers_account(t, f + off + 16, (uint32_t)len);
        }
    } else if(et == 0x0806) {
        t->arp++;
    } else if(et == 0x86DD) {
        t->ipv6++;
    } else if(et == 0x88CC) {
        t->lldp_cdp++;
    } else if(et <= 1500) {
        /* 802.3 + LLC: spanning tree, or AA AA = SNAP (CDP) */
        if(len > off && stp_bpdu(f + off, len - off))
            t->stp++;
        else if(len >= off + 8 && f[off] == 0xAA && f[off + 6] == 0x20 && f[off + 7] == 0x00)
            t->lldp_cdp++;
        else
            t->other++;
    } else {
        t->other++;
    }
}

size_t talkers_top(const Talkers* t, Talker* out, size_t max) {
    bool taken[TALKERS_SLOTS] = {false};
    size_t n = 0;
    while(n < max && n < t->used) {
        int best = -1;
        for(uint8_t i = 0; i < t->used; i++) {
            if(taken[i]) continue;
            if(best < 0 || t->slot[i].bytes > t->slot[best].bytes) best = i;
        }
        if(best < 0) break;
        taken[best] = true;
        out[n++] = t->slot[best];
    }
    return n;
}
