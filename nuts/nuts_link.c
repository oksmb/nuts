/* UART link to the Nuts board: power, reset, framing, receive thread. */
#include "nuts_i.h"
#include "wch_isp.h"

#include <power/power_service/power.h>

#define TAG "NutsLink"

/* Flipper header pins */
#define PIN_BOARD_BOOT0 (&gpio_ext_pb2) /* pin 6: high = co-processor boot loader */
#define PIN_BOARD_NRST  (&gpio_ext_pc3) /* pin 7: low = reset */

static void nuts_link_rx_isr(FuriHalSerialHandle* handle, FuriHalSerialRxEvent event, void* ctx) {
    NutsApp* app = ctx;
    if(event & FuriHalSerialRxEventData) {
        uint8_t byte = furi_hal_serial_async_rx(handle);
        furi_stream_buffer_send(app->rx_stream, &byte, 1, 0);
    }
}

static void nuts_link_handle(NutsApp* app, uint8_t type, const uint8_t* payload, size_t len) {
    switch(type) {
    case NP_EVT_HELLO:
        if(len >= sizeof(NpHello)) {
            const NpHello* h = (const NpHello*)payload;
            bool was_online = app->online;
            memcpy(app->board_fw, h->fw, sizeof(h->fw));
            app->board_fw[sizeof(h->fw)] = 0;
            app->online = h->proto == NP_VERSION;
            if(app->online && (!was_online || !app->caps_valid)) {
                nuts_link_send(app, NP_CMD_CAPS, NULL, 0);
                if(!was_online) nuts_link_send(app, NP_CMD_GET_SETTINGS, NULL, 0);
            }
        }
        break;
    case NP_EVT_CAPS:
        if(len == sizeof(NpCaps)) {
            furi_mutex_acquire(app->mutex, FuriWaitForever);
            bool changed = !app->caps_valid || memcmp(&app->caps, payload, sizeof(NpCaps)) != 0;
            if(changed) {
                memcpy(&app->caps, payload, sizeof(NpCaps));
                app->caps_valid = true;
            }
            furi_mutex_release(app->mutex);
            if(changed) view_dispatcher_send_custom_event(app->view_dispatcher, NutsEventCaps);
        }
        break;
    case NP_EVT_SETTINGS:
        if(len != sizeof(NpSettings)) break;
        if(!((const NpSettings*)payload)->stored || app->settings_mine) {
            /* a board nobody has set up yet, or changes made here without it */
            app->settings_mine = false;
            nuts_link_send(app, NP_CMD_SET_SETTINGS, &app->settings, sizeof(NpSettings));
            payload = (const uint8_t*)&app->settings; /* and the file says so */
        }
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        memcpy(&app->settings_in, payload, sizeof(NpSettings));
        furi_mutex_release(app->mutex);
        view_dispatcher_send_custom_event(app->view_dispatcher, NutsEventSettings);
        break;
    case NP_EVT_PAGE:
        if(len == sizeof(NpPage)) {
            const NpPage* pg = (const NpPage*)payload;
            furi_mutex_acquire(app->mutex, FuriWaitForever);
            if(app->pages && pg->page_idx < NUTS_MAX_PAGES) {
                memcpy(&app->pages[pg->page_idx], pg, sizeof(NpPage));
                app->pages[pg->page_idx].title[sizeof(pg->title) - 1u] = 0;
                app->pages[pg->page_idx].body[NP_PAGE_BODY_MAX - 1u] = 0;
                uint8_t total = pg->page_total <= NUTS_MAX_PAGES ? pg->page_total : NUTS_MAX_PAGES;
                if(total > app->page_count) app->page_count = total;
                if(pg->page_idx + 1u > app->page_count) app->page_count = (uint8_t)(pg->page_idx + 1u);
            }
            furi_mutex_release(app->mutex);
            app->heard_tick = furi_get_tick();
        app->task_heard = true;
            view_dispatcher_send_custom_event(app->view_dispatcher, NutsEventResult);
        }
        break;
    case NP_EVT_REPORT:
        if(len > NP_REPORT_MAX) break;
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        memcpy(app->report, payload, len);
        app->report[len] = 0;
        app->res_view = NpViewText;
        furi_mutex_release(app->mutex);
        app->heard_tick = furi_get_tick();
        app->task_heard = true;
        view_dispatcher_send_custom_event(app->view_dispatcher, NutsEventResult);
        break;
    case NP_EVT_DONE:
        if(len != sizeof(NpDone)) break;
        /* a test left a moment ago: this one has not said anything yet */
        if(!app->task_heard && ((const NpDone*)payload)->result == NpResultStopped) break;
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        memcpy(&app->done, payload, sizeof(NpDone));
        furi_mutex_release(app->mutex);
        app->heard_tick = furi_get_tick();
        app->task_heard = true;
        view_dispatcher_send_custom_event(app->view_dispatcher, NutsEventDone);
        break;
    default: {
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        uint8_t v = np_results_take(app->res, type, payload, len);
        if(v < NpViewCount) app->res_view = v;
        furi_mutex_release(app->mutex);
        if(v >= NpViewCount) break;
        app->heard_tick = furi_get_tick();
        app->task_heard = true;
        view_dispatcher_send_custom_event(app->view_dispatcher, NutsEventResult);
        break;
    }
    }
}

