#ifndef __APP_H__
#define __APP_H__

#include <stdbool.h>
#include "key.h"

typedef enum
{
    APP_PAGE_MAIN     = 0,
    APP_PAGE_FORECAST = 1,
    APP_PAGE_DIAG     = 2,
    APP_PAGE_COUNT    = 3,
} app_page_t;

void app_input_init(void);
void app_init(bool wifi_connected);
void app_handle_key_event(key_id_t id, key_event_t evt);
void app_switch_page(app_page_t page);
void app_next_page(void);
void app_prev_page(void);
void app_apply_brightness(void);
void app_request_refresh(void);
void app_request_wifi_reconnect(void);
void app_print_status(void);

#endif /* __APP_H__ */
