#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "FreeRTOS.h"
#include "task.h"
#include "timers.h"
#include "queue.h"
#include "semphr.h"
#include "board.h"
#include "workqueue.h"
#include "rtc.h"
#include "sht30.h"
#include "esp_at.h"
#include "weather.h"
#include "page.h"
#include "wifi.h"
#include "ui.h"
#include "key.h"
#include "app_config.h"
#include "app.h"

#define MILLISECONDS(x)             (x)
#define SECONDS(x)                  MILLISECONDS((x) * 1000u)
#define MINUTES(x)                  SECONDS((x) * 60u)
#define HOURS(x)                    MINUTES((x) * 60u)

#define TIME_SYNC_INTERVAL          HOURS(1)
#define TIME_SYNC_RETRY_INTERVAL    SECONDS(30)
#define WIFI_UPDATE_INTERVAL        SECONDS(5)
#define WIFI_RECONNECT_COOLDOWN     SECONDS(25)
#define TIME_UPDATE_INTERVAL        SECONDS(1)
#define INNER_UPDATE_INTERVAL       SECONDS(3)
#define OUTDOOR_UPDATE_INTERVAL     MINUTES(10)

static TimerHandle_t time_sync_timer;
static TimerHandle_t wifi_update_timer;
static TimerHandle_t time_update_timer;
static TimerHandle_t inner_update_timer;
static TimerHandle_t outdoor_update_timer;
static SemaphoreHandle_t page_mutex;
static QueueHandle_t key_event_queue;

typedef struct
{
    key_id_t id;
    key_event_t evt;
} app_key_msg_t;

static app_page_t current_page = APP_PAGE_MAIN;
static esp_wifi_info_t wifi_last_info = { 0 };
static char wifi_ip[16] = "0.0.0.0";
static bool wifi_state_inited = false;
static bool force_wifi_reconnect = false;
static TickType_t wifi_last_reconnect_tick = 0;

static rtc_date_time_t cached_time = { 0 };
static bool has_valid_time = false;

static bool sht30_valid = false;
static float cached_inner_temp = 999.9f;
static float cached_inner_hum = 999.9f;

static bool outdoor_valid = false;
static weather_info_t cached_outdoor = { 0 };
static char display_city[32] = { 0 };

static weather_forecast_t cached_forecast = { 0 };

static uint32_t uptime_seconds = 0;

typedef void (*app_job_t)(void);
static void app_work(void *param);
static void time_sync(void);
static void wifi_update(void);
static void outdoor_update(void);

static void url_encode_location(const char *src, char *dst, size_t dst_size)
{
    size_t o = 0;
    for (size_t i = 0; src[i] != '\0' && o + 1u < dst_size; i++)
    {
        if (src[i] == ' ')
        {
            if (o + 3u >= dst_size)
                break;
            dst[o++] = '%';
            dst[o++] = '2';
            dst[o++] = '0';
        }
        else
        {
            dst[o++] = src[i];
        }
    }
    dst[o] = '\0';
}

static void resolve_display_city(void)
{
    app_config_t cfg;
    app_config_copy(&cfg);
    if (cfg.city_label[0] != '\0')
    {
        snprintf(display_city, sizeof(display_city), "%s", cfg.city_label);
        return;
    }

    if (cached_outdoor.city[0] != '\0')
    {
        const char *cn = weather_city_en_to_cn(cached_outdoor.city);
        if (cn != NULL)
        {
            snprintf(display_city, sizeof(display_city), "%s", cn);
            return;
        }
        snprintf(display_city, sizeof(display_city), "%s", cached_outdoor.city);
        return;
    }

    const char *cn = weather_city_en_to_cn(cfg.weather_loc);
    snprintf(display_city, sizeof(display_city), "%.31s", (cn != NULL) ? cn : cfg.weather_loc);
}

