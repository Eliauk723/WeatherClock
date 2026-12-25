#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "FreeRTOS.h"
#include "timers.h"
#include "stm32f4xx.h"
#include "tim_delay.h"
#include "key.h"

#define KEY_SCAN_PERIOD_MS      20u
#define KEY_DEBOUNCE_TICKS      2u      /* 40 ms */
#define KEY_LONG_PRESS_TICKS    60u     /* 1200 ms */
#define KEY_DBL_GAP_TICKS       16u     /* 320 ms (PA0 only) */

typedef struct
{
    GPIO_TypeDef *port;
    uint16_t pin;
    const char *name;
    bool enable_double_click;
} key_hw_t;

static const key_hw_t key_hw[KEY_ID_COUNT] =
{
    [KEY_ID_PA0]     = { GPIOA, GPIO_Pin_0,  "PA0",        true  },
    [KEY_ID_NEXT]    = { GPIOE, GPIO_Pin_7,  "KEY1(PE7)",  false },
    [KEY_ID_PREV]    = { GPIOE, GPIO_Pin_8,  "KEY2(PE8)",  false },
    [KEY_ID_BRIGHT]  = { GPIOE, GPIO_Pin_9,  "KEY3(PE9)",  false },
    [KEY_ID_REFRESH] = { GPIOE, GPIO_Pin_10, "KEY4(PE10)", false },
};

typedef struct
{
    bool armed;
    uint8_t stable_pressed;
    uint8_t raw_count;
    uint8_t last_raw;
    uint16_t hold_ticks;
    bool long_fired;
    bool wait_second_click;
    uint16_t gap_ticks;
} key_state_t;

static bool pa0_active_high = true;
static key_event_cb_t event_cb = NULL;
static TimerHandle_t key_scan_timer = NULL;
static key_state_t key_states[KEY_ID_COUNT];

static void key_gpio_config(GPIO_TypeDef *port, uint16_t pin, GPIOPuPd_TypeDef pupd)
{
    GPIO_InitTypeDef GPIO_InitStructure;
    GPIO_StructInit(&GPIO_InitStructure);
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN;
    GPIO_InitStructure.GPIO_PuPd = pupd;
    GPIO_InitStructure.GPIO_Speed = GPIO_Medium_Speed;
    GPIO_InitStructure.GPIO_Pin = pin;
    GPIO_Init(port, &GPIO_InitStructure);
}

static void key_reset_state(key_id_t id)
{
    memset(&key_states[id], 0, sizeof(key_states[id]));
    /* Only arm immediately if button is currently released (idle) */
    key_states[id].armed = !key_is_pressed(id);
}

void key_set_polarity(key_pol_t pa0_pol)
{
    if (pa0_pol == KEY_POL_HIGH)
    {
        pa0_active_high = true;
        key_gpio_config(GPIOA, GPIO_Pin_0, GPIO_PuPd_DOWN);
        printf("[KEY] PA0 polarity set: active-HIGH (pull-down)\n");
    }
    else if (pa0_pol == KEY_POL_LOW)
    {
        pa0_active_high = false;
        key_gpio_config(GPIOA, GPIO_Pin_0, GPIO_PuPd_UP);
        printf("[KEY] PA0 polarity set: active-LOW (pull-up)\n");
    }
    else
    {
        key_gpio_config(GPIOA, GPIO_Pin_0, GPIO_PuPd_UP);
        tim_delay_us(100);
        uint8_t pu = GPIO_ReadInputDataBit(GPIOA, GPIO_Pin_0);

        key_gpio_config(GPIOA, GPIO_Pin_0, GPIO_PuPd_DOWN);
        tim_delay_us(100);
        uint8_t pd = GPIO_ReadInputDataBit(GPIOA, GPIO_Pin_0);

        if (pu == 1u && pd == 1u)
        {
            pa0_active_high = false;
            key_gpio_config(GPIOA, GPIO_Pin_0, GPIO_PuPd_UP);
        }
        else
        {
            pa0_active_high = true;
            key_gpio_config(GPIOA, GPIO_Pin_0, GPIO_PuPd_DOWN);
        }

        printf("[KEY] PA0 auto-probe (pu=%u,pd=%u) -> active-%s\n",
               (unsigned int)pu, (unsigned int)pd, pa0_active_high ? "HIGH" : "LOW");
    }

    key_reset_state(KEY_ID_PA0);
}

bool key_is_active_high(void)
{
    return pa0_active_high;
}

uint8_t key_get_pin_level(key_id_t id)
{
    if (id >= KEY_ID_COUNT)
        return 0u;
    return GPIO_ReadInputDataBit(key_hw[id].port, key_hw[id].pin);
}

