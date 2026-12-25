#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "stm32f4xx.h"
#include "esp_at.h"

#define ARRAY_SIZE(arr) (sizeof(arr) / sizeof((arr)[0]))
#define ESP_AT_RXBUF_SIZE   2048u
#define ESP_AT_TXBUF_SIZE   384u

typedef enum
{
    AT_ACK_NONE,
    AT_ACK_OK,
    AT_ACK_ERROR,
    AT_ACK_BUSY,
    AT_ACK_READY,
} at_ack_t;

typedef struct
{
    at_ack_t ack;
    const char *string;
} at_ack_match_t;

static const at_ack_match_t at_ack_matches[] =
{
    {AT_ACK_OK,    "OK\r\n"},
    {AT_ACK_ERROR, "ERROR\r\n"},
    {AT_ACK_BUSY,  "busy p...\r\n"},
    {AT_ACK_READY, "ready\r\n"},
};

static char rxbuf[ESP_AT_RXBUF_SIZE];
static char txbuf[ESP_AT_TXBUF_SIZE];
static volatile uint32_t rxlen;
static volatile at_ack_t rxack;
static char isr_line[32];
static uint8_t isr_line_len;
static bool at_debug_enabled = false;

static SemaphoreHandle_t at_ack_semaphore;
static SemaphoreHandle_t at_cmd_mutex;

static bool esp_at_write_command_locked(const char *command, uint32_t timeout);
static bool esp_at_wait_boot_locked(uint32_t timeout);
static bool esp_at_wait_ready_locked(uint32_t timeout);

void esp_at_set_debug(bool enable)
{
    at_debug_enabled = enable;
}

bool esp_at_get_debug(void)
{
    return at_debug_enabled;
}

static void esp_at_log_command_masked(const char *cmd)
{
    char masked[128];
    size_t i = 0, o = 0;
    size_t cmd_len = strlen(cmd);

    if (strncmp(cmd, "AT+CWJAP=", 9) == 0)
    {
        /* Mask password field: AT+CWJAP="ssid","***" */
        int quotes = 0;
        while (i < cmd_len && o < sizeof(masked) - 5)
        {
            char c = cmd[i++];
            if (c == '\r' || c == '\n')
                break;
            if (c == '"')
            {
                quotes++;
                masked[o++] = c;
                if (quotes == 3)
                {
                    masked[o++] = '*';
                    masked[o++] = '*';
                    masked[o++] = '*';
                    while (i < cmd_len && cmd[i] != '"')
                        i++;
                }
            }
            else
            {
                masked[o++] = c;
            }
        }
        masked[o] = '\0';
        printf("[AT] >> %s\n", masked);
        return;
    }

    const char *key_pos = strstr(cmd, "key=");
    if (key_pos != NULL)
    {
        size_t prefix = (size_t)(key_pos - cmd) + 4u;
        if (prefix > sizeof(masked) - 16u)
            prefix = sizeof(masked) - 16u;
        memcpy(masked, cmd, prefix);
        o = prefix;
        masked[o++] = '*';
        masked[o++] = '*';
        masked[o++] = '*';
        const char *p = key_pos + 4;
        while (*p != '\0' && *p != '&' && *p != '"' && *p != '\r' && *p != '\n')
            p++;
        while (*p != '\0' && *p != '\r' && *p != '\n' && o < sizeof(masked) - 1u)
            masked[o++] = *p++;
        masked[o] = '\0';
        printf("[AT] >> %s\n", masked);
        return;
    }

    while (i < cmd_len && cmd[i] != '\r' && cmd[i] != '\n' && o < sizeof(masked) - 1u)
        masked[o++] = cmd[i++];
    masked[o] = '\0';
    printf("[AT] >> %s\n", masked);
}

static void esp_at_io_init(void)
{
    GPIO_PinAFConfig(GPIOA, GPIO_PinSource2, GPIO_AF_USART2);
    GPIO_PinAFConfig(GPIOA, GPIO_PinSource3, GPIO_AF_USART2);

    GPIO_InitTypeDef GPIO_InitStructure;
    GPIO_StructInit(&GPIO_InitStructure);
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF;
    GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;
    GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_UP;
    GPIO_InitStructure.GPIO_Speed = GPIO_High_Speed;
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_2 | GPIO_Pin_3;
    GPIO_Init(GPIOA, &GPIO_InitStructure);
}

static void esp_at_usart_init(void)
{
    USART_InitTypeDef USART_InitStructure;
    USART_StructInit(&USART_InitStructure);

    USART_InitStructure.USART_BaudRate = 115200;
    USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    USART_InitStructure.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;
    USART_InitStructure.USART_Parity = USART_Parity_No;
    USART_InitStructure.USART_StopBits = USART_StopBits_1;
    USART_InitStructure.USART_WordLength = USART_WordLength_8b;

    USART_Init(USART2, &USART_InitStructure);
    USART_DMACmd(USART2, USART_DMAReq_Tx, ENABLE);
    USART_ITConfig(USART2, USART_IT_RXNE, ENABLE);
    USART_Cmd(USART2, ENABLE);
}

