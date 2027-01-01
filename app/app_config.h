#ifndef __APP_CONFIG_H__
#define __APP_CONFIG_H__

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
    BRIGHT_MODE_AUTO   = 0,
    BRIGHT_MODE_MANUAL = 1,
} bright_mode_t;

typedef enum
{
    CFG_KEY_POL_AUTO = 0,
    CFG_KEY_POL_HIGH = 1,
    CFG_KEY_POL_LOW  = 2,
} cfg_key_pol_t;

typedef struct
{
    char wifi_ssid[33];
    char wifi_passwd[65];
    char weather_key[32];
    char weather_loc[48];
    char city_label[16];
    uint8_t bright_mode;
    uint8_t day_bright;
    uint8_t night_bright;
    uint8_t manual_bright;
    uint8_t key_polarity;
    uint8_t reserved_cfg[5];
} app_config_t;

void app_config_init(void);
void app_config_lock(void);
void app_config_unlock(void);
void app_config_copy(app_config_t *out);
void app_config_commit(const app_config_t *next);
const app_config_t *app_config_get(void);
app_config_t *app_config_mutable(void);
bool app_config_save(void);
bool app_config_reset_factory(void);
bool app_config_is_saved(void);
int32_t app_config_active_slot(void);

#endif /* __APP_CONFIG_H__ */
