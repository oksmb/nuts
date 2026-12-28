/* Everything a test run can report, and what both screens say about it in one line. */
#pragma once

#include "nuts_proto.h"
#include "nuts_ranges.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ways to show a result: one for each kind */
typedef enum {
    NpViewText = 0,
    NpViewLink,
    NpViewBer,
    NpViewTdr,
    NpViewLoss,
    NpViewBert,
    NpViewXtalk,
    NpViewNoise,
    NpViewSwitch,
    NpViewNet,
    NpViewPing,
    NpViewTalkers,
    NpViewDns,
    NpViewWatch,
    NpViewCount,
} NpView;

typedef struct {
    uint16_t have; /* bit per NpView */
    NpMetrics link;
    NpBer ber;
    NpTdr tdr;
    NpLoss loss;
    NpBert bert;
    NpXtalk xtalk;
    NpNoise noise;
    NpSwitch sw;
    NpNet net;
    NpPing ping;
    NpTalkers talk;
    NpDns dns;
    NpWatch watch;
} NpResults;

/** Keep an event's result. Returns its NpView, or NpViewCount if it carries none. */
uint8_t np_results_take(NpResults* r, uint8_t type, const void* payload, size_t len);
/** The view for a page of Run All (NpPageKind); NpViewText: only its text. */
uint8_t np_page_view(const NpResults* r, uint8_t kind);

typedef enum {
    NpTonePlain = 0,
    NpToneGood,
    NpToneFair,
    NpToneBad,
} NpTone;

typedef struct {
    char text[52];
    uint8_t tone;
    bool scaled; /* `value` lies on `range` */
    NpRange range;
    int32_t value;
} NpSummary;

/** What a page of Run All found. */
/** The gateway is not in the address's network: a mistyped setting. */
bool np_gw_outside(const NpNet* n);

void np_summary(const NpResults* r, uint8_t kind, bool feet, NpSummary* out);
/** The pair combination and frequency of the worst crosstalk; false without a measurement. */
bool np_xtalk_worst(const NpXtalk* x, uint8_t* pair, uint8_t* freq);
/** How a cable test's verdict on a pair reads: OK good, open or mismatch fair, others bad. */
uint8_t np_tdr_tone(uint8_t status);
/** How a DNS server's answer reads. */
uint8_t np_dns_tone(uint8_t state);
/** "45 s", "12 min 05 s", "3 h 20 min", "2 d 4 h". */
void np_duration(char* buf, size_t cap, uint32_t s);
/** What an event of a watched link was: "Link down 3.2 s", "Now 1G", "12 errors". */
void np_watch_text(char* buf, size_t cap, const NpWatch* w, uint8_t i);
const char* np_far_end_name(uint8_t far_end); /* FarEndKind of the instrument; "" unknown */

#ifdef __cplusplus
}
#endif
