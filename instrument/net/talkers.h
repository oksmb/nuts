/**
 * "Top talkers" traffic summary (hardware independent, unit-tested on host).
 *
 * Keeps a small fixed table of the busiest IPv4 hosts seen on the wire using
 * the Space-Saving algorithm: when the table is full the quietest entry is
 * evicted and the newcomer inherits its count, so heavy hitters are never
 * lost no matter how many different hosts show up.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TALKERS_SLOTS 24
#define TALKERS_VLANS 6

typedef struct {
    uint8_t ip[4];
    uint32_t packets;
    uint32_t bytes;
} Talker;

typedef struct {
    Talker slot[TALKERS_SLOTS];
    uint8_t used;
    /* frame counters */
    uint32_t frames;
    uint32_t bytes;
    uint32_t broadcast;
    uint32_t multicast;
    uint32_t ipv4;
    uint32_t ipv6;
    uint32_t arp;
    uint32_t stp;
    uint32_t lldp_cdp;
    uint32_t other;
    /* 802.1Q tags seen (only on trunk / tagged ports) */
    uint16_t vlan[TALKERS_VLANS];
    uint8_t vlan_count;
} Talkers;

void talkers_reset(Talkers* t);

/** Account one Ethernet frame (starting at the destination MAC). */
void talkers_feed(Talkers* t, const uint8_t* frame, size_t len);

/** Copy the `max` busiest hosts, sorted by bytes, into `out`. Returns count. */
size_t talkers_top(const Talkers* t, Talker* out, size_t max);

#ifdef __cplusplus
}
#endif
