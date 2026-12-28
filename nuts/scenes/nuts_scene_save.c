/* The name to save a result under. After "rack2_port14" it suggests "rack2_port15". */
#include "../nuts_i.h"
#include "../proto/nuts_report.h"

#include <gui/modules/validators.h>
#include <storage/storage.h>

static ValidatorIsFile* validator;
static char suggested[NUTS_NAME_MAX]; /* the name made of the date: nothing to count on from */

static bool name_exists(const char* name) {
    FuriString* path = furi_string_alloc();
    nuts_save_path(path, name);
    Storage* storage = furi_record_open(RECORD_STORAGE);
    bool there = storage_file_exists(storage, furi_string_get_cstr(path));
    furi_record_close(RECORD_STORAGE);
    furi_string_free(path);
    return there;
}

static void save_name_callback(void* context) {
    NutsApp* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, NutsEventSaved);
}

void nuts_scene_save_on_enter(void* context) {
    NutsApp* app = context;
    bool dated = !app->save_last[0];
    if(dated) {
        const DateTime* d = &app->started;
        uint8_t task = (uint8_t)scene_manager_get_scene_state(app->scene_manager, NutsSceneRun);
        snprintf(app->save_name, sizeof(app->save_name), "%.12s %02u-%02u %02u.%02u", np_task_name(task), d->month % 100u, d->day % 100u, d->hour % 100u, d->minute % 100u);
        strlcpy(suggested, app->save_name, sizeof(suggested));
        if(name_exists(app->save_name)) strlcat(app->save_name, " 2", sizeof(app->save_name));
    } else {
        strlcpy(app->save_name, app->save_last, sizeof(app->save_name));
    }
    for(int i = 0; i < 100 && name_exists(app->save_name); i++)
        if(!np_next_name(app->save_name, sizeof(app->save_name))) break;
    validator = validator_is_file_alloc_init(NUTS_SAVE_DIR, NUTS_SAVE_EXT, "");
    text_input_set_header_text(app->text_input, "Save as");
    text_input_set_validator(app->text_input, validator_is_file_callback, validator);
    text_input_set_result_callback(
        app->text_input, save_name_callback, app, app->save_name, sizeof(app->save_name), dated);
    view_dispatcher_switch_to_view(app->view_dispatcher, NutsViewTextInput);
}

bool nuts_scene_save_on_event(void* context, SceneManagerEvent event) {
    NutsApp* app = context;
    if(event.type != SceneManagerEventTypeCustom || event.event != NutsEventSaved) return false;
    uint8_t task = (uint8_t)scene_manager_get_scene_state(app->scene_manager, NutsSceneRun);
    bool ok = nuts_save(app, app->save_name, task, app->done.result);
    size_t n = strlen(suggested);
    if(ok && (!n || strncmp(app->save_name, suggested, n) != 0))
        strlcpy(app->save_last, app->save_name, sizeof(app->save_last));
    notification_message(app->notifications, ok ? &sequence_success : &sequence_error);
    scene_manager_previous_scene(app->scene_manager);
    result_view_toast(app->result_view, ok ? "Saved" : "Not saved: SD card?");
    return true;
}

void nuts_scene_save_on_exit(void* context) {
    NutsApp* app = context;
    text_input_reset(app->text_input);
    validator_is_file_free(validator);
    validator = NULL;
}