static void build_diag_snapshot(app_diag_snapshot_t *snap)
{
    app_config_t cfg;
    app_config_copy(&cfg);
    memset(snap, 0, sizeof(*snap));
    snap->wifi_connected = wifi_last_info.connected;
    snprintf(snap->wifi_ssid, sizeof(snap->wifi_ssid), "%.32s",
             wifi_last_info.connected ? wifi_last_info.ssid : cfg.wifi_ssid);
    snprintf(snap->wifi_ip, sizeof(snap->wifi_ip), "%s", wifi_ip);
    snap->wifi_rssi = wifi_last_info.rssi;
    snap->sht30_valid = sht30_valid;
    snap->inner_temp = cached_inner_temp;
    snap->inner_hum = cached_inner_hum;
    snap->bright_mode = cfg.bright_mode;
    snap->bright_percent = ui_get_backlight();
    snap->rtc_lse = rtc_is_using_lse();
    snap->uptime_sec = uptime_seconds;
    snap->free_heap = (uint32_t)xPortGetFreeHeapSize();
    snap->min_heap = (uint32_t)xPortGetMinimumEverFreeHeapSize();
    snap->cfg_saved = app_config_is_saved();
}

void app_apply_brightness(void)
{
    app_config_t cfg;
    app_config_copy(&cfg);
    uint8_t target;

    if (cfg.bright_mode == BRIGHT_MODE_AUTO)
    {
        if (has_valid_time && (cached_time.hour >= 23u || cached_time.hour < 7u))
            target = cfg.night_bright;
        else
            target = cfg.day_bright;
    }
    else
    {
        target = cfg.manual_bright;
    }

    if (ui_get_backlight() != target)
    {
        ui_set_backlight(target);
    }
}

static void render_current_page_locked(void)
{
    if (current_page == APP_PAGE_MAIN)
    {
        resolve_display_city();
        app_main_snapshot_t snap = { 0 };
        snap.wifi_connected = wifi_last_info.connected;
        snap.wifi_ssid = wifi_last_info.connected ? wifi_last_info.ssid : "wifi lost";
        snap.city = display_city;
        snap.has_time = has_valid_time;
        snap.time = cached_time;
        snap.sht30_valid = sht30_valid;
        snap.inner_temp = cached_inner_temp;
        snap.inner_hum = cached_inner_hum;
        snap.outdoor_valid = outdoor_valid;
        snap.outdoor_temp = cached_outdoor.temperature;
        snap.outdoor_code = outdoor_valid ? cached_outdoor.weather_code : -1;
        main_page_display(&snap);
    }
    else if (current_page == APP_PAGE_FORECAST)
    {
        resolve_display_city();
        forecast_page_display(&cached_forecast, display_city,
                              &cached_time, has_valid_time);
    }
    else
    {
        app_diag_snapshot_t snap;
        build_diag_snapshot(&snap);
        diag_page_display(&snap);
    }
}

void app_switch_page(app_page_t page)
{
    if (page >= APP_PAGE_COUNT || page_mutex == NULL)
        return;

    if (xSemaphoreTake(page_mutex, pdMS_TO_TICKS(200)) == pdPASS)
    {
        current_page = page;
        render_current_page_locked();
        xSemaphoreGive(page_mutex);
        printf("[UI] switched to page %d/%d\n", (int)page + 1, (int)APP_PAGE_COUNT);
    }
}

void app_next_page(void)
{
    app_switch_page((app_page_t)((current_page + 1) % APP_PAGE_COUNT));
}

void app_prev_page(void)
{
    app_switch_page((app_page_t)((current_page + APP_PAGE_COUNT - 1) % APP_PAGE_COUNT));
}

static void time_sync(void)
{
    board_wdt_checkin(WDT_BIT_WORKQUEUE);

    uint32_t restart_sync_delay = TIME_SYNC_INTERVAL;
    rtc_date_time_t rtc_date = { 0 };

    if (!wifi_is_inited() || !wifi_last_info.connected)
    {
        restart_sync_delay = TIME_SYNC_RETRY_INTERVAL;
        goto rearm;
    }

    esp_date_time_t esp_date = { 0 };
    bool got_time = esp_at_sntp_get_time(&esp_date);
    board_wdt_checkin(WDT_BIT_WORKQUEUE);
    if (!got_time)
    {
        printf("[SNTP] get time failed\n");
        restart_sync_delay = TIME_SYNC_RETRY_INTERVAL;
        goto rearm;
    }

    if (esp_date.year < 2000u)
    {
        printf("[SNTP] invalid date format\n");
        restart_sync_delay = TIME_SYNC_RETRY_INTERVAL;
        goto rearm;
    }

    printf("[SNTP] sync time: %04u-%02u-%02u %02u:%02u:%02u (%u)\n",
           esp_date.year, esp_date.month, esp_date.day,
           esp_date.hour, esp_date.minute, esp_date.second, esp_date.weekday);

    rtc_date.year = esp_date.year;
    rtc_date.month = esp_date.month;
    rtc_date.day = esp_date.day;
    rtc_date.hour = esp_date.hour;
    rtc_date.minute = esp_date.minute;
    rtc_date.second = esp_date.second;
    rtc_date.weekday = esp_date.weekday;
    rtc_set_time(&rtc_date);

rearm:
    if (time_sync_timer != NULL)
        (void)xTimerChangePeriod(time_sync_timer, pdMS_TO_TICKS(restart_sync_delay), pdMS_TO_TICKS(50));
}

