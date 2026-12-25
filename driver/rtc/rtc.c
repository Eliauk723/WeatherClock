#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "stm32f4xx.h"
#include "tim_delay.h"
#include "rtc.h"

#define RTC_BKP_MAGIC_LSE   0x5743u
#define RTC_BKP_MAGIC_LSI   0x5744u

static bool rtc_using_lse = false;

void rtc_init(void)
{
    uint32_t timeout = 0;

    RCC_LSEConfig(RCC_LSE_ON);
    while (RCC_GetFlagStatus(RCC_FLAG_LSERDY) == RESET && timeout < 1500)
    {
        tim_delay_ms(1);
        timeout++;
    }

    uint32_t target_magic;
    if (RCC_GetFlagStatus(RCC_FLAG_LSERDY) != RESET)
    {
        RCC_RTCCLKConfig(RCC_RTCCLKSource_LSE);
        rtc_using_lse = true;
        target_magic = RTC_BKP_MAGIC_LSE;
        printf("[RTC] clock source: LSE (32.768 kHz)\n");
    }
    else
    {
        RCC_LSEConfig(RCC_LSE_OFF);
        RCC_LSICmd(ENABLE);
        timeout = 0;
        while (RCC_GetFlagStatus(RCC_FLAG_LSIRDY) == RESET && timeout < 100)
        {
            tim_delay_ms(1);
            timeout++;
        }
        RCC_RTCCLKConfig(RCC_RTCCLKSource_LSI);
        rtc_using_lse = false;
        target_magic = RTC_BKP_MAGIC_LSI;
        printf("[RTC] WARN: LSE timeout, fallback to LSI\n");
    }

    RCC_RTCCLKCmd(ENABLE);

    if (RTC_ReadBackupRegister(RTC_BKP_DR0) != target_magic)
    {
        RTC_InitTypeDef RTC_InitStruct;
        RTC_StructInit(&RTC_InitStruct);
        RTC_InitStruct.RTC_AsynchPrediv = 0x7F;
        RTC_InitStruct.RTC_SynchPrediv = rtc_using_lse ? 0xFF : 0xF9;
        RTC_Init(&RTC_InitStruct);
        RTC_WriteBackupRegister(RTC_BKP_DR0, target_magic);
    }

    RTC_WaitForSynchro();
}

bool rtc_is_using_lse(void)
{
    return rtc_using_lse;
}

static void _rtc_set_time_once(const rtc_date_time_t *date_time)
{
    RTC_DateTypeDef date;
    RTC_TimeTypeDef time;

    RTC_DateStructInit(&date);
    RTC_TimeStructInit(&time);

    date.RTC_Year = date_time->year - 2000;
    date.RTC_Month = date_time->month;
    date.RTC_Date = date_time->day;
    date.RTC_WeekDay = date_time->weekday;
    time.RTC_Hours = date_time->hour;
    time.RTC_Minutes = date_time->minute;
    time.RTC_Seconds = date_time->second;

    RTC_SetDate(RTC_Format_BIN, &date);
    RTC_SetTime(RTC_Format_BIN, &time);
}

static void _rtc_get_time_once(rtc_date_time_t *date_time)
{
    RTC_DateTypeDef date;
    RTC_TimeTypeDef time;

    RTC_DateStructInit(&date);
    RTC_TimeStructInit(&time);

    RTC_GetTime(RTC_Format_BIN, &time);
    RTC_GetDate(RTC_Format_BIN, &date);

    date_time->year = 2000 + date.RTC_Year;
    date_time->month = date.RTC_Month;
    date_time->day = date.RTC_Date;
    date_time->weekday = date.RTC_WeekDay;
    date_time->hour = time.RTC_Hours;
    date_time->minute = time.RTC_Minutes;
    date_time->second = time.RTC_Seconds;
}

void rtc_set_time(const rtc_date_time_t *date_time)
{
    rtc_date_time_t rtime;
    uint8_t retries = 0;
    do
    {
        _rtc_set_time_once(date_time);
        _rtc_get_time_once(&rtime);
        retries++;
    } while (date_time->second != rtime.second && retries < 5);
}

void rtc_get_time(rtc_date_time_t *date_time)
{
    rtc_date_time_t time1, time2;
    uint8_t retries = 0;
    do
    {
        _rtc_get_time_once(&time1);
        _rtc_get_time_once(&time2);
        retries++;
    } while (memcmp(&time1, &time2, sizeof(rtc_date_time_t)) != 0 && retries < 5);

    memcpy(date_time, &time1, sizeof(rtc_date_time_t));
}
