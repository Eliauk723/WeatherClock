#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "FreeRTOS.h"
#include "task.h"
#include "board.h"
#include "esp_at.h"
#include "app_config.h"
#include "wifi.h"

static bool wifi_inited = false;

bool wifi_is_inited(void)
{
    return wifi_inited;
}

bool wifi_init(void)
{
    wifi_inited = false;
    board_wdt_checkin(WDT_BIT_WORKQUEUE);

    if (!esp_at_init())
    {
        printf("[AT] init failed\n");
        return false;
    }
    printf("[AT] inited\n");
    board_wdt_checkin(WDT_BIT_WORKQUEUE);

    if (!esp_at_wifi_init())
    {
        printf("[WIFI] init failed\n");
        return false;
    }
    printf("[WIFI] inited\n");

    if (!esp_at_sntp_init())
    {
        printf("[SNTP] init failed\n");
        return false;
    }
    printf("[SNTP] inited\n");
    board_wdt_checkin(WDT_BIT_WORKQUEUE);

    wifi_inited = true;
    return true;
}

bool wifi_wait_connect(void)
{
    if (!wifi_inited)
        return false;

    app_config_t cfg;
    app_config_copy(&cfg);
    printf("[WIFI] connecting to %s\n", cfg.wifi_ssid);

    esp_at_connect_wifi(cfg.wifi_ssid, cfg.wifi_passwd, NULL);

    for (uint32_t t = 0; t < 10u * 1000u; t += 200u)
    {
        vTaskDelay(pdMS_TO_TICKS(200));
        esp_wifi_info_t wifi = { 0 };
        if (esp_at_get_wifi_info(&wifi) && wifi.connected)
        {
            printf("[WIFI] Connected\n");
            printf("[WIFI] SSID: %s, BSSID: %s, Channel: %d, RSSI: %d\n",
                   wifi.ssid, wifi.bssid, wifi.channel, wifi.rssi);
            return true;
        }
    }

    printf("[WIFI] Connection Timeout\n");
    return false;
}
