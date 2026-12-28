#pragma once

#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/scene_manager.h>
#include <gui/modules/submenu.h>
#include <gui/modules/variable_item_list.h>
#include <gui/modules/widget.h>
#include <gui/modules/text_input.h>
#include <gui/modules/number_input.h>
#include <notification/notification_messages.h>
#include <storage/storage.h>
#include <datetime/datetime.h>
#include <expansion/expansion.h>

#include "nuts_settings.h"
#include "proto/nuts_proto.h"
#include "proto/nuts_fmt.h"
#include "proto/nuts_options.h"
#include "proto/nuts_results.h"
#include "scenes/nuts_scene.h"
#include "views/ip_input.h"
#include "views/home_view.h"
#include "views/flash_view.h"
#include "views/result_view.h"

#define NUTS_VERSION   "1.0.6"
#define NUTS_MAX_PAGES 10
#define NUTS_SAVE_DIR  EXT_PATH("apps_data/nuts/results")
#define NUTS_SAVE_EXT  ".txt"
#define NUTS_NAME_MAX  32

typedef enum {
    NutsViewHome,
    NutsViewResult,
    NutsViewSubmenu,
    NutsViewVarList,
    NutsViewWidget,
    NutsViewIpInput,
    NutsViewFlash,
    NutsViewTextInput,
    NutsViewNumberInput,
} NutsViewId;

typedef enum {
    NutsEventResult = 0x100, /* the board sent something about the running test */
    NutsEventDone, /* board finished the test */
    NutsEventOk, /* OK pressed in the result view */
    NutsEventSave, /* OK held there */
    NutsEventSaved, /* a name was entered */
    NutsEventNumber, /* a number was entered */
    NutsEventIpSaved, /* IP editor closed with OK */
    NutsEventCaps, /* board sent NP_EVT_CAPS */
    NutsEventSettings, /* the board's settings arrived */
    NutsEventHomeRunAll,
    NutsEventHomeRun1,
    NutsEventHomeSettings,
    NutsEventFlashStart,
    NutsEventFlashDone,
} NutsEvent;

/* which address the editor is for: an NpSetItem, or this */
#define NUTS_EDIT_PING NpSetCount

typedef struct NutsApp NutsApp;

struct NutsApp {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    SceneManager* scene_manager;
    NotificationApp* notifications;

    Submenu* submenu;
    VariableItemList* var_list;
    ResultView* result_view;
    Widget* widget;
    IpInput* ip_input;
    HomeView* home_view;
    FlashView* flash_view;
    TextInput* text_input;
    NumberInput* number_input;

    NpSettings settings; /* the board's, once it is connected */
    uint16_t number_was; /* Settings: the number that Right puts back after Left took it off */
    volatile bool settings_mine; /* changed here without a board: it gets them */
    uint8_t ping_custom[4];

    /* ---- link to the board --------------------------------------------- */
    Expansion* expansion;
    FuriHalSerialHandle* serial;
    FuriStreamBuffer* rx_stream;
    FuriThread* rx_thread;
    volatile bool rx_run;
    bool otg_was_on;
    bool usb_powered;
    uint32_t hello_tick; /* last HELLO sent */
    volatile bool online; /* board answered a hello */
    volatile bool isp_active; /* true while UART is in WCH-ISP bootloader mode */
    char board_fw[13];
    FuriString* flash_path; /* selected .bin path for WCH-ISP flasher */

    /* ---- latest data from the board (guarded by mutex) ----------------- */
    FuriMutex* mutex;
    char* report; /* NP_REPORT_MAX + 1 */
    NpResults* res;
    uint8_t res_view; /* NpView of what came last */
    NpDone done;
    NpSettings settings_in;
    bool caps_valid;
    NpCaps caps;
    NpPage* pages; /* NUTS_MAX_PAGES heap array for paginated Run All viewer */
    uint8_t page_count;

    /* ---- GUI thread state ---------------------------------------------- */
    FuriString* text; /* what the text box shows */
    uint8_t task; /* test the current scene asked for */
    uint32_t task_tick; /* when it was requested */
    volatile bool task_heard; /* board has reacted to it */
    bool task_resent;
    volatile uint32_t heard_tick; /* when the board last said something about it */

    /* ---- saved results (nuts_save.c) ------------------------------------ */
    DateTime started; /* the test on the screen */
    bool result_ready; /* it has ended, and there is something to save */
    bool keep_result; /* back from naming it: show it, do not run it again */
    bool save_told; /* the hint how to save was shown */
    char save_name[NUTS_NAME_MAX], save_last[NUTS_NAME_MAX];
    FuriString* saved_path; /* the file last saved or looked at */
    uint32_t watch_clock; /* when the watch began, seconds of the day */
    bool watch_saved;
    uint32_t watch_saved_s;
    uint16_t watch_saved_ev;
};

/** A test starts now. */
void nuts_save_started(NutsApp* app);
/** Write the result on the screen as a text file. */
bool nuts_save(NutsApp* app, const char* name, uint8_t task, uint8_t result);
/** Keep the file of a running Watch up to date; last: it ends. */
void nuts_save_watch(NutsApp* app, uint8_t result, bool last);
void nuts_save_path(FuriString* path, const char* name);

/* ---- board link (nuts_link.c) ------------------------------------------ */
void nuts_link_open(NutsApp* app);
void nuts_link_close(NutsApp* app);
void nuts_link_send(NutsApp* app, uint8_t type, const void* payload, size_t len);
/** Ask the board to run a test with the current settings. */
void nuts_link_start(NutsApp* app, uint8_t task);
void nuts_link_stop(NutsApp* app);
/** The settings were changed here: to the board, and to the SD card. */
void nuts_link_settings(NutsApp* app);
/** Show the boot animation on the board's LEDs. */
void nuts_link_preview(NutsApp* app);
/** Periodic housekeeping from the GUI tick. Returns false if a requested
 * test got no reaction from the board. */
bool nuts_link_tick(NutsApp* app);

/* ---- WCH-ISP bootloader mode (nuts_link.c) ----------------------------- */
/** Pause normal protocol, assert BOOT0=HIGH, pulse NRST, switch UART to 115200. */
void nuts_link_isp_enter(NutsApp* app);
/** Raw UART helpers valid only between nuts_link_isp_enter() and _exit(). */
void nuts_link_isp_tx(NutsApp* app, const uint8_t* data, size_t len);
bool nuts_link_isp_rx_byte(NutsApp* app, uint8_t* out, uint32_t timeout_ms);
void nuts_link_isp_flush(NutsApp* app);
/** Release BOOT0=LOW, restore NP_BAUD, restart RX thread, pulse NRST to boot FW. */
void nuts_link_isp_exit(NutsApp* app);
