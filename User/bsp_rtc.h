#ifndef __BSP_RTC_H
#define __BSP_RTC_H

#include "stm32f10x.h"

/* On-chip RTC (32-bit seconds counter)
 *   - LSE 32.768 kHz is preferred, LSI (~40 kHz) is used automatically when
 *     the crystal does not start.
 *   - BKP_DR1 = 0x5A5A marks "RTC already configured"; with the CR1220 coin
 *     cell the counter keeps running while the board is unpowered.
 *   - The counter stores UTC.  RTC_GetDateTime() returns Beijing time (UTC+8).
 *   - On the very first power-up the time is taken from the firmware build
 *     timestamp (__DATE__ / __TIME__), converted from local time to UTC. */
typedef struct
{
    uint16_t year;         /* e.g. 2026            */
    uint8_t  month;        /* 1..12                */
    uint8_t  day;          /* 1..31                */
    uint8_t  hour;         /* 0..23 (Beijing time) */
    uint8_t  minute;       /* 0..59                */
    uint8_t  second;       /* 0..59                */
    uint8_t  weekday;      /* 0 = Sunday .. 6 = Saturday */
} rtc_datetime_t;

uint8_t RTC_Init(void);    /* 1 = LSE used, 0 = LSI fallback */
void    RTC_GetDateTime(rtc_datetime_t *dt);

#endif /* __BSP_RTC_H */
