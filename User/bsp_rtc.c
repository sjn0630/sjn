#include "bsp_rtc.h"

#define RTC_BACKUP_MAGIC    0x5A5Au
#define RTC_BEIJING_OFFSET  (8u * 3600u)           /* UTC+8 in seconds */
#define RTC_LSE_PRESCALER   32767u                 /* 32768 Hz / 32768 = 1 Hz */
#define RTC_LSI_PRESCALER   39999u                 /* ~40 kHz  / 40000 = 1 Hz */

/* -------------------------------------------------------------------------
 * Calendar helpers (proleptic Gregorian, days counted from 1970-01-01)
 * ------------------------------------------------------------------------- */
static int32_t rtc_days_from_civil(int32_t y, int32_t m, int32_t d)
{
    int32_t era;
    int32_t yoe;
    int32_t doy;
    int32_t doe;

    y -= ((m <= 2) ? 1 : 0);
    era = ((y >= 0) ? y : (y - 399)) / 400;
    yoe = y - (era * 400);
    doy = ((153 * (m + ((m > 2) ? -3 : 9))) + 2) / 5 + d - 1;
    doe = (yoe * 365) + (yoe / 4) - (yoe / 100) + doy;
    return (era * 146097) + doe - 719468;
}

static void rtc_civil_from_days(int32_t z, int32_t *year, int32_t *month, int32_t *day)
{
    int32_t era;
    int32_t doe;
    int32_t yoe;
    int32_t y;
    int32_t doy;
    int32_t mp;
    int32_t d;
    int32_t m;

    z += 719468;
    era = ((z >= 0) ? z : (z - 146096)) / 146097;
    doe = z - (era * 146097);
    yoe = (doe - (doe / 1460) + (doe / 36524) - (doe / 146096)) / 365;
    y   = yoe + (era * 400);
    doy = doe - ((365 * yoe) + (yoe / 4) - (yoe / 100));
    mp  = ((5 * doy) + 2) / 153;
    d   = doy - (((153 * mp) + 2) / 5) + 1;
    m   = mp + ((mp < 10) ? 3 : -9);
    y  += ((m <= 2) ? 1 : 0);

    *year  = y;
    *month = m;
    *day   = d;
}

/* Firmware build time (local wall clock of the PC) -> UTC seconds since 1970 */
static uint32_t rtc_build_time_utc(void)
{
    static const char months[12][4] =
    {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    const char *date = __DATE__;                   /* "Mmm dd yyyy" */
    const char *time = __TIME__;                   /* "hh:mm:ss"    */
    int32_t year  = 0;
    int32_t month = 1;
    int32_t day   = 1;
    int32_t i;
    int32_t days;
    uint32_t local_epoch;

    for (i = 0; i < 12; i++)
    {
        if ((date[0] == months[i][0]) && (date[1] == months[i][1]) && (date[2] == months[i][2]))
        {
            month = i + 1;
            break;
        }
    }
    day  = ((date[4] == ' ') ? 0 : (date[4] - '0')) * 10 + (date[5] - '0');
    year = ((date[7] - '0') * 1000) + ((date[8] - '0') * 100) +
           ((date[9] - '0') * 10) + (date[10] - '0');

    days = rtc_days_from_civil(year, month, day);
    local_epoch = ((uint32_t)days * 86400u) +
                  ((uint32_t)(time[0] - '0') * 10u + (uint32_t)(time[1] - '0')) * 3600u +
                  ((uint32_t)(time[3] - '0') * 10u + (uint32_t)(time[4] - '0')) * 60u +
                  ((uint32_t)(time[6] - '0') * 10u + (uint32_t)(time[7] - '0'));

    /* __DATE__/__TIME__ are the PC's local time (Beijing, UTC+8 here):
     * store UTC = local - 8 h in the RTC counter. */
    return local_epoch - RTC_BEIJING_OFFSET;
}

static uint8_t rtc_wait_lse_ready(void)
{
    uint32_t timeout = 0x300000u;

    while ((RCC_GetFlagStatus(RCC_FLAG_LSERDY) == RESET) && (timeout > 0u))
    {
        timeout--;
    }
    return (timeout > 0u) ? 1u : 0u;
}

uint8_t RTC_Init(void)
{
    uint8_t lse_ok = 1u;

    RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
    PWR_BackupAccessCmd(ENABLE);                   /* unlock backup domain registers */

    /* PC13 is shared with the RTC tamper / output function: make sure it is
     * a normal GPIO so KEY2 works. */
    BKP_TamperPinCmd(DISABLE);
    BKP_ITConfig(DISABLE);

    if (BKP_ReadBackupRegister(BKP_DR1) != RTC_BACKUP_MAGIC)
    {
        /* ---------- first power-up: configure clock source and time ---------- */
        RCC_LSEConfig(RCC_LSE_ON);
        if (rtc_wait_lse_ready() == 0u)
        {
            /* 32.768 kHz crystal did not start: fall back to LSI */
            lse_ok = 0u;
            RCC_LSEConfig(RCC_LSE_OFF);

            RCC_LSICmd(ENABLE);
            while (RCC_GetFlagStatus(RCC_FLAG_LSIRDY) == RESET)
            {
            }
            RCC_RTCCLKConfig(RCC_RTCCLKSource_LSI);
            RCC_RTCCLKCmd(ENABLE);
            RTC_WaitForSynchro();
            RTC_WaitForLastTask();
            RTC_SetPrescaler(RTC_LSI_PRESCALER);
            RTC_WaitForLastTask();
        }
        else
        {
            RCC_RTCCLKConfig(RCC_RTCCLKSource_LSE);
            RCC_RTCCLKCmd(ENABLE);
            RTC_WaitForSynchro();
            RTC_WaitForLastTask();
            RTC_SetPrescaler(RTC_LSE_PRESCALER);
            RTC_WaitForLastTask();
        }

        RTC_SetCounter(rtc_build_time_utc());
        RTC_WaitForLastTask();

        BKP_WriteBackupRegister(BKP_DR1, RTC_BACKUP_MAGIC);
    }
    else
    {
        /* ---------- backup domain kept alive by the coin cell ---------- */
        RCC_RTCCLKCmd(ENABLE);
        RTC_WaitForSynchro();
        RTC_WaitForLastTask();

        /* report which clock source the backup domain is actually using */
        lse_ok = (((RCC->BDCR & RCC_BDCR_RTCSEL) == RCC_BDCR_RTCSEL_0) ? 1u : 0u);
    }

    return lse_ok;
}

void RTC_GetDateTime(rtc_datetime_t *dt)
{
    uint32_t counter;
    uint32_t beijing;
    uint32_t days;
    uint32_t secs;
    int32_t  y;
    int32_t  m;
    int32_t  d;

    counter = RTC_GetCounter();
    beijing = counter + RTC_BEIJING_OFFSET;
    days    = beijing / 86400u;
    secs    = beijing % 86400u;

    rtc_civil_from_days((int32_t)days, &y, &m, &d);

    dt->year    = (uint16_t)y;
    dt->month   = (uint8_t)m;
    dt->day     = (uint8_t)d;
    dt->hour    = (uint8_t)(secs / 3600u);
    dt->minute  = (uint8_t)((secs % 3600u) / 60u);
    dt->second  = (uint8_t)(secs % 60u);
    dt->weekday = (uint8_t)((days + 4u) % 7u);     /* 1970-01-01 was a Thursday */
}
