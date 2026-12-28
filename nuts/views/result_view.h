/** The screen of a test: progress while it runs, then its result. Run All is a set of pages
 * (Left/Right), each drawn just like the test on its own. Results with more than one screen
 * flip with Up/Down. OK stops a running test, or runs it again; held, it saves the result. */
#pragma once

#include <gui/view.h>
#include "../proto/nuts_proto.h"
#include "../proto/nuts_results.h"

typedef struct ResultView ResultView;
typedef void (*ResultViewCallback)(void* context);

ResultView* result_view_alloc(void);
void result_view_free(ResultView* instance);
View* result_view_get_view(ResultView* instance);
/** ok: OK pressed; save: OK held on a finished result. */
void result_view_set_callback(ResultView* instance, ResultViewCallback ok, ResultViewCallback save, void* context);

/** A test starts: clear the screen. */
void result_view_start(ResultView* instance, uint8_t task, bool feet);
/** The latest from the board; view: NpView of what came last. */
void result_view_update(ResultView* instance, const NpResults* res, const char* text, uint8_t view);
/** The pages of Run All; the view reads their text from here until the next start. */
void result_view_set_pages(ResultView* instance, const NpPage* pages, uint8_t count);
/** The test ended (NpResult). */
void result_view_done(ResultView* instance, uint8_t result);
bool result_view_running(ResultView* instance);
/** Something is wrong: a message in place of the result. */
void result_view_message(ResultView* instance, const char* text);
/** A line over the bottom of the screen, gone after a moment or with the next key. */
void result_view_toast(ResultView* instance, const char* text);
/** Redraw: the elapsed time. */
void result_view_tick(ResultView* instance);
