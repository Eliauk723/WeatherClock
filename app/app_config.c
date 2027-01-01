#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "stm32f4xx.h"
#include "board.h"
#include "secrets.h"
#include "app_config.h"

/* STM32F407VET6 Sector 7: 0x08060000 - 0x0807FFFF (128 KiB) */
#define CFG_FLASH_BASE      0x08060000u
#define CFG_FLASH_SIZE      (128u * 1024u)
#define CFG_SLOT_SIZE       256u
#define CFG_SLOT_COUNT      (CFG_FLASH_SIZE / CFG_SLOT_SIZE)
#define CFG_MAGIC           0x57434647u /* "WCFG" */

typedef struct
{
    uint32_t magic;
    uint32_t seq;
    app_config_t cfg;
    uint8_t pad[40];
    uint32_t crc32;
} config_slot_t;

typedef char cfg_slot_size_check[(sizeof(config_slot_t) == CFG_SLOT_SIZE) ? 1 : -1];

static app_config_t current_cfg;
static int32_t active_slot_idx = -1;
static uint32_t active_seq = 0;
static bool loaded_from_flash = false;
static SemaphoreHandle_t cfg_mutex = NULL;

static uint32_t calc_crc32(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++)
    {
        crc ^= (uint32_t)data[i];
        for (uint8_t b = 0; b < 8u; b++)
        {
            if (crc & 1u)
                crc = (crc >> 1) ^ 0xEDB88320u;
            else
                crc >>= 1;
        }
    }
    return ~crc;
}

static bool slot_is_erased(const config_slot_t *slot)
{
    const uint32_t *words = (const uint32_t *)slot;
    for (size_t i = 0; i < CFG_SLOT_SIZE / 4u; i++)
    {
        if (words[i] != 0xFFFFFFFFu)
            return false;
    }
    return true;
}

static bool slot_is_valid(const config_slot_t *slot)
{
    if (slot->magic != CFG_MAGIC)
        return false;
    uint32_t expected = calc_crc32((const uint8_t *)slot, offsetof(config_slot_t, crc32));
    return slot->crc32 == expected;
}

static void app_config_load_defaults(app_config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    snprintf(cfg->wifi_ssid, sizeof(cfg->wifi_ssid), "%s", WIFI_SSID);
    snprintf(cfg->wifi_passwd, sizeof(cfg->wifi_passwd), "%s", WIFI_PASSWD);
    snprintf(cfg->weather_key, sizeof(cfg->weather_key), "%s", WEATHER_API_KEY);
    snprintf(cfg->weather_loc, sizeof(cfg->weather_loc), "fujian fuzhou");
    /* GB2312 bytes for Fuzhou */
    snprintf(cfg->city_label, sizeof(cfg->city_label), "\xB8\xA3\xD6\xDD");
    cfg->bright_mode = BRIGHT_MODE_AUTO;
    cfg->day_bright = 85;
    cfg->night_bright = 15;
    cfg->manual_bright = 85;
    cfg->key_polarity = CFG_KEY_POL_AUTO;
}

static void app_config_sanitize(app_config_t *cfg)
{
    cfg->wifi_ssid[sizeof(cfg->wifi_ssid) - 1u] = '\0';
    cfg->wifi_passwd[sizeof(cfg->wifi_passwd) - 1u] = '\0';
    cfg->weather_key[sizeof(cfg->weather_key) - 1u] = '\0';
    cfg->weather_loc[sizeof(cfg->weather_loc) - 1u] = '\0';
    cfg->city_label[sizeof(cfg->city_label) - 1u] = '\0';
    if (cfg->bright_mode > BRIGHT_MODE_MANUAL)
        cfg->bright_mode = BRIGHT_MODE_AUTO;
    if (cfg->day_bright < 5u || cfg->day_bright > 100u)
        cfg->day_bright = 85u;
    if (cfg->night_bright < 1u || cfg->night_bright > 100u)
        cfg->night_bright = 15u;
    if (cfg->manual_bright > 100u)
        cfg->manual_bright = 85u;
    if (cfg->key_polarity > CFG_KEY_POL_LOW)
        cfg->key_polarity = CFG_KEY_POL_AUTO;
}

void app_config_lock(void)
{
    if (cfg_mutex != NULL)
        (void)xSemaphoreTakeRecursive(cfg_mutex, portMAX_DELAY);
}

void app_config_unlock(void)
{
    if (cfg_mutex != NULL)
        (void)xSemaphoreGiveRecursive(cfg_mutex);
}

void app_config_copy(app_config_t *out)
{
    if (out == NULL)
        return;
    taskENTER_CRITICAL();
    *out = current_cfg;
    taskEXIT_CRITICAL();
}

void app_config_commit(const app_config_t *next)
{
    if (next == NULL)
        return;
    app_config_t clean = *next;
    app_config_sanitize(&clean);
    taskENTER_CRITICAL();
    current_cfg = clean;
    taskEXIT_CRITICAL();
}

