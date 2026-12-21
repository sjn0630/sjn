/**
  ******************************************************************************
  * @file    rtc.h
  * @brief   STM32 内部 RTC 驱动接口
  *          时钟源：LSE 32.768kHz（起振失败自动退回 LSI 40kHz）
  *          BKP_DR1 = 0x5A5A 标记已初始化，配合 CR1220 后备电池保持走时
  *          计数器存 UTC 秒，显示时 +8 小时换算北京时间
  ******************************************************************************
  */
#ifndef __RTC_H
#define __RTC_H

#include "stm32f10x.h"

typedef struct
{
    uint16_t year;
    uint8_t  month;
    uint8_t  day;
    uint8_t  hour;
    uint8_t  minute;
    uint8_t  second;
    uint8_t  weekday;   /* 0=周日 1=周一 ... 6=周六 */
} RTC_Time;

void     RTC_Init(void);              /* 初始化（首次上电用编译时刻） */
uint32_t RTC_GetUTC(void);            /* 读 UTC 秒 */
void     RTC_SetUTC(uint32_t utc);    /* 写 UTC 秒 */
void     RTC_GetBeijing(RTC_Time *t); /* UTC+8 转成年月日时分秒+星期 */

extern const char *const RTC_WeekStr[7];   /* "SUN".."SAT" */

#endif /* __RTC_H */
