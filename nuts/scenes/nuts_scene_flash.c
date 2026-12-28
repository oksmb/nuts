/* Flash CH32V307 firmware directly from Flipper SD card via WCH-ISP UART. */
#include "../nuts_i.h"
#include "../wch_isp.h"

#include "nuts_icons.h"

#include <dialogs/dialogs.h>
#include <storage/storage.h>
#include <stdio.h>
#include <string.h>

#define NUTS_FW_DIR     APP_DATA_PATH("")
#define NUTS_FW_DEFAULT APP_DATA_PATH("nuts.bin")
#define NUTS_FW_MAX_SZ  (288u * 1024u)

typedef struct {
    NutsApp* app;
    FuriThread* thread;
    volatile bool running;
    volatile bool cancel;
    volatile bool destructive;
    bool result_ok;
    uint32_t fw_size;
    char chip_name[20];
    /* Buffered 1 KB SD sector cache for fast streaming */
    File* file;
    uint32_t cache_base;
    size_t cache_len;
    uint8_t cache[1024];
    uint8_t last_pct;
    WchIspStage last_stage;
} FlashCtx;

static FlashCtx* g_flash = NULL;

static const char* path_basename(const char* path) {
    if(!path) return "nuts.bin";
    const char* s = strrchr(path, '/');
    return s ? s + 1 : path;
}

static void isp_io_tx(void* ctx, const uint8_t* data, size_t len) {
    FlashCtx* f = ctx;
    nuts_link_isp_tx(f->app, data, len);
}

static bool isp_io_rx_byte(void* ctx, uint8_t* out, uint32_t timeout_ms) {
    FlashCtx* f = ctx;
    return nuts_link_isp_rx_byte(f->app, out, timeout_ms);
}

static void isp_io_flush(void* ctx) {
    FlashCtx* f = ctx;
    nuts_link_isp_flush(f->app);
}

static void isp_io_delay(void* ctx, uint32_t ms) {
    UNUSED(ctx);
    furi_delay_ms(ms);
}

static bool isp_io_read_fw(void* ctx, uint32_t offset, uint8_t* buf, size_t len) {
    FlashCtx* f = ctx;
    size_t done = 0;
    while(done < len) {
        uint32_t pos = offset + (uint32_t)done;
        if(pos < f->cache_base || pos >= f->cache_base + (uint32_t)f->cache_len) {
            uint32_t aligned = pos & ~(uint32_t)(sizeof(f->cache) - 1u);
            if(!storage_file_seek(f->file, aligned, true)) return false;
            size_t got = storage_file_read(f->file, f->cache, sizeof(f->cache));
            if(got == 0) return false;
            f->cache_base = aligned;
            f->cache_len = got;
        }
        size_t off_in = (size_t)(pos - f->cache_base);
        size_t avail = f->cache_len - off_in;
        size_t take = (len - done) < avail ? (len - done) : avail;
        memcpy(buf + done, f->cache + off_in, take);
        done += take;
    }
    return true;
}