static void esp_at_dma_init(void)
{
    DMA_InitTypeDef DMA_InitStruct;
    DMA_StructInit(&DMA_InitStruct);
    DMA_InitStruct.DMA_Channel = DMA_Channel_4;
    DMA_InitStruct.DMA_PeripheralBaseAddr = (uint32_t)&USART2->DR;
    DMA_InitStruct.DMA_DIR = DMA_DIR_MemoryToPeripheral;
    DMA_InitStruct.DMA_PeripheralInc = DMA_PeripheralInc_Disable;
    DMA_InitStruct.DMA_PeripheralDataSize = DMA_PeripheralDataSize_Byte;
    DMA_InitStruct.DMA_MemoryInc = DMA_MemoryInc_Enable;
    DMA_InitStruct.DMA_MemoryDataSize = DMA_MemoryDataSize_Byte;
    DMA_InitStruct.DMA_Mode = DMA_Mode_Normal;
    DMA_InitStruct.DMA_Priority = DMA_Priority_Medium;
    DMA_InitStruct.DMA_FIFOMode = DMA_FIFOMode_Disable;
    DMA_InitStruct.DMA_FIFOThreshold = DMA_FIFOThreshold_1QuarterFull;
    DMA_InitStruct.DMA_MemoryBurst = DMA_MemoryBurst_Single;
    DMA_InitStruct.DMA_PeripheralBurst = DMA_PeripheralBurst_Single;
    DMA_Init(DMA1_Stream6, &DMA_InitStruct);
}

static void esp_at_int_init(void)
{
    NVIC_InitTypeDef NVIC_InitStructure;
    NVIC_InitStructure.NVIC_IRQChannel = USART2_IRQn;
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 5;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority = 0;
    NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&NVIC_InitStructure);
}

static void esp_at_lowlevel_init(void)
{
    esp_at_usart_init();
    esp_at_dma_init();
    esp_at_int_init();
    esp_at_io_init();
}

static void esp_at_lock(void)
{
    if (at_cmd_mutex != NULL)
        xSemaphoreTake(at_cmd_mutex, portMAX_DELAY);
}

static void esp_at_unlock(void)
{
    if (at_cmd_mutex != NULL)
        xSemaphoreGive(at_cmd_mutex);
}

bool esp_at_init(void)
{
    if (at_ack_semaphore == NULL)
    {
        at_ack_semaphore = xSemaphoreCreateBinary();
        configASSERT(at_ack_semaphore);
        at_cmd_mutex = xSemaphoreCreateMutex();
        configASSERT(at_cmd_mutex);
        esp_at_lowlevel_init();
    }

    esp_at_lock();
    bool ok = false;
    do
    {
        if (!esp_at_wait_boot_locked(3000))
            break;
        if (!esp_at_write_command_locked("AT+RST\r\n", 2000))
            break;
        if (!esp_at_wait_ready_locked(5000))
            break;
        if (!esp_at_write_command_locked("ATE0\r\n", 2000))
            break;
        ok = true;
    } while (0);
    esp_at_unlock();

    return ok;
}

static void esp_at_usart_write(const char *data)
{
    uint32_t len = (uint32_t)strlen(data);
    if (len == 0)
        return;

    uint32_t wait_ms = 0;
    while (DMA_GetCmdStatus(DMA1_Stream6) != DISABLE && wait_ms < 200)
    {
        vTaskDelay(pdMS_TO_TICKS(1));
        wait_ms++;
    }
    if (DMA_GetCmdStatus(DMA1_Stream6) != DISABLE)
    {
        DMA_Cmd(DMA1_Stream6, DISABLE);
        while (DMA_GetCmdStatus(DMA1_Stream6) != DISABLE)
        {
            ;
        }
    }

    DMA_ClearFlag(DMA1_Stream6,
                  DMA_FLAG_TCIF6 | DMA_FLAG_HTIF6 | DMA_FLAG_TEIF6 |
                  DMA_FLAG_DMEIF6 | DMA_FLAG_FEIF6);
    DMA1_Stream6->M0AR = (uint32_t)data;
    DMA1_Stream6->NDTR = len;
    DMA_Cmd(DMA1_Stream6, ENABLE);
}

static at_ack_t match_internal_ack(const char *str)
{
    for (uint32_t i = 0; i < ARRAY_SIZE(at_ack_matches); i++)
    {
        if (strcmp(str, at_ack_matches[i].string) == 0)
            return at_ack_matches[i].ack;
    }
    return AT_ACK_NONE;
}