static int32_t nuts_link_rx_thread(void* ctx) {
    NutsApp* app = ctx;
    NpDecoder* dec = malloc(sizeof(NpDecoder));
    np_decoder_init(dec);
    uint8_t buf[64];
    while(app->rx_run) {
        size_t n = furi_stream_buffer_receive(app->rx_stream, buf, sizeof(buf), 50);
        for(size_t i = 0; i < n; i++) {
            uint8_t type;
            const uint8_t* payload;
            size_t len;
            if(np_decode(dec, buf[i], &type, &payload, &len))
                nuts_link_handle(app, type, payload, len);
        }
    }
    free(dec);
    return 0;
}

void nuts_link_send(NutsApp* app, uint8_t type, const void* payload, size_t len) {
    uint8_t frame[2 * (sizeof(NpStart) + sizeof(NpSettings)) + 8]; /* the longest, all escaped */
    size_t n = np_encode(frame, sizeof(frame), type, payload, len);
    if(n && app->serial) furi_hal_serial_tx(app->serial, frame, n);
}

void nuts_link_settings(NutsApp* app) {
    app->settings.stored = 1;
    app->settings_mine = !app->online;
    if(app->online) nuts_link_send(app, NP_CMD_SET_SETTINGS, &app->settings, sizeof(NpSettings));
    nuts_settings_save(&app->settings, app->settings_mine);
}

void nuts_link_preview(NutsApp* app) {
    NpLedCfg lc = {.boot_anim = app->settings.boot_anim, .flags = NP_LED_FLAG_PREVIEW};
    nuts_link_send(app, NP_CMD_LED_CFG, &lc, sizeof(lc));
}

static void nuts_link_send_start(NutsApp* app) {
    NpStart st = {.task = app->task, .cfg = app->settings.cfg};
    nuts_link_send(app, NP_CMD_START, &st, sizeof(st));
}

void nuts_link_start(NutsApp* app, uint8_t task) {
    app->task = task;
    app->task_tick = furi_get_tick();
    app->task_heard = false;
    app->task_resent = false;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    app->res->have = 0;
    app->res_view = NpViewText;
    app->report[0] = 0;
    app->page_count = 0;
    furi_mutex_release(app->mutex);
    nuts_link_send_start(app);
}

void nuts_link_stop(NutsApp* app) {
    app->task = NpTaskNone;
    nuts_link_send(app, NP_CMD_STOP, NULL, 0);
}

bool nuts_link_tick(NutsApp* app) {
    /* HELLO every 2 s also tells a USB-powered board that a Flipper is
     * attached, so it does not start acting as a remote peer on its own */
    uint32_t now = furi_get_tick();
    if(!app->online || now - app->hello_tick >= 2000) {
        app->hello_tick = now;
        nuts_link_send(app, NP_CMD_HELLO, NULL, 0);
    }
    if(app->task == NpTaskNone || app->task_heard) return true;
    uint32_t waited = furi_get_tick() - app->task_tick;
    if(waited > 1500 && !app->task_resent && app->online) {
        /* the start command may have been lost while the board was booting */
        app->task_resent = true;
        nuts_link_send_start(app);
    }
    return waited < 8000;
}

void nuts_link_open(NutsApp* app) {
    /* the UART pins are normally owned by the expansion module service */
    app->expansion = furi_record_open(RECORD_EXPANSION);
    expansion_disable(app->expansion);

    furi_hal_gpio_write(PIN_BOARD_BOOT0, false);
    furi_hal_gpio_init(PIN_BOARD_BOOT0, GpioModeOutputPushPull, GpioPullNo, GpioSpeedLow);
    furi_hal_gpio_write(PIN_BOARD_NRST, true); /* released (open drain) */
    furi_hal_gpio_init(PIN_BOARD_NRST, GpioModeOutputOpenDrain, GpioPullNo, GpioSpeedLow);

    app->rx_stream = furi_stream_buffer_alloc(2048, 1);
    app->serial = furi_hal_serial_control_acquire(FuriHalSerialIdUsart);
    furi_check(app->serial);
    furi_hal_serial_init(app->serial, NP_BAUD);
    app->rx_run = true;
    app->rx_thread = furi_thread_alloc_ex("NutsLinkRx", 2048, nuts_link_rx_thread, app);
    furi_thread_start(app->rx_thread);
    furi_hal_serial_async_rx_start(app->serial, nuts_link_rx_isr, app, false);

    /* A board with USB-C power plugged in is already running: if it answers,
     * leave the Flipper's 5 V output off and save its battery. */
    app->online = false;
    app->usb_powered = false;
    for(int i = 0; i < 3 && !app->online; i++) {
        nuts_link_send(app, NP_CMD_HELLO, NULL, 0);
        furi_delay_ms(100);
    }
    app->usb_powered = app->online;

    Power* power = furi_record_open(RECORD_POWER);
    app->otg_was_on = power_is_otg_enabled(power);
    if(!app->otg_was_on && !app->usb_powered) power_enable_otg(power, true);
    furi_record_close(RECORD_POWER);

    /* fresh start either way: hold reset while the supply settles */
    furi_hal_gpio_write(PIN_BOARD_NRST, false);
    furi_delay_ms(50);
    app->online = false;
    furi_hal_gpio_write(PIN_BOARD_NRST, true); /* release reset: board boots and says hello */
}

