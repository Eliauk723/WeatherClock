#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "ui.h"
#include "app_config.h"
#include "page.h"

static const uint16_t color_bg_header = mkcolor(45, 58, 78);
static const uint16_t color_bg_net    = mkcolor(240, 244, 248);
static const uint16_t color_bg_env    = mkcolor(136, 217, 234);
static const uint16_t color_bg_sys    = mkcolor(254, 216, 164);
static const uint16_t color_black     = mkcolor(0, 0, 0);
static const uint16_t color_white     = mkcolor(255, 255, 255);
static const uint16_t color_ok        = mkcolor(16, 130, 62);
static const uint16_t color_err       = mkcolor(200, 40, 40);

static app_diag_snapshot_t last_snap;
static bool snap_valid = false;

static void draw_net_fields(const app_diag_snapshot_t *s, bool force)
{
    if (force || s->wifi_connected != last_snap.wifi_connected || s->wifi_rssi != last_snap.wifi_rssi)
    {
        ui_write_string(76, 58, s->wifi_connected ? "已连接" : "未连接",
                        s->wifi_connected ? color_ok : color_err, color_bg_net, &font20_maple_bold);
        char rssi_buf[12];
        if (s->wifi_connected)
            snprintf(rssi_buf, sizeof(rssi_buf), "%4ddBm", s->wifi_rssi);
        else
            snprintf(rssi_buf, sizeof(rssi_buf), "       ");
        ui_write_string(144, 61, rssi_buf, color_black, color_bg_net, &font16_maple);
    }

    if (force || strcmp(s->wifi_ssid, last_snap.wifi_ssid) != 0)
    {
        char ssid_buf[18];
        snprintf(ssid_buf, sizeof(ssid_buf), "%-17.17s", s->wifi_ssid);
        ui_write_string(76, 89, ssid_buf, color_black, color_bg_net, &font16_maple);
    }

    if (force || strcmp(s->wifi_ip, last_snap.wifi_ip) != 0)
    {
        char ip_buf[16];
        snprintf(ip_buf, sizeof(ip_buf), "%-15.15s", s->wifi_ip);
        ui_write_string(76, 117, ip_buf, color_black, color_bg_net, &font16_maple);
    }
}

static void draw_env_fields(const app_diag_snapshot_t *s, bool force)
{
    if (force || s->sht30_valid != last_snap.sht30_valid ||
        (int)(s->inner_temp * 10.0f) != (int)(last_snap.inner_temp * 10.0f) ||
        (int)(s->inner_hum * 10.0f) != (int)(last_snap.inner_hum * 10.0f))
    {
        char env_buf[20];
        if (s->sht30_valid)
            snprintf(env_buf, sizeof(env_buf), "%4.1fC  %4.1f%%  ", s->inner_temp, s->inner_hum);
        else
            snprintf(env_buf, sizeof(env_buf), "--.-C  --.-%%  ");
        ui_write_string(76, 161, env_buf, color_black, color_bg_env, &font16_maple);
    }

    if (force || s->bright_mode != last_snap.bright_mode ||
        s->bright_percent != last_snap.bright_percent ||
        s->rtc_lse != last_snap.rtc_lse)
    {
        ui_write_string(76, 188, (s->bright_mode == BRIGHT_MODE_AUTO) ? "自动" : "手动",
                        color_black, color_bg_env, &font20_maple_bold);
        char bl_buf[14];
        snprintf(bl_buf, sizeof(bl_buf), "%3u%% %s", (unsigned int)s->bright_percent,
                 s->rtc_lse ? "LSE" : "LSI");
        ui_write_string(124, 191, bl_buf, color_black, color_bg_env, &font16_maple);
    }
}

static void draw_sys_fields(const app_diag_snapshot_t *s, bool force)
{
    if (force || s->uptime_sec != last_snap.uptime_sec)
    {
        uint32_t d = s->uptime_sec / 86400u;
        uint32_t h = (s->uptime_sec % 86400u) / 3600u;
        uint32_t m = (s->uptime_sec % 3600u) / 60u;
        uint32_t sec = s->uptime_sec % 60u;
        char up_buf[20];
        snprintf(up_buf, sizeof(up_buf), "%02lud %02lu:%02lu:%02lu  ",
                 (unsigned long)d, (unsigned long)h, (unsigned long)m, (unsigned long)sec);
        ui_write_string(76, 243, up_buf, color_black, color_bg_sys, &font16_maple);
    }

    if (force || (s->free_heap / 100u) != (last_snap.free_heap / 100u) ||
        (s->min_heap / 100u) != (last_snap.min_heap / 100u) ||
        s->cfg_saved != last_snap.cfg_saved)
    {
        char mem_buf[16];
        snprintf(mem_buf, sizeof(mem_buf), "%4.1f/%4.1fK",
                 (double)s->free_heap / 1024.0, (double)s->min_heap / 1024.0);
        ui_write_string(76, 273, mem_buf, color_black, color_bg_sys, &font16_maple);
        ui_write_string(176, 270, s->cfg_saved ? "保存" : "默认",
                        s->cfg_saved ? color_ok : color_black, color_bg_sys, &font20_maple_bold);
    }
}

void diag_page_display(const app_diag_snapshot_t *snap)
{
    if (snap == NULL)
        return;

    ui_fill_color(0, 0, UI_WIDTH - 1, UI_HEIGHT - 1, color_black);

    /* Header */
    ui_fill_color(15, 12, 224, 44, color_bg_header);
    ui_write_string(23, 18, "系统状态", color_white, color_bg_header, &font20_maple_bold);
    ui_write_string(192, 20, "3/3", mkcolor(200, 214, 229), color_bg_header, &font16_maple);

    /* Card 1: Network */
    ui_fill_color(15, 52, 224, 142, color_bg_net);
    ui_write_string(23, 58, "网络:", color_black, color_bg_net, &font20_maple_bold);
    ui_write_string(23, 86, "名称:", color_black, color_bg_net, &font20_maple_bold);
    ui_write_string(23, 114, "地址:", color_black, color_bg_net, &font20_maple_bold);

    /* Card 2: Sensor & Backlight */
    ui_fill_color(15, 150, 224, 224, color_bg_env);
    ui_write_string(23, 158, "温湿:", color_black, color_bg_env, &font20_maple_bold);
    ui_write_string(23, 188, "背光:", color_black, color_bg_env, &font20_maple_bold);

    /* Card 3: System & Storage */
    ui_fill_color(15, 232, 224, 306, color_bg_sys);
    ui_write_string(23, 240, "运行:", color_black, color_bg_sys, &font20_maple_bold);
    ui_write_string(23, 270, "内存:", color_black, color_bg_sys, &font20_maple_bold);

    draw_net_fields(snap, true);
    draw_env_fields(snap, true);
    draw_sys_fields(snap, true);

    last_snap = *snap;
    snap_valid = true;
}

void diag_page_update(const app_diag_snapshot_t *snap)
{
    if (snap == NULL)
        return;
    if (!snap_valid)
    {
        diag_page_display(snap);
        return;
    }

    draw_net_fields(snap, false);
    draw_env_fields(snap, false);
    draw_sys_fields(snap, false);
    last_snap = *snap;
}
