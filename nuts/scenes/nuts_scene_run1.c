/* Capability-filtered Run 1 menu: only shows tests the inserted SFP supports. */
#include "../nuts_i.h"

static void run1_callback(void* context, uint32_t index) {
    NutsApp* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, index);
}

static void run1_populate(NutsApp* app, bool preserve_sel) {
    Submenu* submenu = app->submenu;
    uint32_t sel = preserve_sel ? submenu_get_selected_item(submenu) :
                                  scene_manager_get_scene_state(app->scene_manager, NutsSceneRun1);
    submenu_reset(submenu);

    furi_mutex_acquire(app->mutex, FuriWaitForever);
    bool have_caps = app->caps_valid && (app->caps.flags & NP_CAPS_FLAG_READY);
    uint32_t allow = have_caps ? app->caps.allowed_tests : 0xFFFFFFFFu;
    furi_mutex_release(app->mutex);

    submenu_set_header(submenu, "Run 1");

    for(uint32_t i = 0; i < NP_TEST_ITEMS; i++)
        if(!np_tests[i].bit || (allow & np_tests[i].bit))
            submenu_add_item(submenu, np_task_name(np_tests[i].task), i, run1_callback, app);

    submenu_set_selected_item(submenu, sel);
}

void nuts_scene_run1_on_enter(void* context) {
    NutsApp* app = context;
    run1_populate(app, false);
    if(app->online && !app->caps_valid) nuts_link_send(app, NP_CMD_CAPS, NULL, 0);
    view_dispatcher_switch_to_view(app->view_dispatcher, NutsViewSubmenu);
}

bool nuts_scene_run1_on_event(void* context, SceneManagerEvent event) {
    NutsApp* app = context;
    if(event.type != SceneManagerEventTypeCustom) return false;
    if(event.event == NutsEventCaps) {
        run1_populate(app, true);
        return true;
    }

    if(event.event >= NP_TEST_ITEMS) return false;
    scene_manager_set_scene_state(app->scene_manager, NutsSceneRun1, event.event);
    uint8_t task = np_tests[event.event].task;
    scene_manager_set_scene_state(app->scene_manager, NutsSceneRun, task);
    scene_manager_next_scene(app->scene_manager, task == NpTaskPing ? NutsScenePingMenu : NutsSceneRun);
    return true;
}

void nuts_scene_run1_on_exit(void* context) {
    NutsApp* app = context;
    submenu_reset(app->submenu);
}