static void esp_at_prepare_receive(void)
{
    USART_ITConfig(USART2, USART_IT_RXNE, DISABLE);
    if (USART_GetFlagStatus(USART2, USART_FLAG_RXNE) == SET ||
        USART_GetFlagStatus(USART2, USART_FLAG_ORE) == SET)
    {
        (void)USART_ReceiveData(USART2);
    }
    (void)xSemaphoreTake(at_ack_semaphore, 0);
    rxlen = 0;
    rxbuf[0] = '\0';
    rxack = AT_ACK_NONE;
    isr_line_len = 0;
    isr_line[0] = '\0';
    USART_ITConfig(USART2, USART_IT_RXNE, ENABLE);
}

static at_ack_t esp_at_usart_wait_receive(uint32_t timeout)
{
    bool acked = xSemaphoreTake(at_ack_semaphore, pdMS_TO_TICKS(timeout)) == pdPASS;
    return acked ? rxack : AT_ACK_NONE;
}

static bool esp_at_wait_ready_locked(uint32_t timeout)
{
    esp_at_prepare_receive();
    return esp_at_usart_wait_receive(timeout) == AT_ACK_READY;
}

static bool esp_at_write_command_locked(const char *command, uint32_t timeout)
{
    for (uint8_t attempt = 0; attempt < 3; attempt++)
    {
        if (at_debug_enabled)
            esp_at_log_command_masked(command);

        esp_at_prepare_receive();
        esp_at_usart_write(command);
        at_ack_t ack = esp_at_usart_wait_receive(timeout);

        if (at_debug_enabled)
            printf("[AT] << (%u B, ack=%d)\n", (unsigned int)rxlen, (int)ack);

        if (ack == AT_ACK_OK)
            return true;
        if (ack == AT_ACK_BUSY)
        {
            vTaskDelay(pdMS_TO_TICKS(150));
            continue;
        }
        return false;
    }
    return false;
}

static bool esp_at_wait_boot_locked(uint32_t timeout)
{
    for (uint32_t t = 0; t < timeout; t += 100)
    {
        if (esp_at_write_command_locked("AT\r\n", 100))
            return true;
    }
    return false;
}

bool esp_at_wifi_init(void)
{
    esp_at_lock();
    bool ok = esp_at_write_command_locked("AT+CWMODE=1\r\n", 2000);
    esp_at_unlock();
    return ok;
}

bool esp_at_connect_wifi(const char *ssid, const char *pwd, const char *mac)
{
    if (ssid == NULL || pwd == NULL)
        return false;

    esp_at_lock();
    int len = snprintf(txbuf, sizeof(txbuf), "AT+CWJAP=\"%s\",\"%s\"", ssid, pwd);
    if (len < 0 || (size_t)len >= sizeof(txbuf))
    {
        esp_at_unlock();
        return false;
    }

    if (mac != NULL)
    {
        int mac_len = snprintf(txbuf + len, sizeof(txbuf) - (size_t)len, ",\"%s\"", mac);
        if (mac_len < 0 || (size_t)(len + mac_len) >= sizeof(txbuf))
        {
            esp_at_unlock();
            return false;
        }
        len += mac_len;
    }

    if (snprintf(txbuf + len, sizeof(txbuf) - (size_t)len, "\r\n") < 0 ||
        (size_t)(len + 2) >= sizeof(txbuf))
    {
        esp_at_unlock();
        return false;
    }

    bool ok = esp_at_write_command_locked(txbuf, 5000);
    esp_at_unlock();
    return ok;
}

static bool parse_cwstate_response(const char *response, esp_wifi_info_t *info)
{
    response = strstr(response, "+CWSTATE:");
    if (response == NULL)
        return false;

    int wifi_state = 0;
    info->ssid[0] = '\0';
    int matched = sscanf(response, "+CWSTATE:%d,\"%63[^\"]", &wifi_state, info->ssid);
    if (matched < 1)
        return false;

    info->connected = (wifi_state == 2);
    return true;
}

static bool parse_cwjap_response(const char *response, esp_wifi_info_t *info)
{
    response = strstr(response, "+CWJAP:");
    if (response == NULL)
        return false;

    if (sscanf(response, "+CWJAP:\"%63[^\"]\",\"%17[^\"]\",%d,%d",
               info->ssid, info->bssid, &info->channel, &info->rssi) != 4)
        return false;

    return true;
}

bool esp_at_get_wifi_info(esp_wifi_info_t *info)
{
    if (info == NULL)
        return false;

    esp_at_lock();
    bool ok = false;
    do
    {
        if (!esp_at_write_command_locked("AT+CWSTATE?\r\n", 2000))
            break;
        if (!parse_cwstate_response(rxbuf, info))
            break;
        if (info->connected)
        {
            if (!esp_at_write_command_locked("AT+CWJAP?\r\n", 2000))
                break;
            if (!parse_cwjap_response(rxbuf, info))
                break;
        }
        ok = true;
    } while (0);
    esp_at_unlock();
    return ok;
}

