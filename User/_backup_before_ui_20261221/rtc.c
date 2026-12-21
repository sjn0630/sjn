/**
  ******************************************************************************
  * @file    rtc.c
  * @brief   STM32 内部 RTC：LSE -> LSI 回退，BKP_DR1=0x5A5A 保持走时，
  *           UTC 秒计数，北京时间显示；首次上电默认时间取固件编译时刻
  *           （__DATE__/__TIME__ 视为本地时间，减 8 小时得 UTC）。
  ******************************************************************************
  */
#include "rtc.h"

#define RTC_BKP_FLAG    0x5A5AU

const char *const RTC_WeekStr[7] =
{
    "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"
};

/* ---- 日期换算（公历 <-> 自 1970-01-01 的天数），Hinnant 算法 ---- */
static int32_t days_from_civil(int32_t y, uint32_t m, uint32_t d)
{
    int32_t  era;
    uint32_t yoe;
    uint32_t doy;
    uint32_t doe;

    y   -= (m <= 2U) ? 1 : 0;
    era  = (y >= 0) ? (y / 400) : ((y - 399) / 400);
    yoe  = (uint32_t)(y - era * 400);
    doy  = (153U * ((m > 2U) ? (m - 3U) : (m + 9U)) + 2U) / 5U + d - 1U;
    doe  = yoe * 365U + yoe / 4U - yoe / 100U + doy;

    return era * 146097 + (int32_t)doe - 719468;
}

static void civil_from_days(int32_t z, uint16_t *py, uint8_t *pm, uint8_t *pd)
{
    int32_t  era;
    uint32_t doe;
    uint32_t yoe;
    uint32_t y;
    uint32_t doy;
    uint32_t mp;

    z   += 719468;
    era  = (z >= 0) ? (z / 146097) : ((z - 146096) / 146097);
    doe  = (uint32_t)(z - era * 146097);
    yoe  = (doe - doe / 1460U + doe / 36524U - doe / 146096U) / 365U;
    y    = yoe + (uint32_t)(era * 400);
    doy  = doe - (365U * yoe + yoe / 4U - yoe / 100U);
    mp   = (5U * doy + 2U) / 153U;

    *pd = (uint8_t)(doy - (153U * mp + 2U) / 5U + 1U);
    *pm = (uint8_t)((mp < 10U) ? (mp + 3U) : (mp - 9U));
    *py = (uint16_t)((int32_t)y + ((*pm <= 2U) ? 1 : 0));
}

/* ---- 编译时刻（视为本地时间）转 UTC 秒 ---- */
static uint32_t rtc_compile_utc(void)
{
    static const char mon[12][4] =
    {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    const char *date = __DATE__;     /* "Dec 21 2026" */
    const char *time = __TIME__;     /* "12:34:56"    */
    uint8_t  month = 1U;
    uint8_t  i;
    uint16_t year;
    uint8_t  day;
    uint8_t  hour;
    uint8_t  minute;
    uint8_t  second;
    int32_t  days;
    int32_t  utc;

    for (i = 0U; i < 12U; i++)
    {
        if ((date[0] == mon[i][0]) && (date[1] == mon[i][1]) && (date[2] == mon[i][2]))
        {
            month = (uint8_t)(i + 1U);
            break;
        }
    }

    /* __DATE__ 的日可能是一位数（前面是空格） */
    if (date[4] == ' ')
    {
        day = (uint8_t)(date[5] - '0');
        year = (uint16_t)((date[7] - '0') * 1000 + (date[8] - '0') * 100 +
                          (date[9] - '0') * 10 + (date[10] - '0'));
    }
    else
    {
        day = (uint8_t)((date[4] - '0') * 10 + (date[5] - '0'));
        year = (uint16_t)((date[7] - '0') * 1000 + (date[8] - '0') * 100 +
                          (date[9] - '0') * 10 + (date[10] - '0'));
    }

    hour   = (uint8_t)((time[0] - '0') * 10 + (time[1] - '0'));
    minute = (uint8_t)((time[3] - '0') * 10 + (time[4] - '0'));
    second = (uint8_t)((time[6] - '0') * 10 + (time[7] - '0'));

    days = days_from_civil((int32_t)year, month, day);
    utc  = days * 86400 + (int32_t)hour * 3600 + (int32_t)minute * 60 + second;
    utc -= 8 * 3600;                 /* 本地时间减 8 小时 = UTC */

    if (utc < 0)
    {
        utc = 0;
    }
    return (uint32_t)utc;
}

/* ---- 等待 LSE 起振，超时返回 0 ---- */
static uint8_t rtc_wait_lse(void)
{
    uint32_t retry = 1000000U;

    while (retry > 0U)
    {
        if (RCC_GetFlagStatus(RCC_FLAG_LSERDY) != RESET)
        {
            return 1U;
        }
        retry--;
    }
    return 0U;
}

void RTC_Init(void)
{
    uint32_t prescaler;

    RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
    PWR_BackupAccessCmd(ENABLE);

    if (BKP_ReadBackupRegister(BKP_DR1) != RTC_BKP_FLAG)
    {
        /* ---- 首次上电（或电池掉电）：配置时钟源 ---- */
        BKP_LSEConfig(RCC_LSE_ON);

        if (rtc_wait_lse() != 0U)
        {
            /* LSE 32.768kHz 起振成功：32768 / 32768 = 1Hz */
            RCC_RTCCLKConfig(RCC_RTCCLKSource_LSE);
            prescaler = 32767U;
        }
        else
        {
            /* LSE 失败：退回 LSI 约 40kHz */
            BKP_LSEConfig(RCC_LSE_OFF);
            RCC_LSICmd(ENABLE);
            while (RCC_GetFlagStatus(RCC_FLAG_LSIRDY) == RESET)
            {
            }
            RCC_RTCCLKConfig(RCC_RTCCLKSource_LSI);
            prescaler = 39999U;
        }

        RCC_RTCCLKCmd(ENABLE);
        RTC_WaitForSynchro();
        RTC_WaitForLastTask();

        RTC_SetPrescaler(prescaler);
        RTC_WaitForLastTask();

        RTC_SetCounter(rtc_compile_utc());
        RTC_WaitForLastTask();

        BKP_WriteBackupRegister(BKP_DR1, RTC_BKP_FLAG);
    }
    else
    {
        /* 电池保持中：等待寄存器同步即可 */
        RTC_WaitForSynchro();
        RTC_WaitForLastTask();
    }

    PWR_BackupAccessCmd(DISABLE);
}

uint32_t RTC_GetUTC(void)
{
    return RTC_GetCounter();
}

void RTC_SetUTC(uint32_t utc)
{
    PWR_BackupAccessCmd(ENABLE);
    RTC_WaitForLastTask();
    RTC_SetCounter(utc);
    RTC_WaitForLastTask();
    PWR_BackupAccessCmd(DISABLE);
}

void RTC_GetBeijing(RTC_Time *t)
{
    uint32_t bj  = RTC_GetCounter() + 8U * 3600U;   /* UTC+8 = 北京时间 */
    int32_t  days = (int32_t)(bj / 86400UL);
    uint32_t secs = bj % 86400UL;

    t->hour    = (uint8_t)(secs / 3600UL);
    t->minute  = (uint8_t)((secs % 3600UL) / 60UL);
    t->second  = (uint8_t)(secs % 60UL);
    t->weekday = (uint8_t)((days + 4) % 7);          /* 1970-01-01 是周四 */

    civil_from_days(days, &t->year, &t->month, &t->day);
}
