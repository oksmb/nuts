/* Saved results: the file browser, then the text; Back goes to the browser again. */
#include "../nuts_i.h"
#include "nuts_icons.h"

#include <dialogs/dialogs.h>
#include <storage/storage.h>

#define SAVED_MAX 6144u

/* The file's columns are for a wide screen: here "Name: value", and titles in bold. */
static void saved_line(FuriString* out, const char* s, size_t n) {
    if(n && s[0] != ' ') {
        furi_string_cat_str(out, "\e#");
    } else {
        while(n && *s == ' ') s++, n--;
    }
    for(size_t i = 0; i < n; i++) {
        if(s[i] == ' ' && i + 1u < n && s[i + 1u] == ' ' && i < 16u) {
            while(i + 1u < n && s[i + 1u] == ' ') i++;
            furi_string_push_back(out, ':');
        }
        if(s[i] != '\r') furi_string_push_back(out, s[i]);
    }
    furi_string_push_back(out, '\n');
}

static bool saved_load(NutsApp* app) {
    Storage* storage = furi_record_open(RECORD_STORAGE);
    File* f = storage_file_alloc(storage);
    char* b = malloc(SAVED_MAX + 1u);
    size_t n = 0;
    bool ok = storage_file_open(f, furi_string_get_cstr(app->saved_path), FSAM_READ, FSOM_OPEN_EXISTING);
    if(ok) n = storage_file_read(f, b, SAVED_MAX);
    storage_file_close(f);
    storage_file_free(f);
    furi_record_close(RECORD_STORAGE);
    furi_string_reset(app->text);
    for(size_t from = 0, i = 0; i <= n; i++) {
        if(i < n && b[i] != '\n') continue;
        if(i < n || i > from) saved_line(app->text, b + from, i - from);
        from = i + 1u;
    }
    free(b);
    return ok && n;
}

static bool saved_browse(NutsApp* app) {
    Storage* storage = furi_record_open(RECORD_STORAGE);
    storage_simply_mkdir(storage, EXT_PATH("apps_data"));
    storage_simply_mkdir(storage, EXT_PATH("apps_data/nuts"));
    storage_simply_mkdir(storage, NUTS_SAVE_DIR);
    furi_record_close(RECORD_STORAGE);
    if(furi_string_empty(app->saved_path)) furi_string_set_str(app->saved_path, NUTS_SAVE_DIR);

    DialogsApp* dialogs = furi_record_open(RECORD_DIALOGS);
    DialogsFileBrowserOptions opts;
    dialog_file_browser_set_basic_options(&opts, NUTS_SAVE_EXT, &I_nuts_10px);
    opts.base_path = NUTS_SAVE_DIR;
    FuriString* start = furi_string_alloc_set(app->saved_path);
    bool picked = dialog_file_browser_show(dialogs, app->saved_path, start, &opts);
    furi_string_free(start);
    furi_record_close(RECORD_DIALOGS);
    if(!picked) return false;

    if(!saved_load(app)) furi_string_set_str(app->text, "Not readable");
    widget_reset(app->widget);
    widget_add_text_scroll_element(app->widget, 0, 0, 128, 64, furi_string_get_cstr(app->text));
    view_dispatcher_switch_to_view(app->view_dispatcher, NutsViewWidget);
    return true;
}

void nuts_scene_saved_on_enter(void* context) {
    NutsApp* app = context;
    if(!saved_browse(app)) scene_manager_previous_scene(app->scene_manager);
}

bool nuts_scene_saved_on_event(void* context, SceneManagerEvent event) {
    NutsApp* app = context;
    return event.type == SceneManagerEventTypeBack && saved_browse(app);
}

void nuts_scene_saved_on_exit(void* context) {
    NutsApp* app = context;
    widget_reset(app->widget);
    furi_string_reset(app->text);
}