bool esp_at_get_ip(char ip[16])
{
    if (ip == NULL)
        return false;

    snprintf(ip, 16, "0.0.0.0");

    esp_at_lock();
    bool ok = false;
    if (esp_at_write_command_locked("AT+CIPSTA?\r\n", 2000))
    {
        const char *p = strstr(rxbuf, "+CIPSTA:ip:\"");
        if (p != NULL)
        {
            if (sscanf(p, "+CIPSTA:ip:\"%15[^\"]\"", ip) == 1)
                ok = true;
        }
    }
    esp_at_unlock();
    return ok;
}

bool wifi_is_connected(void)
{
    esp_wifi_info_t info = { 0 };
    if (esp_at_get_wifi_info(&info))
        return info.connected;
    return false;
}

bool esp_at_sntp_init(void)
{
    esp_at_lock();
    bool ok = esp_at_write_command_locked("AT+CIPSNTPCFG=1,8\r\n", 2000);
    esp_at_unlock();
    return ok;
}

static uint8_t month_str_to_num(const char *month_str)
{
    const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                            "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    for (uint8_t i = 0; i < 12; i++)
    {
        if (strcmp(month_str, months[i]) == 0)
            return i + 1;
    }
    return 0;
}

static uint8_t weekday_str_to_num(const char *weekday_str)
{
    const char *weekdays[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    for (uint8_t i = 0; i < 7; i++)
    {
        if (strcmp(weekday_str, weekdays[i]) == 0)
            return i + 1;
    }
    return 0;
}

static bool parse_cipsntptime_response(const char *response, esp_date_time_t *date)
{
    char weekday_str[8];
    char month_str[4];
    unsigned int day, hour, minute, second, year;
    response = strstr(response, "+CIPSNTPTIME:");
    if (response == NULL)
        return false;
    if (sscanf(response, "+CIPSNTPTIME:%3s %3s %u %u:%u:%u %u",
               weekday_str, month_str,
               &day, &hour, &minute, &second, &year) != 7)
        return false;
    if (day > 31 || hour > 23 || minute > 59 || second > 59 || year > 9999)
        return false;

    date->year = (uint16_t)year;
    date->day = (uint8_t)day;
    date->hour = (uint8_t)hour;
    date->minute = (uint8_t)minute;
    date->second = (uint8_t)second;
    date->weekday = weekday_str_to_num(weekday_str);
    date->month = month_str_to_num(month_str);
    return true;
}

bool esp_at_sntp_get_time(esp_date_time_t *date)
{
    if (date == NULL)
        return false;

    esp_at_lock();
    bool ok = false;
    if (esp_at_write_command_locked("AT+CIPSNTPTIME?\r\n", 2000))
    {
        ok = parse_cipsntptime_response(rxbuf, date);
    }
    esp_at_unlock();
    return ok;
}

const char *esp_at_http_get(const char *url)
{
    if (url == NULL)
        return NULL;

    esp_at_lock();
    int len = snprintf(txbuf, sizeof(txbuf), "AT+HTTPCLIENT=2,1,\"%s\",,,2\r\n", url);
    if (len < 0 || (size_t)len >= sizeof(txbuf))
    {
        esp_at_unlock();
        return NULL;
    }
    bool ret = esp_at_write_command_locked(txbuf, 6000);
    esp_at_unlock();
    return ret ? rxbuf : NULL;
}

void USART2_IRQHandler(void)
{
    if (USART_GetFlagStatus(USART2, USART_FLAG_ORE) == SET)
    {
        (void)USART_ReceiveData(USART2);
    }

    if (USART_GetITStatus(USART2, USART_IT_RXNE) == SET)
    {
        uint8_t ch = (uint8_t)USART_ReceiveData(USART2);

        if (rxlen < sizeof(rxbuf) - 1u)
        {
            rxbuf[rxlen++] = (char)ch;
            rxbuf[rxlen] = '\0';
        }

        if (isr_line_len < sizeof(isr_line) - 1u)
        {
            isr_line[isr_line_len++] = (char)ch;
            isr_line[isr_line_len] = '\0';
        }

        if (ch == '\n')
        {
            at_ack_t ack = match_internal_ack(isr_line);
            if (ack != AT_ACK_NONE)
            {
                rxack = ack;
                BaseType_t pxHigherPriorityTaskWoken = pdFALSE;
                xSemaphoreGiveFromISR(at_ack_semaphore, &pxHigherPriorityTaskWoken);
                portYIELD_FROM_ISR(pxHigherPriorityTaskWoken);
            }
            isr_line_len = 0;
            isr_line[0] = '\0';
        }

        USART_ClearITPendingBit(USART2, USART_IT_RXNE);
    }
}
