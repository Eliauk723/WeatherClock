#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "board.h"
#include "st7789.h"
#include "ui.h"
#include "font.h"
#include "image.h"

typedef enum
{
    UI_ACTION_FILL_COLOR,
    UI_ACTION_WRITE_STRING,
    UI_ACTION_DRAW_IMAGE,
} ui_action_t;

typedef struct
{
    ui_action_t action;
    union
    {
        struct
        {
            uint16_t x1;
            uint16_t y1;
            uint16_t x2;
            uint16_t y2;
            uint16_t color;
        } fill_color;
        struct
        {
            uint16_t x;
            uint16_t y;
            char str[48];
            uint16_t color;
            uint16_t bg_color;
            const font_t *font;
        } write_string;
        struct
        {
            uint16_t x;
            uint16_t y;
            const image_t *image;
        } draw_image;
    };
} ui_message_t;

static QueueHandle_t ui_queue;

static void ui_func(void *param)
{
    (void)param;
    ui_message_t msg;

    st7789_init();

    while (1)
    {
        if (xQueueReceive(ui_queue, &msg, pdMS_TO_TICKS(2000)) != pdPASS)
        {
            board_wdt_checkin(WDT_BIT_UI);
            continue;
        }

        switch (msg.action)
        {
        case UI_ACTION_FILL_COLOR:
            st7789_fill_color(msg.fill_color.x1, msg.fill_color.y1,
                              msg.fill_color.x2, msg.fill_color.y2,
                              msg.fill_color.color);
            break;
        case UI_ACTION_WRITE_STRING:
            st7789_write_string(msg.write_string.x, msg.write_string.y,
                                msg.write_string.str,
                                msg.write_string.color, msg.write_string.bg_color,
                                msg.write_string.font);
            break;
        case UI_ACTION_DRAW_IMAGE:
            st7789_draw_image(msg.draw_image.x, msg.draw_image.y,
                              msg.draw_image.image);
            break;
        default:
            printf("Unknown UI action: %d\n", msg.action);
            break;
        }

        board_wdt_checkin(WDT_BIT_UI);
    }
}

void ui_init(void)
{
    ui_queue = xQueueCreate(32, sizeof(ui_message_t));
    configASSERT(ui_queue);
    xTaskCreate(ui_func, "ui", 1024, NULL, 8, NULL);
}

void ui_fill_color(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t color)
{
    ui_message_t msg;
    msg.action = UI_ACTION_FILL_COLOR;
    msg.fill_color.x1 = x1;
    msg.fill_color.y1 = y1;
    msg.fill_color.x2 = x2;
    msg.fill_color.y2 = y2;
    msg.fill_color.color = color;

    xQueueSend(ui_queue, &msg, portMAX_DELAY);
}

static bool ui_write_string_enqueue(uint16_t x, uint16_t y, const char *str, uint16_t color, uint16_t bg_color, const font_t *font, TickType_t ticks_to_wait)
{
    ui_message_t msg;
    msg.action = UI_ACTION_WRITE_STRING;
    msg.write_string.x = x;
    msg.write_string.y = y;
    snprintf(msg.write_string.str, sizeof(msg.write_string.str), "%s", str != NULL ? str : "");
    msg.write_string.color = color;
    msg.write_string.bg_color = bg_color;
    msg.write_string.font = font;

    return xQueueSend(ui_queue, &msg, ticks_to_wait) == pdPASS;
}

void ui_write_string(uint16_t x, uint16_t y, const char *str, uint16_t color, uint16_t bg_color, const font_t *font)
{
    (void)ui_write_string_enqueue(x, y, str, color, bg_color, font, portMAX_DELAY);
}

bool ui_write_string_try(uint16_t x, uint16_t y, const char *str, uint16_t color, uint16_t bg_color, const font_t *font)
{
    if (!ui_write_string_enqueue(x, y, str, color, bg_color, font, 0))
    {
        printf("[UI] queue full, drop text\n");
        return false;
    }
    return true;
}

void ui_draw_image(uint16_t x, uint16_t y, const image_t *image)
{
    ui_message_t msg;
    msg.action = UI_ACTION_DRAW_IMAGE;
    msg.draw_image.x = x;
    msg.draw_image.y = y;
    msg.draw_image.image = image;

    xQueueSend(ui_queue, &msg, portMAX_DELAY);
}

void ui_set_backlight(uint8_t percent)
{
    st7789_set_backlight_percent(percent);
}

uint8_t ui_get_backlight(void)
{
    return st7789_get_backlight_percent();
}

uint32_t ui_queue_spaces_available(void)
{
    if (ui_queue == NULL)
        return 0u;
    return (uint32_t)uxQueueSpacesAvailable(ui_queue);
}
