/* Results as text files on the SD card; the text itself is proto/nuts_report. */
#include "nuts_i.h"
#include "proto/nuts_report.h"

#include <storage/storage.h>

static void emit(const char* s, size_t n, void* ctx) {
    FuriString* t = ctx;
    while(n--) furi_string_push_back(t, *s++);
}

void nuts_save_path(FuriString* path, const char* name) {
    furi_string_printf(path, "%s/%s%s", NUTS_SAVE_DIR, name, NUTS_SAVE_EXT);
}

static uint32_t seconds_of_day(void) {
    DateTime t;
    furi_hal_rtc_get_datetime(&t);
    return t.hour * 3600u + t.minute * 60u + t.second;
}

void nuts_save_started(NutsApp* app) {
    furi_hal_rtc_get_datetime(&app->started);
    app->watch_clock = UINT32_MAX;
    app->watch_saved = false;
    app->result_ready = false;
}

bool nuts_save(NutsApp* app, const char* name, uint8_t task, uint8_t result) {
    FuriString* t = furi_string_alloc();
    FuriString* path = furi_string_alloc();
    char when[20];
    const DateTime* d = &app->started;
    snprintf(when, sizeof(when), "%04u-%02u-%02u %02u:%02u", d->year % 10000u, d->month % 100u, d->day % 100u, d->hour % 100u, d->minute % 100u);
    NpReport o = {
        .emit = emit,
        .ctx = t,
        .feet = (app->settings.cfg.tdr_always & NP_CFG_FEET) != 0,
        .clock = app->watch_clock,
    };
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    np_report_head(&o, name, when, task, result, app->caps_valid ? &app->caps : NULL, app->board_fw);
    if(task == NpTaskRunAll && result != NpResultStopped && app->page_count) {
        for(uint8_t i = 0; i < app->page_count; i++)
            if(app->pages[i].kind != NpPageSummary) np_report_page(&o, app->res, &app->pages[i]);
    } else {
        np_report_view(&o, app->res, app->res_view, np_task_name(task), app->report);
    }
    furi_mutex_release(app->mutex);

    Storage* storage = furi_record_open(RECORD_STORAGE);
    storage_simply_mkdir(storage, EXT_PATH("apps_data"));
    storage_simply_mkdir(storage, EXT_PATH("apps_data/nuts"));
    storage_simply_mkdir(storage, NUTS_SAVE_DIR);
    nuts_save_path(path, name);
    File* f = storage_file_alloc(storage);
    size_t n = furi_string_size(t);
    bool ok = storage_file_open(f, furi_string_get_cstr(path), FSAM_WRITE, FSOM_CREATE_ALWAYS) &&
              storage_file_write(f, furi_string_get_cstr(t), n) == n;
    storage_file_close(f);
    storage_file_free(f);
    furi_record_close(RECORD_STORAGE);
    if(ok) furi_string_set(app->saved_path, path);
    furi_string_free(path);
    furi_string_free(t);
    return ok;
}

/* The Watch test runs unattended: it is saved as it goes, so that neither an empty battery
 * nor a press of Back costs the night's results. */
void nuts_save_watch(NutsApp* app, uint8_t result, bool last) {
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    bool have = app->res_view == NpViewWatch;
    uint32_t s = app->res->watch.elapsed_s;
    uint16_t ev = app->res->watch.ev_total;
    furi_mutex_release(app->mutex);
    if(!have) return;
    if(app->watch_clock == UINT32_MAX) app->watch_clock = (seconds_of_day() + 86400u - s % 86400u) % 86400u;
    if(s < 60u) return;
    if(app->watch_saved && !last && s - app->watch_saved_s < (ev != app->watch_saved_ev ? 30u : 600u)) return;
    const DateTime* d = &app->started;
    char name[NUTS_NAME_MAX];
    snprintf(name, sizeof(name), "Watch %02u-%02u %02u.%02u", d->month % 100u, d->day % 100u, d->hour % 100u, d->minute % 100u);
    bool ok = nuts_save(app, name, NpTaskWatch, result);
    if(last || !app->watch_saved) result_view_toast(app->result_view, ok ? "Kept in Saved Results" : "Not saved: SD card?");
    app->watch_saved = true;
    app->watch_saved_s = s;
    app->watch_saved_ev = ev;
}
