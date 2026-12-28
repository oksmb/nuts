/**
 * Nuts - Ethernet tester for Flipper Zero: front panel application.
 *
 * All measuring happens on the Nuts board (see ../instrument and ../fw); this
 * app is its screen and buttons. It talks to the board over
 * the GPIO header UART using the frames defined in proto/nuts_proto.h.
 *
 *   scenes/   menus and result screens (standard SceneManager/ViewDispatcher)
 *   views/    custom views: home, results, IP address editor, flasher
 *   proto/    wire protocol, shared with the board firmware
 */
#include "nuts_i.h"

static bool nuts_custom_event_callback(void* context, uint32_t event) {
    NutsApp* app = context;
    if(event == NutsEventSettings) {
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        app->settings = app->settings_in;
        furi_mutex_release(app->mutex);
        nuts_settings_save(&app->settings, false);
    }
    return scene_manager_handle_custom_event(app->scene_manager, event);
}

static bool nuts_back_event_callback(void* context) {
    NutsApp* app = context;
    return scene_manager_handle_back_event(app->scene_manager);
}

static void nuts_tick_event_callback(void* context) {
    NutsApp* app = context;
    /* scenes that run a test supervise it themselves; everywhere else just
     * keep looking for the board */
    scene_manager_handle_tick_event(app->scene_manager);
    if(app->task == NpTaskNone && !app->isp_active) nuts_link_tick(app);
}

static NutsApp* nuts_app_alloc(void) {
    NutsApp* app = malloc(sizeof(NutsApp));

    bool unsent;
    nuts_settings_load(&app->settings, &unsent);
    app->settings_mine = unsent;
    app->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    app->report = malloc(NP_REPORT_MAX + 1);
    app->res = malloc(sizeof(NpResults));
    memcpy(app->ping_custom, (uint8_t[]){192, 168, 1, 10}, 4);
    app->text = furi_string_alloc();
    app->flash_path = furi_string_alloc();
    app->saved_path = furi_string_alloc();
    app->pages = calloc(NUTS_MAX_PAGES, sizeof(NpPage));

    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);

    app->view_dispatcher = view_dispatcher_alloc();
    app->scene_manager = scene_manager_alloc(&nuts_scene_handlers, app);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_custom_event_callback(app->view_dispatcher, nuts_custom_event_callback);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, nuts_back_event_callback);
    view_dispatcher_set_tick_event_callback(app->view_dispatcher, nuts_tick_event_callback, 500);
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);

    app->submenu = submenu_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher, NutsViewSubmenu, submenu_get_view(app->submenu));
    app->var_list = variable_item_list_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher, NutsViewVarList, variable_item_list_get_view(app->var_list));
    app->result_view = result_view_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher, NutsViewResult, result_view_get_view(app->result_view));
    app->widget = widget_alloc();
    view_dispatcher_add_view(app->view_dispatcher, NutsViewWidget, widget_get_view(app->widget));
    app->ip_input = ip_input_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher, NutsViewIpInput, ip_input_get_view(app->ip_input));
    app->home_view = home_view_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher, NutsViewHome, home_view_get_view(app->home_view));
    app->flash_view = flash_view_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher, NutsViewFlash, flash_view_get_view(app->flash_view));

    app->text_input = text_input_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher, NutsViewTextInput, text_input_get_view(app->text_input));
    app->number_input = number_input_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher, NutsViewNumberInput, number_input_get_view(app->number_input));

    /* power the board up last: from here on it may send events */
    nuts_link_open(app);
    return app;
}

static void nuts_app_free(NutsApp* app) {
    nuts_link_close(app);

    view_dispatcher_remove_view(app->view_dispatcher, NutsViewSubmenu);
    view_dispatcher_remove_view(app->view_dispatcher, NutsViewVarList);
    view_dispatcher_remove_view(app->view_dispatcher, NutsViewResult);
    view_dispatcher_remove_view(app->view_dispatcher, NutsViewWidget);
    view_dispatcher_remove_view(app->view_dispatcher, NutsViewIpInput);
    view_dispatcher_remove_view(app->view_dispatcher, NutsViewHome);
    view_dispatcher_remove_view(app->view_dispatcher, NutsViewFlash);
    view_dispatcher_remove_view(app->view_dispatcher, NutsViewTextInput);
    view_dispatcher_remove_view(app->view_dispatcher, NutsViewNumberInput);
    submenu_free(app->submenu);
    variable_item_list_free(app->var_list);
    result_view_free(app->result_view);
    widget_free(app->widget);
    ip_input_free(app->ip_input);
    home_view_free(app->home_view);
    flash_view_free(app->flash_view);
    text_input_free(app->text_input);
    number_input_free(app->number_input);

    scene_manager_free(app->scene_manager);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);

    free(app->pages);
    free(app->report);
    free(app->res);
    furi_string_free(app->text);
    furi_string_free(app->flash_path);
    furi_string_free(app->saved_path);
    furi_mutex_free(app->mutex);
    free(app);
}

int32_t nuts_app(void* p) {
    UNUSED(p);
    NutsApp* app = nuts_app_alloc();
    scene_manager_next_scene(app->scene_manager, NutsSceneStart);
    view_dispatcher_run(app->view_dispatcher);
    nuts_app_free(app);
    return 0;
}