static void wifi_update(void)
{
    board_wdt_checkin(WDT_BIT_WORKQUEUE);

    app_config_t cfg;
    app_config_copy(&cfg);
    TickType_t now = xTaskGetTickCount();
    esp_wifi_info_t info = { 0 };

    if (force_wifi_reconnect)
    {
        force_wifi_reconnect = false;
        wifi_last_reconnect_tick = now;
        if (!wifi_is_inited())
            (void)wifi_init();
        if (wifi_is_inited())
        {
            printf("[WIFI] connecting to %s...\n", cfg.wifi_ssid);
            (void)esp_at_connect_wifi(cfg.wifi_ssid, cfg.wifi_passwd, NULL);
            board_wdt_checkin(WDT_BIT_WORKQUEUE);
        }
    }

    if (!wifi_is_inited())
    {
        if ((now - wifi_last_reconnect_tick) < pdMS_TO_TICKS(WIFI_RECONNECT_COOLDOWN))
            return;

        wifi_last_reconnect_tick = now;
        printf("[WIFI] retrying wifi_init...\n");
        if (!wifi_init())
            return;
        (void)esp_at_connect_wifi(cfg.wifi_ssid, cfg.wifi_passwd, NULL);
        board_wdt_checkin(WDT_BIT_WORKQUEUE);
    }

    if (!esp_at_get_wifi_info(&info))
    {
        printf("[AT] wifi info get failed\n");
        if (wifi_last_info.connected)
        {
            wifi_last_info.connected = false;
            snprintf(wifi_ip, sizeof(wifi_ip), "0.0.0.0");
            if (xSemaphoreTake(page_mutex, pdMS_TO_TICKS(100)) == pdPASS)
            {
                if (current_page == APP_PAGE_MAIN)
                    main_page_redraw_wifi_ssid("wifi lost");
                xSemaphoreGive(page_mutex);
            }
        }
        if ((now - wifi_last_reconnect_tick) >= pdMS_TO_TICKS(WIFI_RECONNECT_COOLDOWN))
        {
            wifi_last_reconnect_tick = now;
            printf("[WIFI] AT unresponsive, retrying wifi_init...\n");
            if (wifi_init())
            {
                (void)esp_at_connect_wifi(cfg.wifi_ssid, cfg.wifi_passwd, NULL);
                board_wdt_checkin(WDT_BIT_WORKQUEUE);
            }
        }
        return;
    }

    if (!info.connected)
    {
        if (wifi_last_info.connected || !wifi_state_inited)
        {
            printf("[WIFI] disconnected from %s\n", wifi_last_info.ssid);
            snprintf(wifi_ip, sizeof(wifi_ip), "0.0.0.0");
            memcpy(&wifi_last_info, &info, sizeof(esp_wifi_info_t));
            wifi_state_inited = true;
            if (xSemaphoreTake(page_mutex, pdMS_TO_TICKS(100)) == pdPASS)
            {
                if (current_page == APP_PAGE_MAIN)
                    main_page_redraw_wifi_ssid("wifi lost");
                xSemaphoreGive(page_mutex);
            }
        }

        if ((now - wifi_last_reconnect_tick) >= pdMS_TO_TICKS(WIFI_RECONNECT_COOLDOWN))
        {
            wifi_last_reconnect_tick = now;
            printf("[WIFI] reconnecting to %s...\n", cfg.wifi_ssid);
            (void)esp_at_connect_wifi(cfg.wifi_ssid, cfg.wifi_passwd, NULL);
            board_wdt_checkin(WDT_BIT_WORKQUEUE);
            memset(&info, 0, sizeof(info));
            if (!esp_at_get_wifi_info(&info) || !info.connected)
                return;
        }
        else
        {
            return;
        }
    }

    if (!wifi_state_inited)
    {
        memcpy(&wifi_last_info, &info, sizeof(esp_wifi_info_t));
        wifi_state_inited = true;
        (void)esp_at_get_ip(wifi_ip);
        if (xSemaphoreTake(page_mutex, pdMS_TO_TICKS(100)) == pdPASS)
        {
            if (current_page == APP_PAGE_MAIN)
                main_page_redraw_wifi_ssid(info.ssid);
            xSemaphoreGive(page_mutex);
        }
        return;
    }

    if (!wifi_last_info.connected || strcmp(wifi_last_info.ssid, info.ssid) != 0)
    {
        (void)esp_at_get_ip(wifi_ip);
        printf("[WIFI] connected to %s (IP: %s, RSSI: %d)\n", info.ssid, wifi_ip, info.rssi);
        memcpy(&wifi_last_info, &info, sizeof(esp_wifi_info_t));
        if (xSemaphoreTake(page_mutex, pdMS_TO_TICKS(100)) == pdPASS)
        {
            if (current_page == APP_PAGE_MAIN)
                main_page_redraw_wifi_ssid(info.ssid);
            xSemaphoreGive(page_mutex);
        }

        workqueue_try_run(app_work, time_sync);
        workqueue_try_run(app_work, outdoor_update);
        return;
    }

    memcpy(&wifi_last_info, &info, sizeof(esp_wifi_info_t));
    if (strcmp(wifi_ip, "0.0.0.0") == 0)
        (void)esp_at_get_ip(wifi_ip);
}

