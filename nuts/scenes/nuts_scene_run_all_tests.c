/* Which tests Run All runs. */
#include "../nuts_i.h"

static uint8_t run_all_item(uint8_t row) { /* the row's test; NP_TEST_ITEMS: past the last */
    for(uint8_t i = 0; i < NP_TEST_ITEMS; i++)
        if(np_tests[i].run_all && row-- == 0) return i;
    return NP_TEST_ITEMS;
}

static const char* on_off(NutsApp* app, uint32_t bit) {
    bool usable = !app->caps_valid || !(app->caps.flags & NP_CAPS_FLAG_READY) || (app->caps.allowed_tests & bit);
    bool on = (app->settings.cfg.run_all_mask & bit) != 0;
    return usable ? (on ? "On" : "Off") : on ? "(On)" : "(Off)";
}

static void run_all_changed(VariableItem* item) {
    NutsApp* app = variable_item_get_context(item);
    uint8_t i = run_all_item(variable_item_list_get_selected_item_index(app->var_list));
    if(i >= NP_TEST_ITEMS) return;
    uint32_t* mask = &app->settings.cfg.run_all_mask;
    if(variable_item_get_current_value_index(item)) *mask |= np_tests[i].bit;
    else *mask &= ~np_tests[i].bit;
    variable_item_set_current_value_text(item, on_off(app, np_tests[i].bit));
}

static void run_all_enter(void* context, uint32_t index) {
    NutsApp* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, index);
}

static void populate(NutsApp* app, uint8_t row) {
    variable_item_list_reset(app->var_list);
    for(uint8_t r = 0, i; (i = run_all_item(r)) < NP_TEST_ITEMS; r++) {
        VariableItem* item =
            variable_item_list_add(app->var_list, np_task_name(np_tests[i].task), 2, run_all_changed, app);
        variable_item_set_current_value_index(item, (app->settings.cfg.run_all_mask & np_tests[i].bit) ? 1 : 0);
        variable_item_set_current_value_text(item, on_off(app, np_tests[i].bit));
    }
    variable_item_list_add(app->var_list, "Defaults", 1, NULL, app);
    variable_item_list_set_enter_callback(app->var_list, run_all_enter, app);
    variable_item_list_set_selected_item(app->var_list, row);
}

void nuts_scene_run_all_tests_on_enter(void* context) {
    NutsApp* app = context;
    populate(app, 0);
    view_dispatcher_switch_to_view(app->view_dispatcher, NutsViewVarList);
}

bool nuts_scene_run_all_tests_on_event(void* context, SceneManagerEvent event) {
    NutsApp* app = context;
    if(event.type != SceneManagerEventTypeCustom || event.event > NP_TEST_ITEMS) return false;
    uint8_t i = run_all_item((uint8_t)event.event);
    if(i < NP_TEST_ITEMS) app->settings.cfg.run_all_mask ^= np_tests[i].bit;
    else app->settings.cfg.run_all_mask = NP_TEST_DEFAULT_RUN_ALL;
    populate(app, (uint8_t)event.event);
    return true;
}

void nuts_scene_run_all_tests_on_exit(void* context) {
    NutsApp* app = context;
    if(!app->settings.cfg.run_all_mask) app->settings.cfg.run_all_mask = NP_TEST_LINK; /* 0: the defaults */
    variable_item_list_reset(app->var_list);
    nuts_link_settings(app);
}
