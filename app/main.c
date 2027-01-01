#include <stdbool.h>
#include <stdio.h>
#include "FreeRTOS.h"
#include "task.h"
#include "board.h"
#include "workqueue.h"
#include "app_config.h"
#include "key.h"
#include "cli.h"
#include "app.h"
#include "ui.h"
#include "wifi.h"
#include "weather.h"
#include "page.h"

static void main_init(void *param)
{
    (void)param;

    board_init();
    app_config_init();
    ui_init();
    app_apply_brightness();

    app_config_t cfg;
    app_config_copy(&cfg);

    app_input_init();
    key_init((key_pol_t)cfg.key_polarity, app_handle_key_event);
    cli_init();

    welcome_page_display();

    bool connected = false;
    if (wifi_init())
    {
        wifi_page_display();
        connected = wifi_wait_connect();
    }

    app_config_copy(&cfg);
    const char *init_city = cfg.city_label;
    if (init_city[0] == '\0')
    {
        const char *cn = weather_city_en_to_cn(cfg.weather_loc);
        init_city = (cn != NULL) ? cn : cfg.weather_loc;
    }
    app_main_snapshot_t init_snap = { 0 };
    init_snap.wifi_connected = connected;
    init_snap.wifi_ssid = connected ? cfg.wifi_ssid : "wifi lost";
    init_snap.city = init_city;
    init_snap.outdoor_code = -1;
    main_page_display(&init_snap);
    app_init(connected);
    board_wdt_init();

    printf("[MEM] FreeHeap: %u B, MinEverFreeHeap: %u B\n",
           (unsigned int)xPortGetFreeHeapSize(),
           (unsigned int)xPortGetMinimumEverFreeHeapSize());
    printf("[CLI] Ready. Type 'help' on USART1 (115200 8N1).\n");

    vTaskDelete(NULL);
}

int main(void)
{
    board_lowlevel_init();
    workqueue_init();

    xTaskCreate(main_init, "init", 1024, NULL, 9, NULL);

    vTaskStartScheduler();

    while (1)
    {
        ;
    }
}
