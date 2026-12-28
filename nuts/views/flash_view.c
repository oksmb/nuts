#include "flash_view.h"

#include <furi.h>
#include <gui/elements.h>
#include <stdio.h>
#include <string.h>

struct FlashView {
    View* view;
    FlashViewCallback ok_cb;
    void* context;
};

typedef struct {
    FlashViewState state;
    char line1[32];
    char line2[32];
    char line3[32];
    uint8_t pct;
} FlashViewModel;

static void flash_view_draw(Canvas* canvas, void* model) {
    FlashViewModel* m = model;
    canvas_clear(canvas);

    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 10, "Flash Board");
    canvas_draw_line(canvas, 0, 12, 127, 12);

    switch(m->state) {
    case FlashStateConfirm:
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(canvas, 64, 24, AlignCenter, AlignBottom, m->line1);
        canvas_draw_str_aligned(canvas, 64, 35, AlignCenter, AlignBottom, m->line2);
        canvas_draw_str_aligned(canvas, 64, 46, AlignCenter, AlignBottom, "Keep board on GPIO");
        elements_button_center(canvas, "Flash");
        break;

    case FlashStateBusy:
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(canvas, 64, 24, AlignCenter, AlignBottom, m->line1);
        canvas_draw_str_aligned(canvas, 64, 35, AlignCenter, AlignBottom, m->line2);
        /* Progress bar */
        canvas_draw_rframe(canvas, 6, 40, 116, 10, 2);
        if(m->pct > 0) {
            uint8_t w = (uint8_t)((uint32_t)m->pct * 112u / 100u);
            if(w > 112u) w = 112u;
            if(w > 0) canvas_draw_box(canvas, 8, 42, w, 6);
        }
        canvas_draw_str_aligned(canvas, 64, 62, AlignCenter, AlignBottom, "Do not unplug board!");
        break;

    case FlashStateDone:
        canvas_set_font(canvas, FontPrimary);
        canvas_draw_str_aligned(canvas, 64, 26, AlignCenter, AlignBottom, "Flash Complete!");
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(canvas, 64, 38, AlignCenter, AlignBottom, m->line1);
        canvas_draw_str_aligned(canvas, 64, 49, AlignCenter, AlignBottom, "Verified & rebooting");
        canvas_draw_str_aligned(canvas, 64, 62, AlignCenter, AlignBottom, "Press Back to return");
        break;

    case FlashStateError:
        canvas_set_font(canvas, FontPrimary);
        canvas_draw_str_aligned(canvas, 64, 25, AlignCenter, AlignBottom, "Flash Failed");
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(canvas, 64, 37, AlignCenter, AlignBottom, m->line1);
        if(m->line2[0])
            canvas_draw_str_aligned(canvas, 64, 47, AlignCenter, AlignBottom, m->line2);
        canvas_draw_str_aligned(canvas, 64, 62, AlignCenter, AlignBottom, "OK: Retry  Back: Exit");
        break;
    }
}

static bool flash_view_input(InputEvent* event, void* context) {
    FlashView* instance = context;
    if(event->type != InputTypeShort) return false;
    if(event->key == InputKeyOk) {
        bool allow_ok = false;
        with_view_model(
            instance->view,
            FlashViewModel * m,
            { allow_ok = (m->state == FlashStateConfirm || m->state == FlashStateError); },
            false);
        if(allow_ok && instance->ok_cb) {
            instance->ok_cb(instance->context);
            return true;
        }
    }
    return false;
}

FlashView* flash_view_alloc(void) {
    FlashView* instance = malloc(sizeof(FlashView));
    instance->view = view_alloc();
    instance->ok_cb = NULL;
    instance->context = NULL;
    view_allocate_model(instance->view, ViewModelTypeLocking, sizeof(FlashViewModel));
    view_set_context(instance->view, instance);
    view_set_draw_callback(instance->view, flash_view_draw);
    view_set_input_callback(instance->view, flash_view_input);
    return instance;
}

void flash_view_free(FlashView* instance) {
    furi_assert(instance);
    view_free(instance->view);
    free(instance);
}

View* flash_view_get_view(FlashView* instance) {
    furi_assert(instance);
    return instance->view;
}

void flash_view_set_ok_callback(FlashView* instance, FlashViewCallback cb, void* context) {
    furi_assert(instance);
    instance->ok_cb = cb;
    instance->context = context;
}

void flash_view_set_confirm(FlashView* instance, const char* filename, uint32_t size_bytes) {
    with_view_model(
        instance->view,
        FlashViewModel * m,
        {
            m->state = FlashStateConfirm;
            snprintf(m->line1, sizeof(m->line1), "%.22s", filename ? filename : "nuts.bin");
            snprintf(
                m->line2,
                sizeof(m->line2),
                "Size: %lu.%lu KB",
                (unsigned long)(size_bytes / 1024u),
                (unsigned long)(((size_bytes % 1024u) * 10u) / 1024u));
            m->line3[0] = 0;
            m->pct = 0;
        },
        true);
}

void flash_view_set_progress(
    FlashView* instance,
    const char* stage,
    const char* detail,
    uint8_t pct) {
    with_view_model(
        instance->view,
        FlashViewModel * m,
        {
            m->state = FlashStateBusy;
            snprintf(m->line1, sizeof(m->line1), "%.26s", stage ? stage : "");
            snprintf(m->line2, sizeof(m->line2), "%.26s", detail ? detail : "");
            m->pct = pct > 100u ? 100u : pct;
        },
        true);
}

void flash_view_set_done(FlashView* instance, const char* chip_name, uint32_t size_bytes) {
    with_view_model(
        instance->view,
        FlashViewModel * m,
        {
            m->state = FlashStateDone;
            snprintf(
                m->line1,
                sizeof(m->line1),
                "%.14s (%lu KB)",
                chip_name && chip_name[0] ? chip_name : "CH32V307",
                (unsigned long)((size_bytes + 512u) / 1024u));
            m->line2[0] = 0;
            m->pct = 100u;
        },
        true);
}

void flash_view_set_error(FlashView* instance, const char* err_msg) {
    const char* msg = (err_msg && err_msg[0]) ? err_msg : "Unknown error";
    with_view_model(
        instance->view,
        FlashViewModel * m,
        {
            m->state = FlashStateError;
            size_t len = strlen(msg);
            if(len <= 24u) {
                snprintf(m->line1, sizeof(m->line1), "%s", msg);
                m->line2[0] = 0;
            } else {
                /* Split cleanly near a space if possible */
                size_t split = 22u;
                for(size_t i = 22u; i > 10u; i--) {
                    if(msg[i] == ' ') {
                        split = i;
                        break;
                    }
                }
                snprintf(m->line1, sizeof(m->line1), "%.*s", (int)split, msg);
                const char* rest = msg + split;
                while(*rest == ' ') rest++;
                snprintf(m->line2, sizeof(m->line2), "%.24s", rest);
            }
        },
        true);
}
