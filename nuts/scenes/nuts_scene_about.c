#include "../nuts_i.h"

void nuts_scene_about_on_enter(void* context) {
    NutsApp* app = context;
    furi_string_printf(
        app->text,
        "\e#nuts %s\n"
        "Ethernet and fiber\n"
        "cable tester.\n"
        "Board: %s%s\n\n"
        "\e#Reading results\n"
        "Scales run from good\n"
        "(thick) over fair\n"
        "(dotted) to poor (thin),\n"
        "by what healthy and\n"
        "faulty cables read.\n\n"
        "\e#Keys\n"
        "Up/Down: more of a\n"
        "result. Left/Right:\n"
        "Run All's pages.\n"
        "OK: stop, or run again.\n"
        "Hold OK: save the result.\n"
        "Settings, Saved Results\n"
        "shows them again.\n\n"
        "github.com/oksmb/nuts",
        NUTS_VERSION,
        app->online ? "fw " : "not detected",
        app->online ? app->board_fw : "");
    widget_add_text_scroll_element(app->widget, 0, 0, 128, 64, furi_string_get_cstr(app->text));
    view_dispatcher_switch_to_view(app->view_dispatcher, NutsViewWidget);
}

bool nuts_scene_about_on_event(void* context, SceneManagerEvent event) {
    UNUSED(context);
    UNUSED(event);
    return false;
}

void nuts_scene_about_on_exit(void* context) {
    NutsApp* app = context;
    widget_reset(app->widget);
}