static void time_update(void)
{
    static rtc_date_time_t last_date = { 0 };
    static uint8_t last_fc_sec = 0xFFu;

    uptime_seconds++;
    board_wdt_checkin(WDT_BIT_TIMER);

    rtc_date_time_t date;
    rtc_get_time(&date);

    bool valid = (date.year >= 2020u);
    if (valid)
    {
        cached_time = date;
        has_valid_time = true;
        app_apply_brightness();
    }

    if (page_mutex == NULL)
        return;

    /* Keep Tmr Svc strictly non-blocking when UI queue is busy */
    if (ui_queue_spaces_available() < 12u)
        return;

    if (xSemaphoreTake(page_mutex, 0) != pdPASS)
        return;

    if (current_page == APP_PAGE_MAIN && valid)
    {
        if (memcmp(&date, &last_date, sizeof(rtc_date_time_t)) != 0)
        {
            bool date_changed = (date.year != last_date.year) ||
                                (date.month != last_date.month) ||
                                (date.day != last_date.day) ||
                                (date.weekday != last_date.weekday);
            last_date = date;
            main_page_redraw_time(&date);
            if (date_changed)
                main_page_redraw_date(&date);
        }
    }
    else if (current_page == APP_PAGE_FORECAST && valid)
    {
        if (date.second != last_fc_sec)
        {
            last_fc_sec = date.second;
            forecast_page_redraw_time(&date);
        }
    }
    else if (current_page == APP_PAGE_DIAG)
    {
        app_diag_snapshot_t snap;
        build_diag_snapshot(&snap);
        diag_page_update(&snap);
    }

    xSemaphoreGive(page_mutex);
}

