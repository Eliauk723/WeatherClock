#ifndef __PAGE_H__
#define __PAGE_H__

#include <stdbool.h>
#include <stdint.h>
#include "rtc.h"
#include "image.h"
#include "weather.h"

typedef struct
{
    bool wifi_connected;
    char wifi_ssid[33];
    char wifi_ip[16];
    int wifi_rssi;
    bool sht30_valid;
    float inner_temp;
    float inner_hum;
    uint8_t bright_mode;
    uint8_t bright_percent;
    bool rtc_lse;
    uint32_t uptime_sec;
    uint32_t free_heap;
    uint32_t min_heap;
    bool cfg_saved;
} app_diag_snapshot_t;

void welcome_page_display(void);
void error_page_display(const char *msg);
void wifi_page_display(void);

typedef struct
{
    bool wifi_connected;
    const char *wifi_ssid;
    const char *city;
    bool has_time;
    rtc_date_time_t time;
    bool sht30_valid;
    float inner_temp;
    float inner_hum;
    bool outdoor_valid;
    float outdoor_temp;
    int outdoor_code;
} app_main_snapshot_t;

const image_t *page_select_weather_icon(int code);

void main_page_display(const app_main_snapshot_t *snap);
void main_page_redraw_wifi_ssid(const char *ssid);
void main_page_redraw_time(const rtc_date_time_t *time);
void main_page_redraw_date(const rtc_date_time_t *date);
void main_page_redraw_inner_temperature(float temperature);
void main_page_redraw_inner_humidity(float humidity);
void main_page_redraw_outdoor_city(const char *city);
void main_page_redraw_outdoor_temperature(float temperature);
void main_page_redraw_outdoor_weather_icon(int code);

void forecast_page_display(const weather_forecast_t *fc, const char *city_label,
                           const rtc_date_time_t *cur_time, bool has_time);
void forecast_page_redraw_time(const rtc_date_time_t *cur_time);

void diag_page_display(const app_diag_snapshot_t *snap);
void diag_page_update(const app_diag_snapshot_t *snap);

#endif /* __PAGE_H__ */
