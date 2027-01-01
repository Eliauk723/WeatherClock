#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "console.h"
#include "esp_at.h"
#include "key.h"
#include "app_config.h"
#include "app.h"
#include "cli.h"

#define CLI_LINE_MAX    192u
#define CLI_MAX_ARGS    6u

static TaskHandle_t cli_task_handle;

static int cli_tokenize(char *line, char *argv[], int max_args)
{
    int argc = 0;
    char *p = line;

    while (*p != '\0' && argc < max_args)
    {
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '\0')
            break;

        if (*p == '"')
        {
            p++;
            argv[argc++] = p;
            while (*p != '\0' && *p != '"')
                p++;
            if (*p == '"')
                *p++ = '\0';
        }
        else
        {
            argv[argc++] = p;
            while (*p != '\0' && *p != ' ' && *p != '\t')
                p++;
            if (*p != '\0')
                *p++ = '\0';
        }
    }
    return argc;
}

static void cli_print_help(void)
{
    printf(
        "\n--- WeatherClock Serial CLI (115200 8N1) ---\n"
        "  help                         Show this help\n"
        "  status                       Show system, Wi-Fi, sensor & config status\n"
        "  wifi <ssid> <pwd>            Set Wi-Fi credentials, save & reconnect\n"
        "  city <location> [label]      Set weather city (quote spaces) & refresh\n"
        "  key <api_key>                Set Seniverse API key, save & refresh\n"
        "  bright <auto|0-100>          Set backlight mode or manual percent\n"
        "  bright day|night <1-100>     Set auto day/night brightness\n"
        "  keypol <auto|high|low>       Set PA0 button active polarity & save\n"
        "  page <1|2|3|next|prev>       Switch display page\n"
        "  refresh                      Force SNTP + weather + 3-day refresh\n"
        "  log <on|off>                 Toggle masked ESP-AT debug logging\n"
        "  save                         Save current config to Flash Sector 7\n"
        "  reset                        Restore factory defaults (secrets.h)\n"
        "--------------------------------------------\n"
    );
}