bool key_is_pressed(key_id_t id)
{
    if (id >= KEY_ID_COUNT)
        return false;
    uint8_t bit = GPIO_ReadInputDataBit(key_hw[id].port, key_hw[id].pin);
    if (id == KEY_ID_PA0)
        return pa0_active_high ? (bit == Bit_SET) : (bit == Bit_RESET);
    /* External breadboard keys PE7..PE10: pull-up, active-LOW (pressed = GND) */
    return (bit == Bit_RESET);
}

static void key_emit(key_id_t id, key_event_t evt)
{
    if (event_cb != NULL)
        event_cb(id, evt);
}

static void key_scan_one(key_id_t id)
{
    key_state_t *st = &key_states[id];
    uint8_t raw = key_is_pressed(id) ? 1u : 0u;

    if (!st->armed)
    {
        if (raw == 0u)
            st->armed = true;
        return;
    }

    if (raw == st->last_raw)
    {
        if (st->raw_count < KEY_DEBOUNCE_TICKS)
            st->raw_count++;
    }
    else
    {
        st->last_raw = raw;
        st->raw_count = 1u;
    }

    uint8_t prev_stable = st->stable_pressed;
    if (st->raw_count >= KEY_DEBOUNCE_TICKS)
        st->stable_pressed = raw;

    if (st->stable_pressed)
    {
        if (!prev_stable)
        {
            st->hold_ticks = 0;
            st->long_fired = false;
        }
        else
        {
            if (st->hold_ticks < 60000u)
                st->hold_ticks++;
            if (!st->long_fired && st->hold_ticks >= KEY_LONG_PRESS_TICKS)
            {
                st->long_fired = true;
                st->wait_second_click = false;
                st->gap_ticks = 0;
                key_emit(id, KEY_EVT_LONG_PRESS);
            }
        }
    }
    else
    {
        if (prev_stable)
        {
            if (!st->long_fired)
            {
                if (!key_hw[id].enable_double_click)
                {
                    /* Dedicated external key: fire single-click immediately (0 ms lag) */
                    key_emit(id, KEY_EVT_SINGLE_CLICK);
                }
                else if (st->wait_second_click)
                {
                    st->wait_second_click = false;
                    st->gap_ticks = 0;
                    key_emit(id, KEY_EVT_DOUBLE_CLICK);
                }
                else
                {
                    st->wait_second_click = true;
                    st->gap_ticks = 0;
                }
            }
            st->hold_ticks = 0;
            st->long_fired = false;
        }
        else if (st->wait_second_click)
        {
            st->gap_ticks++;
            if (st->gap_ticks >= KEY_DBL_GAP_TICKS)
            {
                st->wait_second_click = false;
                st->gap_ticks = 0;
                key_emit(id, KEY_EVT_SINGLE_CLICK);
            }
        }
    }
}

static void key_scan_cb(TimerHandle_t timer)
{
    (void)timer;
    for (uint8_t i = 0; i < (uint8_t)KEY_ID_COUNT; i++)
    {
        key_scan_one((key_id_t)i);
    }
}

void key_init(key_pol_t pa0_pol, key_event_cb_t cb)
{
    event_cb = cb;
    key_set_polarity(pa0_pol);

    /* Configure external breadboard keys PE7..PE10 with internal pull-up (active-LOW) */
    key_gpio_config(GPIOE, GPIO_Pin_7 | GPIO_Pin_8 | GPIO_Pin_9 | GPIO_Pin_10, GPIO_PuPd_UP);
    tim_delay_us(100);

    for (uint8_t i = (uint8_t)KEY_ID_NEXT; i < (uint8_t)KEY_ID_COUNT; i++)
    {
        key_id_t id = (key_id_t)i;
        key_reset_state(id);
        if (!key_states[id].armed)
        {
            printf("[KEY] WARN: %s reads LOW at boot! Check if switch is rotated 90 deg / shorted to GND\n",
                   key_hw[id].name);
        }
    }

    printf("[KEY] ExtKeys PE7=%u PE8=%u PE9=%u PE10=%u (1=idle HIGH, 0=pressed LOW)\n",
           (unsigned int)key_get_pin_level(KEY_ID_NEXT),
           (unsigned int)key_get_pin_level(KEY_ID_PREV),
           (unsigned int)key_get_pin_level(KEY_ID_BRIGHT),
           (unsigned int)key_get_pin_level(KEY_ID_REFRESH));

    if (key_scan_timer == NULL)
    {
        key_scan_timer = xTimerCreate("key_scan", pdMS_TO_TICKS(KEY_SCAN_PERIOD_MS),
                                      pdTRUE, NULL, key_scan_cb);
        configASSERT(key_scan_timer);
        xTimerStart(key_scan_timer, 0);
    }
}