static void isp_io_progress(void* ctx, WchIspStage stage, uint32_t done, uint32_t total) {
    FlashCtx* f = ctx;
    if(stage >= WchIspStageErase) f->destructive = true;

    /* Map overall progress across Erase (0..5%), Program (5..60%), Verify (60..98%), Reset (100%) */
    uint8_t overall = 0;
    uint8_t sub_pct = total > 0 ? (uint8_t)((uint64_t)done * 100u / total) : 0u;
    if(sub_pct > 100u) sub_pct = 100u;

    char title[28];
    switch(stage) {
    case WchIspStageProbe:
        overall = 2u;
        snprintf(title, sizeof(title), "Entering ROM boot...");
        break;
    case WchIspStageUnprotect:
        overall = 4u;
        snprintf(title, sizeof(title), "Unlocking flash...");
        break;
    case WchIspStageErase:
        overall = 5u;
        snprintf(title, sizeof(title), "Erasing %lu KB...", (unsigned long)(total / 1024u));
        break;
    case WchIspStageProgram:
        overall = (uint8_t)(5u + (uint32_t)sub_pct * 55u / 100u);
        snprintf(title, sizeof(title), "Flashing... %u%%", sub_pct);
        break;
    case WchIspStageVerify:
        overall = (uint8_t)(60u + (uint32_t)sub_pct * 38u / 100u);
        snprintf(title, sizeof(title), "Verifying... %u%%", sub_pct);
        break;
    case WchIspStageReset:
        overall = 100u;
        snprintf(title, sizeof(title), "Rebooting board...");
        break;
    }

    if(stage == f->last_stage && overall == f->last_pct && stage != WchIspStageErase) return;
    f->last_stage = stage;
    f->last_pct = overall;

    const char* detail =
        f->chip_name[0] ? f->chip_name : path_basename(furi_string_get_cstr(f->app->flash_path));
    flash_view_set_progress(f->app->flash_view, title, detail, overall);
}

static bool isp_io_cancelled(void* ctx) {
    FlashCtx* f = ctx;
    return f->cancel;
}

static int32_t flash_worker_thread(void* ctx) {
    FlashCtx* f = ctx;
    NutsApp* app = f->app;
    f->result_ok = false;
    f->destructive = false;
    f->last_pct = 255u;
    f->last_stage = WchIspStageProbe;
    f->cache_base = 0xFFFFFFFFu;
    f->cache_len = 0;

    flash_view_set_progress(
        app->flash_view,
        "Entering ROM boot...",
        path_basename(furi_string_get_cstr(app->flash_path)),
        1u);

    Storage* storage = furi_record_open(RECORD_STORAGE);
    f->file = storage_file_alloc(storage);
    bool opened = storage_file_open(
        f->file, furi_string_get_cstr(app->flash_path), FSAM_READ, FSOM_OPEN_EXISTING);
    uint64_t sz = opened ? storage_file_size(f->file) : 0;

    if(!opened || sz == 0 || sz > NUTS_FW_MAX_SZ) {
        if(opened) storage_file_close(f->file);
        storage_file_free(f->file);
        f->file = NULL;
        furi_record_close(RECORD_STORAGE);
        flash_view_set_error(app->flash_view, opened ? "Bad file size (<=288K)" : "Cannot open .bin file");
        f->running = false;
        view_dispatcher_send_custom_event(app->view_dispatcher, NutsEventFlashDone);
        return 0;
    }

    f->fw_size = (uint32_t)sz;
    nuts_link_isp_enter(app);

    WchIspIo io = {
        .ctx = f,
        .tx = isp_io_tx,
        .rx_byte = isp_io_rx_byte,
        .flush_rx = isp_io_flush,
        .delay_ms = isp_io_delay,
        .read_fw = isp_io_read_fw,
        .progress = isp_io_progress,
        .cancelled = isp_io_cancelled,
    };
    WchIspResult res;
    bool ok = wch_isp_flash(&io, f->fw_size, &res);

    /* Always exit ISP mode (BOOT0=LOW, restore NP_BAUD, pulse NRST) */
    nuts_link_isp_exit(app);

    storage_file_close(f->file);
    storage_file_free(f->file);
    f->file = NULL;
    furi_record_close(RECORD_STORAGE);

    f->result_ok = ok;
    if(ok) {
        snprintf(f->chip_name, sizeof(f->chip_name), "%s", res.chip_name);
        flash_view_set_done(app->flash_view, res.chip_name, res.bytes_written);
    } else {
        flash_view_set_error(app->flash_view, res.error[0] ? res.error : "ISP flash failed");
    }

    f->running = false;
    view_dispatcher_send_custom_event(app->view_dispatcher, NutsEventFlashDone);
    return 0;
}

static void flash_view_ok_cb(void* context) {
    NutsApp* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, NutsEventFlashStart);
}