static void inner_update(void)
{
    static int last_disp_temp = 999;
    static int last_disp_hum = 999;
    static uint8_t sht30_fail_count = 0;

    board_wdt_checkin(WDT_BIT_WORKQUEUE);

    if (!sht30_start_measurement())
    {
        printf("[SHT30] start measurement failed\n");
        goto on_fail;
    }

    if (!sht30_wait_for_measurement())
    {
        printf("[SHT30] wait for measurement failed\n");
        goto on_fail;
    }

    float temperature = 0.0f, humidity = 0.0f;
    if (!sht30_read_measurement(&temperature, &humidity))
    {
        printf("[SHT30] read measurement failed\n");
        goto on_fail;
    }

    sht30_fail_count = 0;
    sht30_valid = true;
    cached_inner_temp = temperature;
    cached_inner_hum = humidity;

    int disp_temp = (int)lroundf(temperature);
    if (disp_temp < -9) disp_temp = -9;
    if (disp_temp > 99) disp_temp = 99;

    int disp_hum = (int)lroundf(humidity);
    if (disp_hum < 0) disp_hum = 0;
    if (disp_hum > 99) disp_hum = 99;

    if (disp_temp == last_disp_temp && disp_hum == last_disp_hum)
        return;

    printf("[SHT30] Temperature: %.1f, Humidity: %.1f\n", temperature, humidity);

    if (xSemaphoreTake(page_mutex, pdMS_TO_TICKS(100)) == pdPASS)
    {
        if (current_page == APP_PAGE_MAIN)
        {
            if (disp_temp != last_disp_temp)
                main_page_redraw_inner_temperature(temperature);
            if (disp_hum != last_disp_hum)
                main_page_redraw_inner_humidity(humidity);
        }
        xSemaphoreGive(page_mutex);
    }

    last_disp_temp = disp_temp;
    last_disp_hum = disp_hum;
    return;

on_fail:
    if (++sht30_fail_count >= 3u)
    {
        sht30_fail_count = 0;
        printf("[SHT30] consecutive errors, re-probing I2C bus...\n");
        if (sht30_init())
            printf("[SHT30] re-probe succeeded\n");
        else
            printf("[SHT30] re-probe failed\n");
    }
}

static void outdoor_update(void)
{
    board_wdt_checkin(WDT_BIT_WORKQUEUE);

    if (!wifi_is_inited() || !wifi_last_info.connected)
        return;

    app_config_t cfg;
    app_config_copy(&cfg);
    char encoded_loc[96];
    char url[256];
    url_encode_location(cfg.weather_loc, encoded_loc, sizeof(encoded_loc));

    /* 1. Fetch current weather (now.json) */
    snprintf(url, sizeof(url),
             "https://api.seniverse.com/v3/weather/now.json?key=%s&location=%s&language=en&unit=c",
             cfg.weather_key, encoded_loc);

    const char *http_resp = esp_at_http_get(url);
    if (http_resp != NULL)
    {
        weather_info_t weather = { 0 };
        if (parse_seniverse_response(http_resp, &weather))
        {
            bool changed = (!outdoor_valid) ||
                           (memcmp(&cached_outdoor, &weather, sizeof(weather_info_t)) != 0);
            cached_outdoor = weather;
            outdoor_valid = true;
            resolve_display_city();

            if (changed)
            {
                printf("[WEATHER] %s, %s (code %d), %.1fC\n",
                       weather.city, weather.weather, weather.weather_code, weather.temperature);
            }

            if (xSemaphoreTake(page_mutex, pdMS_TO_TICKS(100)) == pdPASS)
            {
                if (current_page == APP_PAGE_MAIN)
                {
                    main_page_redraw_outdoor_city(display_city);
                    main_page_redraw_outdoor_temperature(weather.temperature);
                    main_page_redraw_outdoor_weather_icon(weather.weather_code);
                }
                xSemaphoreGive(page_mutex);
            }
        }
        else
        {
            printf("[WEATHER] now.json parse failed\n");
        }
    }
    else
    {
        printf("[WEATHER] now.json http error\n");
    }

    board_wdt_checkin(WDT_BIT_WORKQUEUE);

    /* 2. Fetch 3-day daily forecast (daily.json) */
    snprintf(url, sizeof(url),
             "https://api.seniverse.com/v3/weather/daily.json?key=%s&location=%s&language=en&unit=c&start=0&days=3",
             cfg.weather_key, encoded_loc);

    const char *daily_resp = esp_at_http_get(url);
    if (daily_resp != NULL)
    {
        weather_forecast_t fc = { 0 };
        if (parse_seniverse_daily_response(daily_resp, &fc))
        {
            cached_forecast = fc;
            printf("[WEATHER] 3-day forecast updated (%u days)\n", (unsigned int)fc.count);

            if (xSemaphoreTake(page_mutex, pdMS_TO_TICKS(100)) == pdPASS)
            {
                if (current_page == APP_PAGE_FORECAST)
                {
                    resolve_display_city();
                    forecast_page_display(&cached_forecast, display_city,
                                          &cached_time, has_valid_time);
                }
                xSemaphoreGive(page_mutex);
            }
        }
        else
        {
            printf("[WEATHER] daily.json parse failed\n");
        }
    }
    else
    {
        printf("[WEATHER] daily.json http error\n");
    }
}

