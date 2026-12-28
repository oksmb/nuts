/* Idle Home screen: 3 side-by-side options (Run All | Run 1 | Settings). */
#include "../nuts_i.h"

static void start_home_callback(HomeAction action, void* context) {
    NutsApp* app = context;
    uint32_t evt = action == HomeActionRunAll ? NutsEventHomeRunAll :
                   action == HomeActionRunOne ? NutsEventHomeRun1 :
                                                NutsEventHomeSettings;
    view_dispatcher_send_custom_event(app->view_dispatcher, evt);
}

static void start_refresh(NutsApp* app) {
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    bool valid = app->caps_valid;
    NpCaps c = app->caps;
    furi_mutex_release(app->mutex);
    home_view_set_status(app->home_view, app->online, valid, &c);
}

void nuts_scene_start_on_enter(void* context) {
    NutsApp* app = context;
    HomeAction sel = (HomeAction)scene_manager_get_scene_state(app->scene_manager, NutsSceneStart);
    if(sel > HomeActionSettings) sel = HomeActionRunAll;
    home_view_set_selected(app->home_view, sel);
    home_view_set_callback(app->home_view, start_home_callback, app);
    start_refresh(app);
    if(app->online) nuts_link_send(app, NP_CMD_CAPS, NULL, 0);
    view_dispatcher_switch_to_view(app->view_dispatcher, NutsViewHome);
}

bool nuts_scene_start_on_event(void* context, SceneManagerEvent event) {
    NutsApp* app = context;
    if(event.type == SceneManagerEventTypeTick) {
        start_refresh(app);
        return true;
    }
    if(event.type != SceneManagerEventTypeCustom) return false;

    switch(event.event) {
    case NutsEventCaps:
        start_refresh(app);
        return true;
    case NutsEventHomeRunAll:
        scene_manager_set_scene_state(app->scene_manager, NutsSceneStart, HomeActionRunAll);
        scene_manager_set_scene_state(app->scene_manager, NutsSceneRun, NpTaskRunAll);
        scene_manager_next_scene(app->scene_manager, NutsSceneRun);
        return true;
    case NutsEventHomeRun1:
        scene_manager_set_scene_state(app->scene_manager, NutsSceneStart, HomeActionRunOne);
        scene_manager_next_scene(app->scene_manager, NutsSceneRun1);
        return true;
    case NutsEventHomeSettings:
        scene_manager_set_scene_state(app->scene_manager, NutsSceneStart, HomeActionSettings);
        scene_manager_next_scene(app->scene_manager, NutsSceneSettings);
        return true;
    default:
        return false;
    }
}

void nuts_scene_start_on_exit(void* context) {
    NutsApp* app = context;
    scene_manager_set_scene_state(
        app->scene_manager, NutsSceneStart, (uint32_t)home_view_get_selected(app->home_view));
}
