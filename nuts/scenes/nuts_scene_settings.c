/* The settings, from the table both screens share, then the tools. */
#include "../nuts_i.h"

enum {
    SettingsRunAll = NpSetCount,
    SettingsSaved,
    SettingsSelfTest,
    SettingsBringup,
    SettingsFlashFw, /* tools/flipper.py counts on it being the last but one */
    SettingsAbout,
    SettingsCount,
};

static void settings_show(NutsApp* app, VariableItem* item, uint8_t i) {
    char b[20];
    const uint8_t* a = np_set_addr(&app->settings, i);
    if(i == NpSetMask)
        snprintf(b, sizeof(b), "/%u", nuts_mask_to_prefix(a));
    else
        np_set_text(&app->settings, i, b, sizeof(b));
    variable_item_set_current_value_text(item, b);
}

static void settings_changed(VariableItem* item) {
    NutsApp* app = variable_item_get_context(item);
    uint8_t i = variable_item_list_get_selected_item_index(app->var_list);
    app->settings_mine = true; /* a board that connects meanwhile does not undo it */
    uint8_t v = variable_item_get_current_value_index(item);
    if(np_set_is_number(i, NULL))
        np_set_number_put(&app->settings, i, v ? app->number_was : 0);
    else
        np_set_pick(&app->settings, i, v);
    settings_show(app, item, i);
    if(i == NpSetBootAnim) nuts_link_preview(app);
    if(i == NpSetBright) nuts_link_settings(app); /* to be seen at once */
}

static void settings_enter_callback(void* context, uint32_t index) {
    NutsApp* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, index);
}

static void settings_populate(NutsApp* app) {
    static const char* const tool[SettingsCount - NpSetCount] = {
        "Run All Tests", "Saved Results", "Self Test", "Bring-up Test", "Flash Board", "About"};
    VariableItemList* list = app->var_list;
    variable_item_list_reset(list);
    for(uint8_t i = 0; i < NpSetCount; i++) {
        uint8_t n = np_set_choices(i), at = n ? np_set_index(&app->settings, i) : 0;
        if(np_set_is_number(i, NULL) && np_set_number_get(&app->settings, i)) {
            /* none or this one: the number pad takes no 0 */
            app->number_was = np_set_number_get(&app->settings, i);
            n = 2;
            at = 1;
        }
        VariableItem* item =
            variable_item_list_add(list, np_set_name(i), n ? n : 1, n ? settings_changed : NULL, app);
        if(n) variable_item_set_current_value_index(item, at);
        settings_show(app, item, i);
    }
    for(uint8_t i = NpSetCount; i < SettingsCount; i++)
        variable_item_list_add(list, tool[i - NpSetCount], 1, NULL, app);
    variable_item_list_set_enter_callback(list, settings_enter_callback, app);
    variable_item_list_set_selected_item(
        list, scene_manager_get_scene_state(app->scene_manager, NutsSceneSettings));
}

void nuts_scene_settings_on_enter(void* context) {
    NutsApp* app = context;
    settings_populate(app);
    view_dispatcher_switch_to_view(app->view_dispatcher, NutsViewVarList);
}

bool nuts_scene_settings_on_event(void* context, SceneManagerEvent event) {
    NutsApp* app = context;
    if(event.type != SceneManagerEventTypeCustom) return false;
    if(event.event == NutsEventSettings) { /* changed at the terminal meanwhile */
        scene_manager_set_scene_state(
            app->scene_manager, NutsSceneSettings, variable_item_list_get_selected_item_index(app->var_list));
        settings_populate(app);
        return true;
    }
    if(event.event >= SettingsCount) return false;
    scene_manager_set_scene_state(app->scene_manager, NutsSceneSettings, event.event);
    switch(event.event) {
    case NpSetBootAnim:
        nuts_link_preview(app);
        return true;
    case SettingsRunAll:
        scene_manager_next_scene(app->scene_manager, NutsSceneRunAllTests);
        return true;
    case SettingsSaved:
        scene_manager_next_scene(app->scene_manager, NutsSceneSaved);
        return true;
    case SettingsSelfTest:
    case SettingsBringup:
        scene_manager_set_scene_state(
            app->scene_manager, NutsSceneRun, event.event == SettingsSelfTest ? NpTaskSelfTest : NpTaskBringup);
        scene_manager_next_scene(app->scene_manager, NutsSceneRun);
        return true;
    case SettingsFlashFw:
        scene_manager_next_scene(app->scene_manager, NutsSceneFlash);
        return true;
    case SettingsAbout:
        scene_manager_next_scene(app->scene_manager, NutsSceneAbout);
        return true;
    default:
        if(np_set_is_number((uint8_t)event.event, NULL)) {
            scene_manager_set_scene_state(app->scene_manager, NutsSceneNumberEdit, event.event);
            scene_manager_next_scene(app->scene_manager, NutsSceneNumberEdit);
            return true;
        }
        if(!np_set_addr(&app->settings, (uint8_t)event.event)) return false;
        scene_manager_set_scene_state(app->scene_manager, NutsSceneIpEdit, event.event);
        scene_manager_next_scene(app->scene_manager, NutsSceneIpEdit);
        return true;
    }
}

void nuts_scene_settings_on_exit(void* context) {
    NutsApp* app = context;
    variable_item_list_reset(app->var_list);
    nuts_link_settings(app);
}