void app_config_init(void)
{
    if (cfg_mutex == NULL)
    {
        cfg_mutex = xSemaphoreCreateRecursiveMutex();
        configASSERT(cfg_mutex);
    }

    app_config_lock();
    app_config_t tmp;
    app_config_load_defaults(&tmp);
    active_slot_idx = -1;
    active_seq = 0;
    loaded_from_flash = false;

    const config_slot_t *slots = (const config_slot_t *)CFG_FLASH_BASE;
    for (uint32_t i = 0; i < CFG_SLOT_COUNT; i++)
    {
        if (slot_is_erased(&slots[i]))
            break;
        if (slot_is_valid(&slots[i]) && slots[i].seq >= active_seq)
        {
            active_seq = slots[i].seq;
            active_slot_idx = (int32_t)i;
            memcpy(&tmp, &slots[i].cfg, sizeof(app_config_t));
            loaded_from_flash = true;
        }
    }

    app_config_commit(&tmp);
    if (loaded_from_flash)
    {
        printf("[CFG] loaded from Flash Sector 7 (slot %ld, seq %lu)\n",
               (long)active_slot_idx, (unsigned long)active_seq);
    }
    else
    {
        printf("[CFG] using compile-time defaults (secrets.h)\n");
    }
    app_config_unlock();
}

const app_config_t *app_config_get(void)
{
    return &current_cfg;
}

app_config_t *app_config_mutable(void)
{
    return &current_cfg;
}

bool app_config_is_saved(void)
{
    return loaded_from_flash;
}

int32_t app_config_active_slot(void)
{
    return active_slot_idx;
}

static bool flash_erase_config_sector(void)
{
    board_wdt_feed();
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_OPERR | FLASH_FLAG_WRPERR |
                    FLASH_FLAG_PGAERR | FLASH_FLAG_PGPERR | FLASH_FLAG_PGSERR);
    FLASH_Status st = FLASH_EraseSector(FLASH_Sector_7, VoltageRange_3);
    FLASH_Lock();
    board_wdt_feed();
    return st == FLASH_COMPLETE;
}

static bool flash_program_slot(uint32_t slot_index, const config_slot_t *slot)
{
    uint32_t addr = CFG_FLASH_BASE + slot_index * CFG_SLOT_SIZE;
    const uint32_t *words = (const uint32_t *)slot;

    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_OPERR | FLASH_FLAG_WRPERR |
                    FLASH_FLAG_PGAERR | FLASH_FLAG_PGPERR | FLASH_FLAG_PGSERR);

    FLASH_Status st = FLASH_COMPLETE;
    for (uint32_t i = 0; i < CFG_SLOT_SIZE / 4u; i++)
    {
        st = FLASH_ProgramWord(addr + i * 4u, words[i]);
        if (st != FLASH_COMPLETE)
            break;
    }

    FLASH_Lock();
    if (st != FLASH_COMPLETE)
        return false;

    const config_slot_t *verify = (const config_slot_t *)addr;
    return memcmp(verify, slot, CFG_SLOT_SIZE) == 0 && slot_is_valid(verify);
}

bool app_config_save(void)
{
    app_config_lock();
    app_config_t snap;
    app_config_copy(&snap);
    app_config_sanitize(&snap);
    app_config_commit(&snap);

    const config_slot_t *slots = (const config_slot_t *)CFG_FLASH_BASE;
    if (active_slot_idx >= 0 &&
        memcmp(&slots[active_slot_idx].cfg, &snap, sizeof(app_config_t)) == 0)
    {
        app_config_unlock();
        return true;
    }

    config_slot_t new_slot;
    memset(&new_slot, 0xFF, sizeof(new_slot));
    new_slot.magic = CFG_MAGIC;
    new_slot.seq = active_seq + 1u;
    memcpy(&new_slot.cfg, &snap, sizeof(app_config_t));
    new_slot.crc32 = calc_crc32((const uint8_t *)&new_slot, offsetof(config_slot_t, crc32));

    uint32_t search_start = (active_slot_idx >= 0) ? (uint32_t)(active_slot_idx + 1) : 0u;
    bool erased_once = false;
    for (uint32_t attempt = 0; attempt < 3u; attempt++)
    {
        int32_t next_slot = -1;
        for (uint32_t i = search_start; i < CFG_SLOT_COUNT; i++)
        {
            if (slot_is_erased(&slots[i]))
            {
                next_slot = (int32_t)i;
                break;
            }
        }

        if (next_slot < 0)
        {
            if (erased_once)
                break;
            printf("[CFG] Sector 7 full, erasing...\n");
            if (!flash_erase_config_sector())
            {
                printf("[CFG] Flash erase failed\n");
                app_config_unlock();
                return false;
            }
            erased_once = true;
            next_slot = 0;
        }

        if (flash_program_slot((uint32_t)next_slot, &new_slot))
        {
            active_slot_idx = next_slot;
            active_seq = new_slot.seq;
            loaded_from_flash = true;
            printf("[CFG] saved to Flash Sector 7 (slot %ld, seq %lu)\n",
                   (long)active_slot_idx, (unsigned long)active_seq);
            app_config_unlock();
            return true;
        }

        printf("[CFG] Flash program failed at slot %ld, retrying next slot...\n", (long)next_slot);
        search_start = (uint32_t)next_slot + 1u;
    }

    app_config_unlock();
    return false;
}

bool app_config_reset_factory(void)
{
    app_config_lock();
    if (!flash_erase_config_sector())
    {
        printf("[CFG] factory reset erase failed\n");
        app_config_unlock();
        return false;
    }
    app_config_t tmp;
    app_config_load_defaults(&tmp);
    app_config_commit(&tmp);
    active_slot_idx = -1;
    active_seq = 0;
    loaded_from_flash = false;
    printf("[CFG] factory defaults restored\n");
    app_config_unlock();
    return true;
}