static void manual_refresh_job(void)
{
    if (!wifi_last_info.connected)
        wifi_update();
    time_sync();
    outdoor_update();
}

void app_request_refresh(void)
{
    (void)workqueue_try_run(app_work, manual_refresh_job);
}

void app_request_wifi_reconnect(void)
{
    force_wifi_reconnect = true;
    (void)workqueue_try_run(app_work, wifi_update);
}

static void app_cycle_brightness(void)
{
    app_config_lock();
    app_config_t cfg;
    app_config_copy(&cfg);
    if (cfg.bright_mode == BRIGHT_MODE_AUTO)
    {
        cfg.bright_mode = BRIGHT_MODE_MANUAL;
        cfg.manual_bright = 100u;
    }
    else if (cfg.manual_bright >= 80u)
    {
        cfg.manual_bright = 50u;
    }
    else if (cfg.manual_bright >= 30u)
    {
        cfg.manual_bright = 15u;
    }
    else if (cfg.manual_bright > 0u)
    {
        cfg.manual_bright = 0u;
    }
    else
    {
        cfg.bright_mode = BRIGHT_MODE_AUTO;
    }
    uint8_t mode = cfg.bright_mode;
    app_config_commit(&cfg);
    app_config_unlock();

    app_apply_brightness();
    printf("[KEY] brightness -> %s (%u%%)\n",
           mode == BRIGHT_MODE_AUTO ? "AUTO" : "MANUAL",
           (unsigned int)ui_get_backlight());
}

static bool app_wake_if_off(void)
{
    if (ui_get_backlight() == 0u)
    {
        app_config_lock();
        app_config_t cfg;
        app_config_copy(&cfg);
        cfg.bright_mode = BRIGHT_MODE_AUTO;
        app_config_commit(&cfg);
        app_config_unlock();
        app_apply_brightness();
        printf("[KEY] wake screen (AUTO %u%%)\n", (unsigned int)ui_get_backlight());
        return true;
    }
    return false;
}

static void save_and_refresh_job(void)
{
    (void)app_config_save();
    manual_refresh_job();
}

static void app_process_key_event(key_id_t id, key_event_t evt)
{
    switch (id)
    {
    case KEY_ID_NEXT: /* PE7: next page (long-press -> home) */
        if (evt == KEY_EVT_SINGLE_CLICK)
        {
            if (!app_wake_if_off())
                app_next_page();
        }
        else if (evt == KEY_EVT_LONG_PRESS)
        {
            (void)app_wake_if_off();
            app_switch_page(APP_PAGE_MAIN);
        }
        break;

    case KEY_ID_PREV: /* PE8: prev page (long-press -> home) */
        if (evt == KEY_EVT_SINGLE_CLICK)
        {
            if (!app_wake_if_off())
                app_prev_page();
        }
        else if (evt == KEY_EVT_LONG_PRESS)
        {
            (void)app_wake_if_off();
            app_switch_page(APP_PAGE_MAIN);
        }
        break;

    case KEY_ID_BRIGHT: /* PE9: cycle brightness (long-press -> toggle screen off) */
        if (evt == KEY_EVT_SINGLE_CLICK)
        {
            app_cycle_brightness();
        }
        else if (evt == KEY_EVT_LONG_PRESS)
        {
            if (ui_get_backlight() > 0u)
            {
                app_config_lock();
                app_config_t cfg;
                app_config_copy(&cfg);
                cfg.bright_mode = BRIGHT_MODE_MANUAL;
                cfg.manual_bright = 0u;
                app_config_commit(&cfg);
                app_config_unlock();
                app_apply_brightness();
                printf("[KEY] PE9 long-press: screen OFF (0%%)\n");
            }
            else
            {
                app_config_lock();
                app_config_t cfg;
                app_config_copy(&cfg);
                cfg.bright_mode = BRIGHT_MODE_AUTO;
                app_config_commit(&cfg);
                app_config_unlock();
                app_apply_brightness();
                printf("[KEY] PE9 long-press: screen ON (AUTO %u%%)\n",
                       (unsigned int)ui_get_backlight());
            }
        }
        break;

    case KEY_ID_REFRESH: /* PE10: refresh now (long-press -> save config + refresh) */
        if (evt == KEY_EVT_SINGLE_CLICK)
        {
            (void)app_wake_if_off();
            printf("[KEY] PE10 click: refreshing SNTP + weather...\n");
            app_request_refresh();
        }
        else if (evt == KEY_EVT_LONG_PRESS)
        {
            (void)app_wake_if_off();
            printf("[KEY] PE10 long-press: saving config to Flash & refreshing...\n");
            (void)workqueue_try_run(app_work, save_and_refresh_job);
        }
        break;

    case KEY_ID_PA0: /* Onboard PA0 fallback */
    default:
        if (evt == KEY_EVT_SINGLE_CLICK)
        {
            if (!app_wake_if_off())
                app_next_page();
        }
        else if (evt == KEY_EVT_DOUBLE_CLICK)
        {
            app_cycle_brightness();
        }
        else if (evt == KEY_EVT_LONG_PRESS)
        {
            (void)app_wake_if_off();
            printf("[KEY] PA0 long-press: refreshing SNTP + weather...\n");
            app_request_refresh();
        }
        break;
    }
}

