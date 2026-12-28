/* A setting that is a number: the VLAN tag. */
#include "../nuts_i.h"

static void number_edit_callback(void* context, int32_t number) {
    NutsApp* app = context;
    uint8_t item = (uint8_t)scene_manager_get_scene_state(app->scene_manager, NutsSceneNumberEdit);
    np_set_number_put(&app->settings, item, (uint16_t)number);
    view_dispatcher_send_custom_event(app->view_dispatcher, NutsEventNumber);
}

void nuts_scene_number_edit_on_enter(void* context) {
    NutsApp* app = context;
    uint8_t item = (uint8_t)scene_manager_get_scene_state(app->scene_manager, NutsSceneNumberEdit);
    uint16_t max = 0;
    np_set_is_number(item, &max);
    snprintf(app->save_name, sizeof(app->save_name), "%s, 1 to %u", np_set_name(item), max);
    number_input_set_header_text(app->number_input, app->save_name);
    number_input_set_result_callback(
        app->number_input, number_edit_callback, app, np_set_number_get(&app->settings, item), 1, max);
    view_dispatcher_switch_to_view(app->view_dispatcher, NutsViewNumberInput);
}

bool nuts_scene_number_edit_on_event(void* context, SceneManagerEvent event) {
    NutsApp* app = context;
    if(event.type != SceneManagerEventTypeCustom || event.event != NutsEventNumber) return false;
    nuts_link_settings(app);
    scene_manager_previous_scene(app->scene_manager);
    return true;
}

void nuts_scene_number_edit_on_exit(void* context) {
    UNUSED(context);
}