void nuts_link_close(NutsApp* app) {
    nuts_link_send(app, NP_CMD_STOP, NULL, 0);
    furi_hal_serial_tx_wait_complete(app->serial);

    furi_hal_serial_async_rx_stop(app->serial);
    if(app->rx_thread) {
        app->rx_run = false;
        furi_thread_join(app->rx_thread);
        furi_thread_free(app->rx_thread);
        app->rx_thread = NULL;
    }
    furi_hal_serial_deinit(app->serial);
    furi_hal_serial_control_release(app->serial);
    app->serial = NULL;
    furi_stream_buffer_free(app->rx_stream);

    /* board off: 5 V pin back to how we found it, pins released */
    if(!app->otg_was_on && !app->usb_powered) {
        Power* power = furi_record_open(RECORD_POWER);
        power_enable_otg(power, false);
        furi_record_close(RECORD_POWER);
    }
    furi_hal_gpio_init(PIN_BOARD_NRST, GpioModeAnalog, GpioPullNo, GpioSpeedLow);
    furi_hal_gpio_init(PIN_BOARD_BOOT0, GpioModeAnalog, GpioPullNo, GpioSpeedLow);

    expansion_enable(app->expansion);
    furi_record_close(RECORD_EXPANSION);
}

void nuts_link_isp_flush(NutsApp* app) {
    uint8_t dump[32];
    while(furi_stream_buffer_receive(app->rx_stream, dump, sizeof(dump), 0) > 0) {
    }
}

void nuts_link_isp_enter(NutsApp* app) {
    app->isp_active = true;
    app->online = false;
    app->caps_valid = false;
    app->task = NpTaskNone;

    /* Pause normal SLIP RX thread; ISR keeps feeding rx_stream for raw ISP reads. */
    if(app->rx_thread) {
        app->rx_run = false;
        furi_thread_join(app->rx_thread);
        furi_thread_free(app->rx_thread);
        app->rx_thread = NULL;
    }

    /* Ensure the board has 5V power (blank boards didn't answer HELLO on open,
     * so OTG is normally already on, but re-check in case USB was unplugged). */
    if(!app->usb_powered) {
        Power* power = furi_record_open(RECORD_POWER);
        if(!power_is_otg_enabled(power)) power_enable_otg(power, true);
        furi_record_close(RECORD_POWER);
    }

    furi_hal_serial_set_br(app->serial, WCH_ISP_BAUD);

    /* Assert BOOT0=HIGH, pulse NRST LOW -> HIGH to enter CH32V307 ROM bootloader */
    furi_hal_gpio_write(PIN_BOARD_BOOT0, true);
    furi_delay_ms(10);
    furi_hal_gpio_write(PIN_BOARD_NRST, false);
    furi_delay_ms(60);
    furi_hal_gpio_write(PIN_BOARD_NRST, true);
    furi_delay_ms(100);
    nuts_link_isp_flush(app);
}

void nuts_link_isp_tx(NutsApp* app, const uint8_t* data, size_t len) {
    if(!app->serial || !len) return;
    furi_hal_serial_tx(app->serial, data, len);
    furi_hal_serial_tx_wait_complete(app->serial);
}

bool nuts_link_isp_rx_byte(NutsApp* app, uint8_t* out, uint32_t timeout_ms) {
    return furi_stream_buffer_receive(
               app->rx_stream, out, 1, furi_ms_to_ticks(timeout_ms)) == 1;
}

void nuts_link_isp_exit(NutsApp* app) {
    /* Drop BOOT0=LOW and hold NRST while switching UART back to NP_BAUD */
    furi_hal_gpio_write(PIN_BOARD_BOOT0, false);
    furi_delay_ms(10);
    furi_hal_gpio_write(PIN_BOARD_NRST, false);
    furi_hal_serial_set_br(app->serial, NP_BAUD);
    nuts_link_isp_flush(app);

    if(!app->rx_thread) {
        app->rx_run = true;
        app->rx_thread = furi_thread_alloc_ex("NutsLinkRx", 2048, nuts_link_rx_thread, app);
        furi_thread_start(app->rx_thread);
    }

    furi_delay_ms(50);
    app->online = false;
    app->caps_valid = false;
    furi_hal_gpio_write(PIN_BOARD_NRST, true); /* boot new firmware */
    app->isp_active = false;
}