static void flash_stop_worker(void) {
    if(!g_flash) return;
    if(g_flash->thread) {
        g_flash->cancel = true;
        furi_thread_join(g_flash->thread);
        furi_thread_free(g_flash->thread);
        g_flash->thread = NULL;
    }
    free(g_flash);
    g_flash = NULL;
}

void nuts_scene_flash_on_enter(void* context) {
    NutsApp* app = context;
    flash_stop_worker();

    /* Ensure /ext/apps_data/nuts exists and pre-select nuts.bin if present */
    Storage* storage = furi_record_open(RECORD_STORAGE);
    storage_simply_mkdir(storage, NUTS_FW_DIR);
    FuriString* start_path = furi_string_alloc_set(
        storage_file_exists(storage, NUTS_FW_DEFAULT) ? NUTS_FW_DEFAULT : NUTS_FW_DIR);
    furi_record_close(RECORD_STORAGE);

    DialogsApp* dialogs = furi_record_open(RECORD_DIALOGS);
    DialogsFileBrowserOptions opts;
    dialog_file_browser_set_basic_options(&opts, ".bin", &I_nuts_10px);
    opts.base_path = STORAGE_EXT_PATH_PREFIX;
    opts.hide_ext = false;

    bool picked = dialog_file_browser_show(dialogs, app->flash_path, start_path, &opts);
    furi_record_close(RECORD_DIALOGS);
    furi_string_free(start_path);

    if(!picked) {
        scene_manager_previous_scene(app->scene_manager);
        return;
    }

    /* Inspect file size before asking user to confirm */
    storage = furi_record_open(RECORD_STORAGE);
    File* file = storage_file_alloc(storage);
    uint64_t sz = 0;
    bool opened = storage_file_open(
        file, furi_string_get_cstr(app->flash_path), FSAM_READ, FSOM_OPEN_EXISTING);
    if(opened) {
        sz = storage_file_size(file);
        storage_file_close(file);
    }
    storage_file_free(file);
    furi_record_close(RECORD_STORAGE);

    flash_view_set_ok_callback(app->flash_view, flash_view_ok_cb, app);
    if(!opened || sz < 256u || sz > NUTS_FW_MAX_SZ) {
        flash_view_set_error(app->flash_view, "Invalid .bin (256B-288K)");
    } else {
        flash_view_set_confirm(
            app->flash_view, path_basename(furi_string_get_cstr(app->flash_path)), (uint32_t)sz);
    }
    view_dispatcher_switch_to_view(app->view_dispatcher, NutsViewFlash);
}

bool nuts_scene_flash_on_event(void* context, SceneManagerEvent event) {
    NutsApp* app = context;
    if(event.type == SceneManagerEventTypeBack) {
        if(g_flash && g_flash->running) {
            if(!g_flash->destructive) g_flash->cancel = true;
            return true; /* keep screen open until ISP cleanly exits */
        }
        return false;
    }
    if(event.type != SceneManagerEventTypeCustom) return false;

    if(event.event == NutsEventFlashStart) {
        if(g_flash && g_flash->running) return true;
        flash_stop_worker();
        g_flash = calloc(1, sizeof(FlashCtx));
        g_flash->app = app;
        g_flash->running = true;
        g_flash->thread = furi_thread_alloc_ex("NutsFlash", 3072, flash_worker_thread, g_flash);
        furi_thread_start(g_flash->thread);
        return true;
    }

    if(event.event == NutsEventFlashDone) {
        if(g_flash && g_flash->result_ok) {
            notification_message(app->notifications, &sequence_success);
        } else {
            notification_message(app->notifications, &sequence_error);
        }
        return true;
    }

    return false;
}

void nuts_scene_flash_on_exit(void* context) {
    NutsApp* app = context;
    flash_view_set_ok_callback(app->flash_view, NULL, NULL);
    flash_stop_worker();
}
