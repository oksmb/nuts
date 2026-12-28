/* The menus both screens share: the tests with their names, and the settings with their
 * choices. The Flipper app and the terminal menus are built from these tables, so that
 * neither can have something the other lacks. */
#pragma once

#include "nuts_proto.h"
#include "nuts_ranges.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- tests -------------------------------------------------------------- */

typedef struct {
    uint8_t task; /* NpTask; its name: np_task_name() */
    uint32_t bit; /* NP_TEST_*, 0: always there */
    bool run_all; /* can be part of Run All */
    const char* hint;
} NpTestItem;

#define NP_TEST_ITEMS 17
extern const NpTestItem np_tests[NP_TEST_ITEMS];

/* ---- settings ----------------------------------------------------------- */

typedef enum {
    NpSetIpMode = 0,
    NpSetIp,
    NpSetMask,
    NpSetGateway,
    NpSetDns,
    NpSetVlan,
    NpSetNvp,
    NpSetUnit,
    NpSetSpeed,
    NpSetBerTime,
    NpSetBlink,
    NpSetHold,
    NpSetTdrMode,
    NpSetBootAnim,
    NpSetBright,
    NpSetCount,
} NpSetItem;

const char* np_set_name(uint8_t item);
/** One line on what it does. */
const char* np_set_hint(uint8_t item);
/** The four bytes of an address setting; NULL if the setting is a choice. */
uint8_t* np_set_addr(NpSettings* s, uint8_t item);
/** Is the setting a number to type, and up to what. */
bool np_set_is_number(uint8_t item, uint16_t* max);
uint16_t np_set_number_get(const NpSettings* s, uint8_t item);
void np_set_number_put(NpSettings* s, uint8_t item, uint16_t v);
/** Choices of a setting, which one is chosen (the nearest one), and choosing. */
uint8_t np_set_choices(uint8_t item);
uint8_t np_set_index(const NpSettings* s, uint8_t item);
void np_set_pick(NpSettings* s, uint8_t item, uint8_t index);
/** Its value as text ("Static", "192.168.1.250", "66%"). */
void np_set_text(const NpSettings* s, uint8_t item, char* buf, size_t cap);

const char* np_dns_text(uint8_t state); /* NpDnsState: "OK", "No answer", ... */
/** "a.b.c.d" to four bytes. */
bool np_parse_ip(const char* s, uint8_t ip[4]);
const char* np_boot_anim_name(uint8_t anim);
/** Decimetres as "12.3 m" or "40 ft". */
void np_fmt_dist(char* buf, size_t cap, uint32_t dm, bool feet);
/** "30 Staff"; just the number if the name is the switch's default for it ("VLAN 0030"). */
void np_vlan_text(char* buf, size_t cap, uint16_t vlan, const char* name);
/** The scale of the received light, with the limits of the module that measured it. */
NpRange np_range_light(const NpMetrics* m);
/** Without a link: "Negotiating", "No link", "Light only" from 10G optics, which cannot link here, or
 * "Unknown" from a 10G copper module that shows nothing of its link. */
const char* np_link_down(const NpMetrics* m);
/** What is wrong with the link's speed, NULL if nothing: "Downshifted", "Both ends can 1G". */
const char* np_link_note(const NpMetrics* m);
/** The fastest of an NP_SPD_* mask, 0 for none. */
uint16_t np_top_speed(uint32_t mask);
/** "GigabitEthernet1/0/39" as "Gi1/0/39", the way switches abbreviate it. */
void np_port_short(char* buf, size_t cap, const char* port);
/** The PHY's own estimate from a live link, good to a metre or two: "~4 m", "~13 ft". */
void np_fmt_length(char* buf, size_t cap, uint32_t metres, bool feet);
/* NpMetrics.active_len_m: "30 m", or a range ("<50 m") from a PHY that knows no better */
void np_fmt_cable_length(char* buf, size_t cap, uint8_t active_len_m, bool feet);
bool np_tdr_fault(const NpTdr* t); /* not when all four are open: an unplugged cable */
bool np_tdr_may_split(const NpTdr* t); /* two pairs coupled to each other, and none shorted or open */
/* names pairs coupled to each other: split if the cable linked with all four pairs, else split or shorted */
void np_tdr_split(NpTdr* t, bool linked);
const char* np_tdr_name(uint8_t status); /* NpTdrStatus: "OK", "Open", ... */

/** Where the cable ends, from the basic cable test: the farthest pair. 0: not known. */
uint16_t np_tdr_end_dm(const NpTdr* t);
/** How many points of the trace are worth drawing: to a little past the end. Whatever comes
 * later is echoes of echoes. */
uint8_t np_tdr_points(const NpTdr* t);
/** The first points are the tester's own launch pulse, not the cable. */
uint8_t np_tdr_first(const NpTdr* t);

#ifdef __cplusplus
}
#endif
