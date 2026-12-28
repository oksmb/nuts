#include "ip_input.h"

#include <furi.h>
#include <gui/elements.h>

struct IpInput {
    View* view;
    IpInputCallback callback;
    void* context;
};

typedef struct {
    const char* header;
    uint8_t ip[4];
    uint8_t selected;
} IpInputModel;

static void ip_input_draw(Canvas* canvas, void* model) {
    IpInputModel* m = model;
    char buf[4];
    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 11, AlignCenter, AlignBottom, m->header ? m->header : "");

    /* four boxes, 27 px wide, dots in between */
    for(uint8_t i = 0; i < 4; i++) {
        int32_t x = 4 + i * 31;
        snprintf(buf, sizeof(buf), "%u", m->ip[i]);
        if(i == m->selected) {
            elements_slightly_rounded_box(canvas, x, 20, 27, 16);
            canvas_invert_color(canvas);
            canvas_draw_str_aligned(canvas, x + 13, 32, AlignCenter, AlignBottom, buf);
            canvas_invert_color(canvas);
            /* little arrows above and below the active octet */
            canvas_draw_line(canvas, x + 11, 18, x + 13, 16);
            canvas_draw_line(canvas, x + 13, 16, x + 15, 18);
            canvas_draw_line(canvas, x + 11, 38, x + 13, 40);
            canvas_draw_line(canvas, x + 13, 40, x + 15, 38);
        } else {
            elements_slightly_rounded_frame(canvas, x, 20, 27, 16);
            canvas_draw_str_aligned(canvas, x + 13, 32, AlignCenter, AlignBottom, buf);
        }
        if(i < 3) canvas_draw_box(canvas, x + 28, 33, 2, 2);
    }
    elements_button_center(canvas, "Save");
}

static bool ip_input_input(InputEvent* event, void* context) {
    IpInput* instance = context;
    bool consumed = false;
    bool save = false;
    if(event->type != InputTypeShort && event->type != InputTypeRepeat) return false;
    int step = event->type == InputTypeRepeat ? 10 : 1;
    with_view_model(
        instance->view,
        IpInputModel * m,
        {
            switch(event->key) {
            case InputKeyLeft:
                m->selected = (uint8_t)((m->selected + 3) % 4);
                consumed = true;
                break;
            case InputKeyRight:
                m->selected = (uint8_t)((m->selected + 1) % 4);
                consumed = true;
                break;
            case InputKeyUp:
                m->ip[m->selected] = (uint8_t)(m->ip[m->selected] + step);
                consumed = true;
                break;
            case InputKeyDown:
                m->ip[m->selected] = (uint8_t)(m->ip[m->selected] - step);
                consumed = true;
                break;
            case InputKeyOk:
                if(event->type == InputTypeShort) {
                    save = true;
                    consumed = true;
                }
                break;
            default:
                break;
            }
        },
        consumed);
    if(save && instance->callback) instance->callback(instance->context);
    return consumed;
}

IpInput* ip_input_alloc(void) {
    IpInput* instance = malloc(sizeof(IpInput));
    instance->view = view_alloc();
    view_allocate_model(instance->view, ViewModelTypeLocking, sizeof(IpInputModel));
    view_set_context(instance->view, instance);
    view_set_draw_callback(instance->view, ip_input_draw);
    view_set_input_callback(instance->view, ip_input_input);
    return instance;
}

void ip_input_free(IpInput* instance) {
    furi_assert(instance);
    view_free(instance->view);
    free(instance);
}

View* ip_input_get_view(IpInput* instance) {
    furi_assert(instance);
    return instance->view;
}

void ip_input_set_header(IpInput* instance, const char* header) {
    with_view_model(instance->view, IpInputModel * m, { m->header = header; }, true);
}

void ip_input_set_value(IpInput* instance, const uint8_t ip[4]) {
    with_view_model(
        instance->view,
        IpInputModel * m,
        {
            memcpy(m->ip, ip, 4);
            m->selected = 0;
        },
        true);
}

void ip_input_get_value(IpInput* instance, uint8_t ip[4]) {
    with_view_model(instance->view, IpInputModel * m, { memcpy(ip, m->ip, 4); }, false);
}

void ip_input_set_callback(IpInput* instance, IpInputCallback callback, void* context) {
    instance->callback = callback;
    instance->context = context;
}
