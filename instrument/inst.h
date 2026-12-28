/**
 * Nuts instrument core: runs on the board's co-processor, takes commands
 * from the Flipper over the wire protocol and runs the tests.
 *
 * Single threaded and polled. A test is an ordinary blocking function; every
 * wait inside it goes through inst_sleep()/inst_yield(), which is where
 * incoming commands (most importantly "stop") are noticed.
 */
#pragma once

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

#include "../nuts/proto/nuts_proto.h"
#include "nuts_hal.h"
#include "sfp.h"
#include "phy.h"
#include "bridge.h"
#include "net/ustack.h"
#include "net/neighbor.h"
#include "net/talkers.h"
#include "net/reflect.h"
#include "rgmii.h"
#include "leds.h"

#define NUTS_FW_VERSION "1.0.6"

/* A RollBall module's own controller may hold its PHY inaccessible for up
 * to 25 s after power-up (figure from the Linux SFP driver). */
#define INST_MODULE_BOOT_MS 26000
/* ... and some (FS) return garbage PHY IDs for the first 4 s (Linux sfp.c): no PHY is
 * identified before this much time since the module powered up. */
#define INST_PHY_SETTLE_MS 4000

/* On USB power with nobody talking to it for this long, the board runs the
 * remote-peer task by itself (a Flipper app sends HELLO every 2 s). */
#define INST_ALONE_MS 5000

/* An idle link faster than 1G is dropped this soon (the module runs hot at 10G), and an idle
 * module without a link put to sleep; one of 1G or less stays up settings()->hold_min. */
#define INST_IDLE_MS 15000

typedef struct {
    NpDecoder dec;
    uint32_t rx_ms; /* last byte from it */
    bool framed; /* it speaks the wire protocol: a program, not a person */
} InstHost;

typedef struct {
    /* command handling */
    InstHost host[2]; /* by HalHost - 1 */
    HalHost from; /* whose bytes are being handled */
    HalHost next_owner; /* who asked for `next` */
    HalHost owner; /* who started the running test and gets its results; none: the board */
    bool stop; /* current test should end */
    bool pending; /* a start command is waiting */
    NpStart next;
    NpConfig cfg; /* configuration of the running test */
    uint8_t task;
    uint8_t result; /* NpResult the running test wants to report */
    uint32_t host_ms; /* last frame from a host (or boot) */
    bool remote_auto; /* the running remote-peer task was started by the board itself */

    /* report under construction */
    char rep[NP_REPORT_MAX + 1];
    size_t rep_len;

    /* module in the cage */
    bool bridge_ok;
    bool mac_ok;
    RgmiiCal rgmii; /* the boot calibration of the RGMII timing */
    /* The MCU-bridge data path's top speed: 1000, or 100 when 1G failed its check (on
     * the first boards the receive side drops data at 1G and is clean at 100M). Caps the
     * traffic tests' link; Link, TDR and BER do not pass data through the MCU. */
    uint16_t data_mbps;
    uint8_t cal_tries; /* calibrations since power-up; more than one: the first was not clean */
    uint16_t data_force; /* 0: from the check; 100 or 1000: set from the console */
    bool module; /* a module is present and identified */
    bool present; /* a module was in the cage at the last look */
    bool sfp_probed; /* idle hot-plug probe finished (or gave up) for the current insertion */
    bool sfp_debounce; /* waiting for newly inserted module pins to settle before power-on */
    bool sfp_manual_off; /* user explicitly ran `pwr off`; do not auto-power until re-insert or `pwr on` */
    uint32_t insert_ms; /* when MOD_ABS first went low */
    uint32_t power_ms; /* when the module was powered (or plugged in) */
    SfpInfo sfp;
    NutsPhy phy;
    bool phy_ok; /* PHY inside the module is reachable */
    bool phy_sleeping; /* copper PHY in IEEE low-power standby (or optical TX disabled) while idle */
    uint32_t idle_since_ms; /* timestamp when last task finished */
    bool adv_valid; /* adv_req has been programmed into the PHY */
    uint32_t adv_req; /* speeds we last asked the PHY to advertise */
    bool far_heard; /* since the last advertise: a far end negotiated (it comes and goes) */
    bool no_1g; /* 1G failed with a far end there: adv_req is 100M and below instead */
    bool link_seen; /* link was up at the last look */
    uint16_t link_mbps; /* speed the MAC was set to by the last inst_service_link */

    /* live LED status indicators (kept in sync by inst.c / inst_tests.c) */
    bool peer_synced; /* headless remote-peer actively serving / synced with a main Nuts board */
    bool module_booting; /* waiting for a slow copper module to settle/probe */
    bool supply_dip; /* the module pulled the supply down and restarted during the last test */
    bool module_fault; /* module present and powered, but failed I2C or faulted */
    bool serdes_up; /* U2 <-> SFP serial link (SGMII / 1000BASE-X) is up */
    bool serdes_bypass; /* 1.25G bridge SerDes intentionally parked for >1G cable test */
    uint16_t ext_mbps; /* external cable/fiber link speed (0, 10, 100, 1000, 2500, 5000, 10000) */

    /* network state shared by the IP tests */
    uint8_t mac[6];
    UStack us;
    Neighbor heard[2]; /* the last LLDP and the last CDP announcement on this link */
    Neighbor neighbor; /* both in one */
    bool neighbor_valid;
    uint32_t neighbor_ms;
    uint32_t link_ms; /* when the link last came up */
    bool port_stp; /* since then: the switch runs spanning tree on this port */
    bool port_open; /* and: the port passes traffic */
    bool port_login; /* and: it asks for an 802.1X login */
    bool heard_tagged, heard_untagged; /* traffic with a VLAN tag, any; and without one */
    Talkers talkers;
    bool sniffing;
} Inst;

