#pragma once

#include <gui/view.h>
#include "../proto/nuts_proto.h"

typedef struct HomeView HomeView;

typedef enum {
    HomeActionRunAll = 0,
    HomeActionRunOne,
    HomeActionSettings,
} HomeAction;

typedef void (*HomeViewCallback)(HomeAction action, void* context);

HomeView* home_view_alloc(void);
void home_view_free(HomeView* instance);
View* home_view_get_view(HomeView* instance);
void home_view_set_callback(HomeView* instance, HomeViewCallback callback, void* context);
void home_view_set_status(HomeView* instance, bool online, bool caps_valid, const NpCaps* caps);
void home_view_set_selected(HomeView* instance, HomeAction sel);
HomeAction home_view_get_selected(HomeView* instance);
