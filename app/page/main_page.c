#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "rtc.h"
#include "ui.h"
#include "page.h"

static const uint16_t color_bg_time = mkcolor(248, 248, 248);
static const uint16_t color_bg_inner = mkcolor(136, 217, 234);
static const uint16_t color_bg_outdoor = mkcolor(254, 135, 75);

const image_t *page_select_weather_icon(int code)
{
    if (code == 0 || code == 2 || code == 38)
        return &icon_qing;
    if (code == 1 || code == 3)
        return &icon_yueliang;
    if (code == 4 || code == 9)
        return &icon_yintian;
    if (code == 5 || code == 6 || code == 7 || code == 8)
        return &icon_duoyun;
    if (code == 10 || (code >= 13 && code <= 19))
        return &icon_zhongyu;
    if (code == 11 || code == 12)
        return &icon_leizhenyu;
    if (code >= 20 && code <= 25)
        return &icon_zhongxue;
    return &icon_na;
}

static void format_time_str(const rtc_date_time_t *t, char out[8])
{
    char comma = (t->second % 2 == 0) ? ':' : ' ';
    snprintf(out, 8, "%02u%c%02u", t->hour, comma, t->minute);
}

static void format_date_str(const rtc_date_time_t *d, char out[32])
{
    snprintf(out, 32, "%04u/%02u/%02u 星期%s", d->year, d->month, d->day,
        d->weekday == 1 ? "一" :
        d->weekday == 2 ? "二" :
        d->weekday == 3 ? "三" :
        d->weekday == 4 ? "四" :
        d->weekday == 5 ? "五" :
        d->weekday == 6 ? "六" :
        d->weekday == 7 ? "天" : "X");
}

void main_page_display(const app_main_snapshot_t *snap)
{
    ui_fill_color(0, 0, UI_WIDTH - 1, UI_HEIGHT - 1, mkcolor(0, 0, 0));

    do {
        ui_fill_color(15, 15, 224, 154, color_bg_time);
        ui_draw_image(23, 20, &icon_wifi);
        main_page_redraw_wifi_ssid((snap != NULL && snap->wifi_connected) ? snap->wifi_ssid : "wifi lost");
        if (snap != NULL && snap->has_time)
        {
            char tstr[8];
            char dstr[32];
            format_time_str(&snap->time, tstr);
            format_date_str(&snap->time, dstr);
            ui_write_string(25, 42, tstr, mkcolor(0, 0, 0), color_bg_time, &font76_maple_extrabold);
            ui_write_string(35, 121, dstr, mkcolor(143, 143, 143), color_bg_time, &font20_maple_bold);
        }
        else
        {
            ui_write_string(25, 42, "--:--", mkcolor(0, 0, 0), color_bg_time, &font76_maple_extrabold);
            ui_write_string(35, 121, "----/--/-- 星期四", mkcolor(143, 143, 143), color_bg_time, &font20_maple_bold);
        }
    } while (0);

    do {
        ui_fill_color(15, 165, 114, 304, color_bg_inner);
        ui_write_string(19, 170, "室内环境", mkcolor(0, 0, 0), color_bg_inner, &font24_maple_semibold);
        ui_write_string(86, 194, "℃", mkcolor(0, 0, 0), color_bg_inner, &font24_maple_semibold);
        ui_write_string(91, 262, "%", mkcolor(0, 0, 0), color_bg_inner, &font32_maple_bold);
        main_page_redraw_inner_temperature((snap != NULL && snap->sht30_valid) ? snap->inner_temp : 999.9f);
        main_page_redraw_inner_humidity((snap != NULL && snap->sht30_valid) ? snap->inner_hum : 999.9f);
    } while (0);

    do {
        ui_fill_color(125, 165, 224, 304, color_bg_outdoor);
        ui_write_string(192, 192, "℃", mkcolor(0, 0, 0), color_bg_outdoor, &font24_maple_semibold);
        ui_draw_image(139, 239, &icon_wenduji);
        main_page_redraw_outdoor_city((snap != NULL && snap->city != NULL && snap->city[0] != '\0') ? snap->city : "福州");
        main_page_redraw_outdoor_temperature((snap != NULL && snap->outdoor_valid) ? snap->outdoor_temp : 999.9f);
        main_page_redraw_outdoor_weather_icon((snap != NULL && snap->outdoor_valid) ? snap->outdoor_code : -1);
    } while (0);
}