extern Inst inst;

/** Call once after the HAL is up. */
void inst_init(void);
/** One pass of the main loop: handle commands, run a pending test. */
void inst_poll(void);

/* ---- commands (the wire protocol, or the text console) ------------------ */
/** A host spoke: it is there (and a remote-peer run the board started itself ends). */
void inst_host_spoke(void);
/** Stop whatever runs and start this test. */
void inst_start(const NpStart* st);
/** Stop the running test. */
void inst_stop(void);

/* ---- for test code ------------------------------------------------------ */
/** Process incoming commands. Returns false if the test should stop. */
bool inst_yield(void);
/** Sleep, staying responsive. Returns false if the test should stop. */
bool inst_sleep(uint32_t ms);

void rep_reset(void);
void rep_add(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
/** Start a fresh report with this text and send it. */
void rep_say(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void rep_send(void);
/** The same text as rep_send(), for hosts that only print: the numbers have gone out. */
void rep_send_text(void);
/** To whoever started the running test. */
void inst_send(uint8_t type, const void* payload, size_t len);
/** To every host there is. */
void inst_send_all(uint8_t type, const void* payload, size_t len);

/** Identify the module in the cage and (for copper) reach its PHY. Reports
 * the reason and returns false if there is nothing usable. `need_phy`: fail
 * when the module has no accessible PHY. `title` heads the progress report. */
bool inst_module_open(const char* title, bool need_phy);

/** The supply dipped and took the bridge (so the module, too) down: restart the module.
 * False: it did not. */
bool inst_supply_restart(void);

/** The module is gone: drop what we knew about it and its link. */
void inst_forget_module(void);
/** Measure the RGMII timing, again if one frame of the 1G check went missing, and decide. */
void inst_calibrate(uint8_t tries);
/** Before a test that moves frames: a data path at 100M gets another chance at 1G. */
void inst_data_recheck(void);
/** Decide inst.data_mbps from the RGMII calibration (or data_force). */
void inst_data_path(void);

/** The PHY was used for something that ends its link (cable tests): the next test starts
 * from scratch. */
void inst_link_gone(void);

/** Program the PHY's advertisement. Restarts negotiation only if the set
 * actually changes, so back-to-back tests do not bounce the link. */
bool inst_phy_advertise(uint32_t speeds);

/** Bring up a link that can carry traffic and point the MAC at it. */
bool inst_service_link(const char* title);
/** An optical module faster than this board can link: at best a 1G link, so do not wait long. */
bool inst_fast_optics(void);
/** A 10G copper module without access to its PHY: it may well have a link, nothing here can tell. */
bool inst_link_hidden(void);
/** Says that no link came, and on fiber what the light tells about it. */
bool inst_hears_far(void); /* call it while waiting for a link */
bool inst_fall_to_100(uint32_t speeds);
bool inst_service_link_back(const char* title, bool no_1g); /* after a multi-gig test */
void inst_say_no_link(const char* title);
/** The same, advertising only `speeds` (NP_SPD_*; a multi-gig module gets those up to 1G). */
bool inst_service_link_at(const char* title, uint32_t speeds);

/** Add the module's count of frames across its host side to the report (multi-gig
 * modules that keep one): shows whether frames get from the board to the module. */
void inst_rep_host_frames(void);

/** Service link plus IP configuration (DHCP or static). */
bool inst_service_ip(const char* title);
/** Look at a received frame: LLDP, CDP, and whether the switch port passes traffic. */
void inst_frame(const uint8_t* frame, size_t len);
/** The link just came up. */
void inst_link_new(void);
/** What a test that watches the cable itself saw: a link that came up or went away since the
 *  last test makes what we know about the port and the network old. */
void inst_link_state(bool up);
/** The switch holds traffic back: spanning tree, up to 30 s after link-up. */
bool inst_port_starting(void);
/** Wait until it does not, saying so under `title` (NULL: silently). False: stop. */
bool inst_port_wait(const char* title);
/** us_dhcp() that keeps asking while the port starts; `ms`: the time of the last request. */
UsStatus inst_dhcp(const char* title, uint32_t timeout_ms, uint32_t* ms);

/** No answer from the network: does the port want an 802.1X login? Asks it, up to 2 s. */
bool inst_port_login(void);
/** Why there is no address, in a few words (23 characters at most). */
const char* inst_net_error(UsStatus st);

/** Receive whatever is waiting (LLDP capture, sniffer). */
void inst_net_drain(uint16_t max_frames);

void inst_run_task(uint8_t task);
const NpTdr* inst_last_tdr(void);
