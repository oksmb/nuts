/** Results as plain text, for a file on the SD card or to copy from a terminal: the same
 * words and numbers as the screens, a value a line. Lines end in \n. */
#pragma once

#include "nuts_results.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*NpEmit)(const char* s, size_t n, void* ctx);

typedef struct {
    NpEmit emit;
    void* ctx;
    bool feet;
    uint32_t clock; /* time of day the test started, in seconds; UINT32_MAX: not known */
} NpReport;

/** "Name     value"; nothing for an empty value. */
void np_report_line(const NpReport* o, const char* name, const char* value);
/** The name after this one: "port09" -> "port10", "office" -> "office 2". False: no room. */
bool np_next_name(char* name, size_t cap);
/** What was tested, when, with what. `name`, `when`: may be NULL. */
void np_report_head(
    const NpReport* o, const char* name, const char* when, uint8_t task, uint8_t result, const NpCaps* caps, const char* fw);
/** One result (NpView), under a title. NpViewText: `text` itself. */
void np_report_view(const NpReport* o, const NpResults* r, uint8_t view, const char* title, const char* text);
/** A page of Run All; its Summary gives a line per test. */
void np_report_page(const NpReport* o, const NpResults* r, const NpPage* page);

#ifdef __cplusplus
}
#endif