static void app_input_task(void *param)
{
    (void)param;
    app_key_msg_t msg;
    while (1)
    {
        if (xQueueReceive(key_event_queue, &msg, portMAX_DELAY) == pdPASS)
        {
            app_process_key_event(msg.id, msg.evt);
        }
    }
}

void app_input_init(void)
{
    if (key_event_queue == NULL)
    {
        key_event_queue = xQueueCreate(16, sizeof(app_key_msg_t));
        configASSERT(key_event_queue);
        xTaskCreate(app_input_task, "input", 512, NULL, 6, NULL);
    }
}

void app_handle_key_event(key_id_t id, key_event_t evt)
{
    if (key_event_queue != NULL)
    {
        app_key_msg_t msg = { id, evt };
        (void)xQueueSend(key_event_queue, &msg, 0);
    }
}

static unsigned int task_stack_hwm_words(const char *name)
{
    TaskHandle_t h = xTaskGetHandle(name);
    return (h != NULL) ? (unsigned int)uxTaskGetStackHighWaterMark(h) : 0u;
}

void app_print_status(void)
{
    app_config_t cfg;
    app_config_copy(&cfg);
    uint32_t d = uptime_seconds / 86400u;
    uint32_t h = (uptime_seconds % 86400u) / 3600u;
    uint32_t m = (uptime_seconds % 3600u) / 60u;
    uint32_t s = uptime_seconds % 60u;

    printf("\n=== WeatherClock Status (%s) ===\n", APP_VERSION);
    printf("  Uptime    : %lud %02lu:%02lu:%02lu | Page: %d/3\n",
           (unsigned long)d, (unsigned long)h, (unsigned long)m, (unsigned long)s,
           (int)current_page + 1);
    printf("  RTC       : %04u-%02u-%02u %02u:%02u:%02u (%s)\n",
           cached_time.year, cached_time.month, cached_time.day,
           cached_time.hour, cached_time.minute, cached_time.second,
           rtc_is_using_lse() ? "LSE" : "LSI");
    printf("  Wi-Fi     : %s | SSID: %s | IP: %s | RSSI: %d dBm\n",
           wifi_last_info.connected ? "Connected" : "Lost",
           wifi_last_info.connected ? wifi_last_info.ssid : cfg.wifi_ssid,
           wifi_ip, wifi_last_info.rssi);
    printf("  SHT30     : %s", sht30_valid ? "" : "N/A\n");
    if (sht30_valid)
        printf("%.1f C, %.1f %%\n", cached_inner_temp, cached_inner_hum);
    printf("  Weather   : loc='%s' | key=%s | outdoor=%.1f C (code %d) | forecast=%u days\n",
           cfg.weather_loc,
           cfg.weather_key[0] ? "***" : "(empty)",
           cached_outdoor.temperature, cached_outdoor.weather_code,
           (unsigned int)cached_forecast.count);
    printf("  Backlight : %s (%u%%, day=%u%%, night=%u%%)\n",
           cfg.bright_mode == BRIGHT_MODE_AUTO ? "AUTO" : "MANUAL",
           (unsigned int)ui_get_backlight(),
           (unsigned int)cfg.day_bright, (unsigned int)cfg.night_bright);
    printf("  Key PA0   : active-%s (cfg=%u)\n",
           key_is_active_high() ? "HIGH" : "LOW",
           (unsigned int)cfg.key_polarity);
    printf("  ExtKeys   : PE7=%s PE8=%s PE9=%s PE10=%s (pull-up, active-LOW)\n",
           key_get_pin_level(KEY_ID_NEXT)    ? "HIGH" : "LOW",
           key_get_pin_level(KEY_ID_PREV)    ? "HIGH" : "LOW",
           key_get_pin_level(KEY_ID_BRIGHT)  ? "HIGH" : "LOW",
           key_get_pin_level(KEY_ID_REFRESH) ? "HIGH" : "LOW");
    printf("  Reset/WDT : Reset=%s | WDT mask=0x%02lx/0x%02lx\n",
           board_reset_reason_str(),
           (unsigned long)board_wdt_get_mask(),
           (unsigned long)WDT_REQUIRED_MASK);
    printf("  Heap      : Free=%u B, MinEver=%u B\n",
           (unsigned int)xPortGetFreeHeapSize(),
           (unsigned int)xPortGetMinimumEverFreeHeapSize());
    printf("  StackHWM  : ui=%u wq=%u input=%u cli=%u tmr=%u (words)\n",
           task_stack_hwm_words("ui"),
           task_stack_hwm_words("workqueue"),
           task_stack_hwm_words("input"),
           task_stack_hwm_words("cli"),
           task_stack_hwm_words("Tmr Svc"));
    printf("  FlashCfg  : %s (slot %ld / 512)\n",
           app_config_is_saved() ? "Saved" : "Defaults",
           (long)app_config_active_slot());
    printf("====================================\n");
}

