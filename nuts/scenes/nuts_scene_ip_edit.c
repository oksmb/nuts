#include "../nuts_i.h"

static uint8_t* ip_edit_target(NutsApp* app) {
    uint8_t item = (uint8_t)scene_manager_get_scene_state(app->scene_manager, NutsSceneIpEdit);
    return item == NUTS_EDIT_PING ? app->ping_custom : np_set_addr(&app->settings, item);
}

static void nuts_scene_ip_edit_callback(void* context) {
    NutsApp* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, NutsEventIpSaved);
}

void nuts_scene_ip_edit_on_enter(void* context) {
    NutsApp* app = context;
    uint8_t item = (uint8_t)scene_manager_get_scene_state(app->scene_manager, NutsSceneIpEdit);
    ip_input_set_header(app->ip_input, item == NUTS_EDIT_PING ? "Ping" : np_set_name(item));
    ip_input_set_value(app->ip_input, ip_edit_target(app));
    ip_input_set_callback(app->ip_input, nuts_scene_ip_edit_callback, app);
    view_dispatcher_switch_to_view(app->view_dispatcher, NutsViewIpInput);
}

bool nuts_scene_ip_edit_on_event(void* context, SceneManagerEvent event) {
    NutsApp* app = context;
    if(event.type == SceneManagerEventTypeCustom && event.event == NutsEventIpSaved) {
        ip_input_get_value(app->ip_input, ip_edit_target(app));
        if(scene_manager_get_scene_state(app->scene_manager, NutsSceneIpEdit) != NUTS_EDIT_PING)
            nuts_link_settings(app);
        scene_manager_previous_scene(app->scene_manager);
        return true;
    }
    return false;
}

void nuts_scene_ip_edit_on_exit(void* context) {
    UNUSED(context);
}
