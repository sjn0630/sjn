#ifndef __BSP_TPAD_H
#define __BSP_TPAD_H

#include "stm32f10x.h"

/* Capacitive touch key TPAD1 on PA1 / TIM5_CH2 (input capture)
 *   TIM5 prescaler 47 -> 1.5 MHz, ARR = 0xFFFF, rising edge, ICFilter = 3
 *   R20 pulls the pad up to 3V3; touching the pad adds capacitance, so the
 *   voltage rises more slowly and the captured count becomes larger.
 *   Idle baseline is about 218, press threshold = baseline + 100,
 *   release threshold = baseline + 50. */
void     TPAD_Init(void);
uint8_t  TPAD_Scan(void);         /* returns 1 once per confirmed tap */
uint16_t TPAD_GetBaseline(void);

#endif /* __BSP_TPAD_H */