void main_page_redraw_wifi_ssid(const char *ssid)
{
    char trimmed[21];
    char str[21];
    const char *src = (ssid != NULL) ? ssid : "";
    size_t len = strlen(src);
    if (len > 20u)
    {
        memcpy(trimmed, src, 17u);
        trimmed[17] = '.';
        trimmed[18] = '.';
        trimmed[19] = '.';
        trimmed[20] = '\0';
        src = trimmed;
    }
    snprintf(str, sizeof(str), "%20s", src);
    ui_write_string(50, 23, str, mkcolor(143, 143, 143), color_bg_time, &font16_maple);
}

void main_page_redraw_time(const rtc_date_time_t *time)
{
    char str[8];
    format_time_str(time, str);
    (void)ui_write_string_try(25, 42, str, mkcolor(0, 0, 0), color_bg_time, &font76_maple_extrabold);
}

void main_page_redraw_date(const rtc_date_time_t *date)
{
    char str[32];
    format_date_str(date, str);
    (void)ui_write_string_try(35, 121, str, mkcolor(143, 143, 143), color_bg_time, &font20_maple_bold);
}

void main_page_redraw_inner_temperature(float temperature)
{
    char str[4] = "--";
    if (temperature > -10.0f && temperature <= 100.0f)
    {
        int temp = (int)lroundf(temperature);
        if (temp < -9) temp = -9;
        if (temp > 99) temp = 99;
        snprintf(str, sizeof(str), "%2d", temp);
    }
    ui_write_string(30, 192, str, mkcolor(0, 0, 0), color_bg_inner, &font54_maple_semibold);
}

void main_page_redraw_inner_humidity(float humidity)
{
    char str[4] = "--";
    if (humidity >= 0.0f && humidity <= 100.0f)
    {
        int hum = (int)lroundf(humidity);
        if (hum < 0) hum = 0;
        if (hum > 99) hum = 99;
        snprintf(str, sizeof(str), "%2d", hum);
    }
    ui_write_string(25, 239, str, mkcolor(0, 0, 0), color_bg_inner, &font64_maple_extrabold);
}

static bool font_supports_text(const font_t *font, const char *str)
{
    const unsigned char *p = (const unsigned char *)str;
    while (*p != '\0')
    {
        if (*p >= 0xA1u && *p <= 0xF7u && p[1] != '\0')
        {
            if (font->chinese == NULL)
                return false;
            char ch[3] = { (char)p[0], (char)p[1], '\0' };
            bool found = false;
            for (const font_chinese_t *c = font->chinese; c->name != NULL; c++)
            {
                if (strcmp(c->name, ch) == 0)
                {
                    found = true;
                    break;
                }
            }
            if (!found)
                return false;
            p += 2;
        }
        else
        {
            if (font->ascii_model == NULL)
                return false;
            p += 1;
        }
    }
    return true;
}

void main_page_redraw_outdoor_city(const char *city)
{
    const uint16_t card_x = 125;
    const uint16_t card_width = 100;
    const char *src = (city != NULL) ? city : "";

    ui_fill_color(125, 168, 224, 194, color_bg_outdoor);

    /* Clip text to fit within card_width without splitting GB2312 characters */
    char str[17];
    size_t out_len = 0;
    uint16_t text_width = 0;
    const uint16_t char_size = font24_maple_semibold.size;
    const unsigned char *p = (const unsigned char *)src;
    while (*p != '\0')
    {
        if (*p >= 0xA1u && *p <= 0xF7u && p[1] != '\0')
        {
            if (text_width + char_size > card_width || out_len + 2u >= sizeof(str))
                break;
            str[out_len++] = (char)p[0];
            str[out_len++] = (char)p[1];
            text_width += char_size;
            p += 2;
        }
        else
        {
            uint16_t w = char_size / 2u;
            if (text_width + w > card_width || out_len + 1u >= sizeof(str))
                break;
            str[out_len++] = (char)p[0];
            text_width += w;
            p += 1;
        }
    }
    str[out_len] = '\0';

    const font_t *font = font_supports_text(&font24_maple_semibold, str)
                         ? &font24_maple_semibold
                         : &font24_maple_bold;

    uint16_t startx = card_x + (card_width - text_width) / 2u;
    ui_write_string(startx, 170, str, mkcolor(0, 0, 0), color_bg_outdoor, font);
}

void main_page_redraw_outdoor_temperature(float temperature)
{
    char str[4] = "--";
    if (temperature > -10.0f && temperature <= 100.0f)
    {
        int temp = (int)lroundf(temperature);
        if (temp < -9) temp = -9;
        if (temp > 99) temp = 99;
        snprintf(str, sizeof(str), "%2d", temp);
    }
    ui_write_string(135, 190, str, mkcolor(0, 0, 0), color_bg_outdoor, &font54_maple_bold);
}

void main_page_redraw_outdoor_weather_icon(int code)
{
    ui_draw_image(166, 240, page_select_weather_icon(code));
}
