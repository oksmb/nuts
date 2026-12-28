/* Runs a test (the scene state says which) and shows its result. */
#include "../nuts_i.h"

static void run_ok_callback(void* context) {
    NutsApp* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, NutsEventOk);
}

static void run_save_callback(void* context) {
    NutsApp* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, NutsEventSave);
}

static void run_start(NutsApp* app) {
    uint8_t task = (uint8_t)scene_manager_get_scene_state(app->scene_manager, NutsSceneRun);
    result_view_start(app->result_view, task, (app->settings.cfg.tdr_always & NP_CFG_FEET) != 0);
    notification_message(app->notifications, &sequence_blink_start_cyan);
    nuts_save_started(app);
    nuts_link_start(app, task);
}

void nuts_scene_run_on_enter(void* context) {
    NutsApp* app = context;
    result_view_set_callback(app->result_view, run_ok_callback, run_save_callback, app);
    if(app->keep_result) app->keep_result = false;
    else run_start(app);
    view_dispatcher_switch_to_view(app->view_dispatcher, NutsViewResult);
}

bool nuts_scene_run_on_event(void* context, SceneManagerEvent event) {
    NutsApp* app = context;
    if(event.type == SceneManagerEventTypeTick) {
        if(result_view_running(app->result_view) && !nuts_link_tick(app)) {
            app->task = NpTaskNone;
            notification_message(app->notifications, &sequence_blink_stop);
            result_view_message(app->result_view, "No answer from the board.\nIs it seated on the header?");
        }
        /* a watch reports every second; one left alone must not go on without its board */
        if(app->task == NpTaskWatch && app->task_heard && furi_get_tick() - app->heard_tick > furi_ms_to_ticks(30000)) {
            nuts_save_watch(app, NpResultFail, true);
            app->task = NpTaskNone;
            notification_message(app->notifications, &sequence_blink_stop);
            result_view_done(app->result_view, NpResultFail);
            result_view_toast(app->result_view, "The board went silent");
        }
        result_view_tick(app->result_view);
        return true;
    }
    if(event.type != SceneManagerEventTypeCustom) return false;

    switch(event.event) {
    case NutsEventResult:
        if(!result_view_running(app->result_view)) return true;
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        result_view_update(app->result_view, app->res, app->report, app->res_view);
        furi_mutex_release(app->mutex);
        if(app->task == NpTaskWatch) nuts_save_watch(app, NpResultInfo, false);
        return true;
    case NutsEventDone: {
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        NpDone done = app->done;
        if(done.task == app->task) {
            result_view_update(app->result_view, app->res, app->report, app->res_view);
            if(done.task == NpTaskRunAll && done.result != NpResultStopped)
                result_view_set_pages(app->result_view, app->pages, app->page_count);
        }
        furi_mutex_release(app->mutex);
        if(done.task != app->task) return true; /* a test we already left */
        app->task = NpTaskNone;
        app->result_ready = true;
        result_view_done(app->result_view, done.result);
        notification_message(app->notifications, &sequence_blink_stop);
        if(done.result == NpResultPass)
            notification_message(app->notifications, &sequence_success);
        else if(done.result == NpResultFail)
            notification_message(app->notifications, &sequence_error);
        if(!app->save_told && done.task != NpTaskWatch && done.result != NpResultStopped) {
            app->save_told = true;
            result_view_toast(app->result_view, "Hold OK to save");
        }
        if(done.task == NpTaskWatch) nuts_save_watch(app, done.result, true);
        return true;
    }
    case NutsEventSave:
        if(!app->result_ready) return true;
        app->keep_result = true;
        scene_manager_next_scene(app->scene_manager, NutsSceneSave);
        return true;
    case NutsEventOk:
        if(result_view_running(app->result_view))
            nuts_link_send(app, NP_CMD_STOP, NULL, 0); /* its DONE ends it */
        else
            run_start(app);
        return true;
    default:
        return false;
    }
}

void nuts_scene_run_on_exit(void* context) {
    NutsApp* app = context;
    if(app->task == NpTaskWatch) nuts_save_watch(app, NpResultStopped, true);
    if(app->task != NpTaskNone) nuts_link_stop(app);
    notification_message(app->notifications, &sequence_blink_stop);
}
