#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "ui.h"
#include "page.h"

static const uint16_t color_bg_header = mkcolor(45, 58, 78);
static const uint16_t color_bg_card   = mkcolor(254, 135, 75);
static const uint16_t color_white     = mkcolor(255, 255, 255);
static const uint16_t color_black     = mkcolor(0, 0, 0);
static const uint16_t color_subtext   = mkcolor(52, 34, 24);
static const uint16_t color_tag       = mkcolor(200, 214, 229);

static void format_header_time(const rtc_date_time_t *cur_time, bool has_time, char out[16])
{
    if (has_time && cur_time != NULL)
    {
        char sep = (cur_time->second % 2 == 0) ? ':' : ' ';
        snprintf(out, 16, "%02u%c%02u 2/3", cur_time->hour, sep, cur_time->minute);
    }
    else
    {
        snprintf(out, 16, "--:-- 2/3");
    }
}

void forecast_page_redraw_time(const rtc_date_time_t *cur_time)
{
    if (cur_time == NULL)
        return;
    char right_tag[16];
    format_header_time(cur_time, true, right_tag);
    (void)ui_write_string_try(144, 20, right_tag, color_tag, color_bg_header, &font16_maple);
}

void forecast_page_display(const weather_forecast_t *fc, const char *city_label,
                           const rtc_date_time_t *cur_time, bool has_time)
{
    (void)city_label;
    ui_fill_color(0, 0, UI_WIDTH - 1, UI_HEIGHT - 1, color_black);

    /* Top header bar */
    ui_fill_color(15, 12, 224, 44, color_bg_header);
    ui_write_string(23, 18, "三日预报", color_white, color_bg_header, &font20_maple_bold);

    char right_tag[16];
    format_header_time(cur_time, has_time, right_tag);
    ui_write_string(144, 20, right_tag, color_tag, color_bg_header, &font16_maple);

    static const char *day_titles[3] = { "今天", "明天", "后天" };

    for (uint8_t i = 0; i < 3u; i++)
    {
        uint16_t y1 = (uint16_t)(52u + i * 86u);
        uint16_t y2 = (uint16_t)(y1 + 78u);
        ui_fill_color(15, y1, 224, y2, color_bg_card);

        ui_write_string(23, y1 + 14u, day_titles[i], color_black, color_bg_card, &font20_maple_bold);

        if (fc != NULL && i < fc->count)
        {
            const weather_day_t *d = &fc->days[i];
            char mmdd[8] = "--/--";
            if (strlen(d->date) >= 10u)
                snprintf(mmdd, sizeof(mmdd), "%.2s/%.2s", d->date + 5, d->date + 8);
            ui_write_string(23, y1 + 44u, mmdd, color_subtext, color_bg_card, &font16_maple);

            ui_draw_image(72, y1 + 12u, page_select_weather_icon(d->code_day));

            ui_write_string(134, y1 + 14u, weather_code_to_cn(d->code_day),
                            color_black, color_bg_card, &font20_maple_bold);

            char temp_str[16];
            snprintf(temp_str, sizeof(temp_str), "%d~%d℃", d->low, d->high);
            ui_write_string(134, y1 + 44u, temp_str, color_black, color_bg_card, &font20_maple_bold);
        }
        else
        {
            ui_write_string(23, y1 + 44u, "--/--", color_subtext, color_bg_card, &font16_maple);
            ui_draw_image(72, y1 + 12u, &icon_na);
            ui_write_string(134, y1 + 28u, "等待更新", color_black, color_bg_card, &font20_maple_bold);
        }
    }
}
