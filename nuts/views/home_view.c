#include "home_view.h"

#include <furi.h>
#include <gui/elements.h>
#include <stdio.h>
#include <string.h>

struct HomeView {
    View* view;
    HomeViewCallback callback;
    void* context;
};

typedef struct {
    HomeAction selected;
    bool online;
    bool caps_valid;
    NpCaps caps;
} HomeViewModel;

static const char* const btn_labels[3] = {"Run All", "Run 1", "Settings"};

static const char* top_speed_str(uint16_t sp) {
    if(sp & NP_SPD_10000) return "10G";
    if(sp & NP_SPD_5000) return "5G";
    if(sp & NP_SPD_2500) return "2.5G";
    if(sp & NP_SPD_1000F) return "1G";
    if(sp & NP_SPD_100F) return "100M";
    return "";
}

static void home_view_draw(Canvas* canvas, void* model) {
    HomeViewModel* m = model;
    char line1[28];
    char line2[28];

    canvas_clear(canvas);

    /* Top title bar */
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 10, "nuts");
    canvas_set_font(canvas, FontSecondary);

    if(!m->online) {
        canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, "Offline");
        snprintf(line1, sizeof(line1), "No board, or a blank one");
        snprintf(line2, sizeof(line2), "Settings, Flash Board");
    } else if(!m->caps_valid) {
        canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, "Ready");
        line1[0] = 0;
        line2[0] = 0;
    } else if(!(m->caps.flags & NP_CAPS_FLAG_PRESENT)) {
        canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, "No module");
        snprintf(line1, sizeof(line1), "Insert an SFP module");
        line2[0] = 0;
    } else if(!(m->caps.flags & NP_CAPS_FLAG_READY)) {
        canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, "Starting");
        snprintf(line1, sizeof(line1), "Module found");
        line2[0] = 0;
    } else {
        const char* chip = m->caps.chipset[0] ? m->caps.chipset : "SFP";
        const char* spd = top_speed_str(m->caps.supported_speeds);
        bool chip_has_spd = strstr(chip, "10G") || strstr(chip, "5G") ||
                            strstr(chip, "2.5G") || strstr(chip, "1G");
        if(spd[0] && !chip_has_spd && strstr(chip, spd) == NULL)
            snprintf(line1, sizeof(line1), "%.10s to %s", chip, spd);
        else
            snprintf(line1, sizeof(line1), "%.19s", chip);
        canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, line1);

        if(m->caps.part[0])
            snprintf(line1, sizeof(line1), "%.16s", m->caps.part);
        else
            snprintf(line1, sizeof(line1), "Unnamed module");

        if(m->caps.caps & NP_CAP_TDR_WAVE)
            snprintf(line2, sizeof(line2), "Copper, all tests");
        else if(m->caps.flags & NP_CAPS_FLAG_OPTICAL)
            snprintf(line2, sizeof(line2),
                     (m->caps.caps & NP_CAP_DOM) ? "Optical, light readings" : "Optical");
        else if(m->caps.caps & NP_CAP_TDR_BASIC)
            snprintf(line2, sizeof(line2), "Copper, with TDR");
        else
            snprintf(line2, sizeof(line2), "Copper");
    }

    canvas_draw_line(canvas, 0, 12, 127, 12);

    /* Middle status readout */
    canvas_draw_str_aligned(canvas, 64, 24, AlignCenter, AlignBottom, line1);
    canvas_draw_str_aligned(canvas, 64, 35, AlignCenter, AlignBottom, line2);

    /* Bottom 3 side-by-side action cards */
    const int32_t y = 42;
    const int32_t h = 20;
    const int32_t w = 40;
    const int32_t xs[3] = {2, 44, 86};

    for(int i = 0; i < 3; i++) {
        bool sel = ((int)m->selected == i);
        if(sel) {
            canvas_set_color(canvas, ColorBlack);
            canvas_draw_rbox(canvas, xs[i], y, w, h, 3);
            canvas_set_color(canvas, ColorWhite);
        } else {
            canvas_set_color(canvas, ColorBlack);
            canvas_draw_rframe(canvas, xs[i], y, w, h, 3);
        }
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(
            canvas, xs[i] + w / 2, y + h / 2 + 1, AlignCenter, AlignCenter, btn_labels[i]);
    }
    canvas_set_color(canvas, ColorBlack);
}

static bool home_view_input(InputEvent* event, void* context) {
    HomeView* instance = context;
    if(event->type != InputTypeShort && event->type != InputTypeRepeat) return false;
    bool consumed = false;
    bool activate = false;
    HomeAction act = HomeActionRunAll;

    with_view_model(
        instance->view,
        HomeViewModel * m,
        {
            if(event->key == InputKeyLeft) {
                m->selected = (m->selected == 0) ? HomeActionSettings : (HomeAction)(m->selected - 1);
                consumed = true;
            } else if(event->key == InputKeyRight) {
                m->selected = (HomeAction)((m->selected + 1) % 3);
                consumed = true;
            } else if(event->key == InputKeyOk && event->type == InputTypeShort) {
                act = m->selected;
                activate = true;
                consumed = true;
            }
        },
        consumed);

    if(activate && instance->callback) instance->callback(act, instance->context);
    return consumed;
}

HomeView* home_view_alloc(void) {
    HomeView* instance = malloc(sizeof(HomeView));
    instance->callback = NULL;
    instance->context = NULL;
    instance->view = view_alloc();
    view_allocate_model(instance->view, ViewModelTypeLocking, sizeof(HomeViewModel));
    with_view_model(
        instance->view,
        HomeViewModel * m,
        { memset(m, 0, sizeof(*m)); },
        false);
    view_set_context(instance->view, instance);
    view_set_draw_callback(instance->view, home_view_draw);
    view_set_input_callback(instance->view, home_view_input);
    return instance;
}

void home_view_free(HomeView* instance) {
    furi_assert(instance);
    view_free(instance->view);
    free(instance);
}

View* home_view_get_view(HomeView* instance) {
    furi_assert(instance);
    return instance->view;
}

void home_view_set_callback(HomeView* instance, HomeViewCallback callback, void* context) {
    furi_assert(instance);
    instance->callback = callback;
    instance->context = context;
}

void home_view_set_status(HomeView* instance, bool online, bool caps_valid, const NpCaps* caps) {
    furi_assert(instance);
    with_view_model(
        instance->view,
        HomeViewModel * m,
        {
            m->online = online;
            m->caps_valid = caps_valid;
            if(caps_valid && caps) m->caps = *caps;
        },
        true);
}

void home_view_set_selected(HomeView* instance, HomeAction sel) {
    furi_assert(instance);
    with_view_model(instance->view, HomeViewModel * m, { m->selected = sel; }, true);
}

HomeAction home_view_get_selected(HomeView* instance) {
    furi_assert(instance);
    HomeAction sel = HomeActionRunAll;
    with_view_model(instance->view, HomeViewModel * m, { sel = m->selected; }, false);
    return sel;
}
