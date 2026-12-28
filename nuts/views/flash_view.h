#pragma once

#include <gui/view.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct FlashView FlashView;

typedef enum {
    FlashStateConfirm = 0,
    FlashStateBusy,
    FlashStateDone,
    FlashStateError,
} FlashViewState;

typedef void (*FlashViewCallback)(void* context);

FlashView* flash_view_alloc(void);
void flash_view_free(FlashView* instance);
View* flash_view_get_view(FlashView* instance);
void flash_view_set_ok_callback(FlashView* instance, FlashViewCallback cb, void* context);

void flash_view_set_confirm(FlashView* instance, const char* filename, uint32_t size_bytes);
void flash_view_set_progress(
    FlashView* instance,
    const char* stage,
    const char* detail,
    uint8_t pct);
void flash_view_set_done(FlashView* instance, const char* chip_name, uint32_t size_bytes);
void flash_view_set_error(FlashView* instance, const char* err_msg);
