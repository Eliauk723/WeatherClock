#ifndef __KEY_H__
#define __KEY_H__

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
    KEY_ID_PA0     = 0,
    KEY_ID_NEXT    = 1, /* PE7: next page */
    KEY_ID_PREV    = 2, /* PE8: previous page */
    KEY_ID_BRIGHT  = 3, /* PE9: backlight */
    KEY_ID_REFRESH = 4, /* PE10: refresh / save */
    KEY_ID_COUNT   = 5,
} key_id_t;

typedef enum
{
    KEY_POL_AUTO = 0,
    KEY_POL_HIGH = 1,
    KEY_POL_LOW  = 2,
} key_pol_t;

typedef enum
{
    KEY_EVT_NONE = 0,
    KEY_EVT_SINGLE_CLICK,
    KEY_EVT_DOUBLE_CLICK,
    KEY_EVT_LONG_PRESS,
} key_event_t;

typedef void (*key_event_cb_t)(key_id_t id, key_event_t evt);

void key_init(key_pol_t pa0_pol, key_event_cb_t cb);
void key_set_polarity(key_pol_t pa0_pol);
bool key_is_active_high(void);
bool key_is_pressed(key_id_t id);
uint8_t key_get_pin_level(key_id_t id);

#endif /* __KEY_H__ */