static void cli_handle_line(char *line)
{
    char *argv[CLI_MAX_ARGS];
    int argc = cli_tokenize(line, argv, CLI_MAX_ARGS);
    if (argc == 0)
        return;

    if (strcmp(argv[0], "help") == 0 || strcmp(argv[0], "?") == 0)
    {
        cli_print_help();
    }
    else if (strcmp(argv[0], "status") == 0)
    {
        app_print_status();
    }
    else if (strcmp(argv[0], "wifi") == 0)
    {
        if (argc < 3)
        {
            printf("[CLI] usage: wifi <ssid> <pwd>\n");
            return;
        }
        app_config_lock();
        app_config_t cfg;
        app_config_copy(&cfg);
        snprintf(cfg.wifi_ssid, sizeof(cfg.wifi_ssid), "%s", argv[1]);
        snprintf(cfg.wifi_passwd, sizeof(cfg.wifi_passwd), "%s", argv[2]);
        app_config_commit(&cfg);
        app_config_save();
        printf("[CLI] Wi-Fi updated to '%s', reconnecting...\n", cfg.wifi_ssid);
        app_config_unlock();
        app_request_wifi_reconnect();
    }
    else if (strcmp(argv[0], "city") == 0)
    {
        if (argc < 2)
        {
            printf("[CLI] usage: city <location> [label]\n");
            return;
        }
        app_config_lock();
        app_config_t cfg;
        app_config_copy(&cfg);
        snprintf(cfg.weather_loc, sizeof(cfg.weather_loc), "%s", argv[1]);
        if (argc >= 3)
            snprintf(cfg.city_label, sizeof(cfg.city_label), "%s", argv[2]);
        else
            cfg.city_label[0] = '\0';
        app_config_commit(&cfg);
        app_config_save();
        printf("[CLI] city set to '%s', refreshing weather...\n", cfg.weather_loc);
        app_config_unlock();
        app_request_refresh();
    }
    else if (strcmp(argv[0], "key") == 0)
    {
        if (argc < 2)
        {
            printf("[CLI] usage: key <api_key>\n");
            return;
        }
        app_config_lock();
        app_config_t cfg;
        app_config_copy(&cfg);
        snprintf(cfg.weather_key, sizeof(cfg.weather_key), "%s", argv[1]);
        app_config_commit(&cfg);
        app_config_save();
        app_config_unlock();
        printf("[CLI] API key updated, refreshing weather...\n");
        app_request_refresh();
    }
    else if (strcmp(argv[0], "bright") == 0)
    {
        if (argc < 2)
        {
            printf("[CLI] usage: bright <auto|0-100> | bright day|night <1-100>\n");
            return;
        }
        app_config_lock();
        app_config_t cfg;
        app_config_copy(&cfg);
        if (strcmp(argv[1], "auto") == 0)
        {
            cfg.bright_mode = BRIGHT_MODE_AUTO;
        }
        else if (strcmp(argv[1], "day") == 0 && argc >= 3)
        {
            int v = atoi(argv[2]);
            if (v < 5) v = 5;
            if (v > 100) v = 100;
            cfg.day_bright = (uint8_t)v;
        }
        else if (strcmp(argv[1], "night") == 0 && argc >= 3)
        {
            int v = atoi(argv[2]);
            if (v < 1) v = 1;
            if (v > 100) v = 100;
            cfg.night_bright = (uint8_t)v;
        }
        else
        {
            int v = atoi(argv[1]);
            if (v < 0) v = 0;
            if (v > 100) v = 100;
            cfg.bright_mode = BRIGHT_MODE_MANUAL;
            cfg.manual_bright = (uint8_t)v;
        }
        app_config_commit(&cfg);
        app_config_save();
        app_config_unlock();
        app_apply_brightness();
    }
    else if (strcmp(argv[0], "keypol") == 0)
    {
        if (argc < 2)
        {
            printf("[CLI] usage: keypol <auto|high|low>\n");
            return;
        }
        uint8_t pol;
        if (strcmp(argv[1], "auto") == 0)
            pol = CFG_KEY_POL_AUTO;
        else if (strcmp(argv[1], "high") == 0)
            pol = CFG_KEY_POL_HIGH;
        else if (strcmp(argv[1], "low") == 0)
            pol = CFG_KEY_POL_LOW;
        else
        {
            printf("[CLI] invalid keypol: %s\n", argv[1]);
            return;
        }
        app_config_lock();
        app_config_t cfg;
        app_config_copy(&cfg);
        cfg.key_polarity = pol;
        app_config_commit(&cfg);
        key_set_polarity((key_pol_t)pol);
        app_config_save();
        app_config_unlock();
    }
    else if (strcmp(argv[0], "page") == 0)
    {
        if (argc < 2 || strcmp(argv[1], "next") == 0)
        {
            app_next_page();
        }
        else if (strcmp(argv[1], "prev") == 0)
        {
            app_prev_page();
        }
        else
        {
            int p = atoi(argv[1]);
            if (p >= 1 && p <= 3)
                app_switch_page((app_page_t)(p - 1));
            else
                printf("[CLI] usage: page <1|2|3|next|prev>\n");
        }
    }
    else if (strcmp(argv[0], "refresh") == 0)
    {
        printf("[CLI] manual refresh triggered\n");
        app_request_refresh();
    }
    else if (strcmp(argv[0], "log") == 0 && argc >= 2)
    {
        bool en = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
        esp_at_set_debug(en);
        printf("[CLI] AT debug log: %s\n", en ? "ON" : "OFF");
    }
    else if (strcmp(argv[0], "save") == 0)
    {
        if (app_config_save())
            printf("[CLI] config saved\n");
        else
            printf("[CLI] config save failed\n");
    }
    else if (strcmp(argv[0], "reset") == 0)
    {
        if (app_config_reset_factory())
        {
            app_config_t cfg;
            app_config_copy(&cfg);
            key_set_polarity((key_pol_t)cfg.key_polarity);
            app_apply_brightness();
            app_request_wifi_reconnect();
            app_request_refresh();
        }
    }
    else
    {
        printf("[CLI] unknown command '%s' (type 'help')\n", argv[0]);
    }
}

static void cli_task(void *param)
{
    (void)param;
    char line[CLI_LINE_MAX];
    size_t pos = 0;

    console_set_rx_notify_task(xTaskGetCurrentTaskHandle());

    while (1)
    {
        uint8_t ch;
        bool had_data = false;

        while (console_read_byte(&ch))
        {
            had_data = true;
            if (ch == '\r' || ch == '\n')
            {
                if (pos > 0)
                {
                    line[pos] = '\0';
                    cli_handle_line(line);
                    pos = 0;
                }
            }
            else if (ch == '\b' || ch == 0x7Fu)
            {
                if (pos > 0)
                    pos--;
            }
            else if (pos < sizeof(line) - 1u)
            {
                line[pos++] = (char)ch;
            }
        }

        if (!had_data)
        {
            uint32_t notified = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(pos > 0 ? 250 : 100));
            if (notified == 0u && pos > 0)
            {
                /* Also support serial tools that send a command packet without CR/LF */
                line[pos] = '\0';
                cli_handle_line(line);
                pos = 0;
            }
        }
    }
}

void cli_init(void)
{
    xTaskCreate(cli_task, "cli", 512, NULL, 4, &cli_task_handle);
}
