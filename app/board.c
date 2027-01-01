#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "FreeRTOS.h"
#include "task.h"
#include "stm32f4xx.h"
#include "board.h"
#include "tim_delay.h"
#include "console.h"
#include "rtc.h"
#include "sht30.h"

void board_lowlevel_init(void)
{
    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_4);

    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA, ENABLE);
    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOB, ENABLE);
    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOC, ENABLE);
    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOD, ENABLE);
    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOE, ENABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_USART1, ENABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_TIM9, ENABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_SYSCFG, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART2, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_I2C2, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_SPI2, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM6, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR, ENABLE);
    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_DMA1, ENABLE);
    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_DMA2, ENABLE);
    PWR_BackupAccessCmd(ENABLE);
}

static volatile uint32_t wdt_alive_mask = 0;
static volatile bool wdt_enabled = false;
static const char *boot_reset_reason = "UNKNOWN";

static const char *board_capture_reset_reason(void)
{
    const char *reason = "NORMAL";
    if (RCC_GetFlagStatus(RCC_FLAG_IWDGRST) != RESET)
        reason = "IWDG";
    else if (RCC_GetFlagStatus(RCC_FLAG_WWDGRST) != RESET)
        reason = "WWDG";
    else if (RCC_GetFlagStatus(RCC_FLAG_SFTRST) != RESET)
        reason = "SOFT";
    else if (RCC_GetFlagStatus(RCC_FLAG_PORRST) != RESET)
        reason = "POR";
    else if (RCC_GetFlagStatus(RCC_FLAG_PINRST) != RESET)
        reason = "PIN";
    else if (RCC_GetFlagStatus(RCC_FLAG_LPWRRST) != RESET)
        reason = "LPWR";
    RCC_ClearFlag();
    return reason;
}

void board_init(void)
{
    boot_reset_reason = board_capture_reset_reason();
    tim_delay_init();
    console_init();
    printf("[SYS] Build Date: %s %s | Reset: %s\n", __DATE__, __TIME__, boot_reset_reason);

    rtc_init();
    if (!sht30_init())
        printf("[SHT30] init failed\n");
}

void board_wdt_init(void)
{
    /* LSI ~32 kHz / 256 = 125 Hz; Reload 2500 -> ~20 s timeout */
    IWDG_WriteAccessCmd(IWDG_WriteAccess_Enable);
    IWDG_SetPrescaler(IWDG_Prescaler_256);
    IWDG_SetReload(2500);
    IWDG_ReloadCounter();
    IWDG_Enable();

    taskENTER_CRITICAL();
    wdt_alive_mask = 0;
    wdt_enabled = true;
    taskEXIT_CRITICAL();

    printf("[SYS] IWDG enabled (~20s, multi-task heartbeat)\n");
}

void board_wdt_feed(void)
{
    IWDG_ReloadCounter();
}

void board_wdt_checkin(uint32_t bit)
{
    taskENTER_CRITICAL();
    wdt_alive_mask |= bit;
    if (wdt_enabled && (wdt_alive_mask & WDT_REQUIRED_MASK) == WDT_REQUIRED_MASK)
    {
        wdt_alive_mask = 0;
        IWDG_ReloadCounter();
    }
    taskEXIT_CRITICAL();
}

uint32_t board_wdt_get_mask(void)
{
    return wdt_alive_mask;
}

const char *board_reset_reason_str(void)
{
    return boot_reset_reason;
}

int fputc(int ch, FILE *f)
{
    (void)f;
    char c = (char)ch;
    console_write_len(&c, 1);
    return ch;
}

void vAssertCalled(const char *file, int line)
{
    portDISABLE_INTERRUPTS();
    printf("Assert Called: %s(%d)\n", file, line);
    while (1)
    {
        ;
    }
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    printf("Stack Overflowed: %s\n", pcTaskName);
    configASSERT(0);
}

void vApplicationMallocFailedHook(void)
{
    printf("Malloc Failed\n");
    configASSERT(0);
}
