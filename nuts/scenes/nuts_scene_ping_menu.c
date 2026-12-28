#include "../nuts_i.h"

typedef enum {
    PingGateway,
    PingDns,
    PingGoogle,
    PingCloudflare,
    PingCustom,
    PingEditCustom,
} PingIndex;

static void nuts_scene_ping_menu_callback(void* context, uint32_t index) {
    NutsApp* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, index);
}

void nuts_scene_ping_menu_on_enter(void* context) {
    NutsApp* app = context;
    Submenu* submenu = app->submenu;
    const uint8_t* t = app->ping_custom;

    submenu_set_header(submenu, "Ping");
    submenu_add_item(submenu, "Gateway", PingGateway, nuts_scene_ping_menu_callback, app);
    submenu_add_item(submenu, "DNS Server", PingDns, nuts_scene_ping_menu_callback, app);
    submenu_add_item(submenu, "8.8.8.8", PingGoogle, nuts_scene_ping_menu_callback, app);
    submenu_add_item(submenu, "1.1.1.1", PingCloudflare, nuts_scene_ping_menu_callback, app);
    furi_string_printf(app->text, "%u.%u.%u.%u", t[0], t[1], t[2], t[3]);
    submenu_add_item(
        submenu, furi_string_get_cstr(app->text), PingCustom, nuts_scene_ping_menu_callback, app);
    submenu_add_item(
        submenu, "Other Address", PingEditCustom, nuts_scene_ping_menu_callback, app);
    submenu_set_selected_item(
        submenu, scene_manager_get_scene_state(app->scene_manager, NutsScenePingMenu));
    view_dispatcher_switch_to_view(app->view_dispatcher, NutsViewSubmenu);
}

bool nuts_scene_ping_menu_on_event(void* context, SceneManagerEvent event) {
    NutsApp* app = context;
    if(event.type != SceneManagerEventTypeCustom) return false;
    static const uint8_t google[4] = {8, 8, 8, 8};
    static const uint8_t cloudflare[4] = {1, 1, 1, 1};

    scene_manager_set_scene_state(app->scene_manager, NutsScenePingMenu, event.event);
    switch(event.event) {
    case PingGateway:
        memset(app->settings.cfg.ping_dst, 0, 4); /* 0.0.0.0 = gateway of the current config */
        break;
    case PingDns:
        /* resolved once the configuration is known */
        memset(app->settings.cfg.ping_dst, 0xFF, 4);
        break;
    case PingGoogle:
        memcpy(app->settings.cfg.ping_dst, google, 4);
        break;
    case PingCloudflare:
        memcpy(app->settings.cfg.ping_dst, cloudflare, 4);
        break;
    case PingCustom:
        memcpy(app->settings.cfg.ping_dst, app->ping_custom, 4);
        break;
    case PingEditCustom:
        scene_manager_set_scene_state(app->scene_manager, NutsSceneIpEdit, NUTS_EDIT_PING);
        scene_manager_next_scene(app->scene_manager, NutsSceneIpEdit);
        return true;
    default:
        return false;
    }
    nuts_link_settings(app);
    scene_manager_set_scene_state(app->scene_manager, NutsSceneRun, NpTaskPing);
    scene_manager_next_scene(app->scene_manager, NutsSceneRun);
    return true;
}

void nuts_scene_ping_menu_on_exit(void* context) {
    NutsApp* app = context;
    submenu_reset(app->submenu);
}