static void app_work(void *param)
{
    app_job_t job = (app_job_t)param;
    job();
}

static void work_timer_cb(TimerHandle_t timer)
{
    app_job_t job = (app_job_t)pvTimerGetTimerID(timer);
    if (!workqueue_try_run(app_work, job))
        printf("[WQ] queue full, drop job\n");
}

static void app_timer_cb(TimerHandle_t timer)
{
    app_job_t job = (app_job_t)pvTimerGetTimerID(timer);
    job();
}

void app_init(bool wifi_connected)
{
    page_mutex = xSemaphoreCreateMutex();
    configASSERT(page_mutex);

    memset(&wifi_last_info, 0, sizeof(wifi_last_info));
    wifi_last_info.connected = wifi_connected;
    wifi_state_inited = !wifi_connected;
    wifi_last_reconnect_tick = xTaskGetTickCount();
    resolve_display_city();

    time_update_timer = xTimerCreate("time update", pdMS_TO_TICKS(TIME_UPDATE_INTERVAL), pdTRUE, time_update, app_timer_cb);
    time_sync_timer = xTimerCreate("time sync", pdMS_TO_TICKS(TIME_SYNC_RETRY_INTERVAL), pdFALSE, time_sync, work_timer_cb);
    wifi_update_timer = xTimerCreate("wifi update", pdMS_TO_TICKS(WIFI_UPDATE_INTERVAL), pdTRUE, wifi_update, work_timer_cb);
    inner_update_timer = xTimerCreate("inner update", pdMS_TO_TICKS(INNER_UPDATE_INTERVAL), pdTRUE, inner_update, work_timer_cb);
    outdoor_update_timer = xTimerCreate("outdoor update", pdMS_TO_TICKS(OUTDOOR_UPDATE_INTERVAL), pdTRUE, outdoor_update, work_timer_cb);

    workqueue_run(app_work, inner_update);
    if (wifi_connected)
    {
        workqueue_run(app_work, wifi_update);
        workqueue_run(app_work, time_sync);
        workqueue_run(app_work, outdoor_update);
    }

    xTimerStart(time_update_timer, 0);
    xTimerStart(time_sync_timer, 0);
    xTimerStart(wifi_update_timer, 0);
    xTimerStart(inner_update_timer, 0);
    xTimerStart(outdoor_update_timer, 0);
}
