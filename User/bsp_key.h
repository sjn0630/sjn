#ifndef __BSP_KEY_H
#define __BSP_KEY_H

#include "stm32f10x.h"
#include "FreeRTOS.h"
#include "task.h"

/* Mechanical keys, active high (pressed = 3.3 V), EXTI rising edge:
 *   KEY1 = PA0  (EXTI line 0)
 *   KEY2 = PC13 (EXTI line 13)
 * The EXTI handlers only wake up the key task; all debounce / short / long
 * decisions are made in the task (app_ctrl.c). */
typedef enum
{
    KEY_ID_K1 = 0,
    KEY_ID_K2 = 1
} key_id_t;

void    KEY_Init(TaskHandle_t notify_task);   /* GPIO + EXTI lines, NVIC still off */
void    KEY_EnableIrq(void);                  /* called by the key task once RTOS runs */
uint8_t KEY_ReadRaw(key_id_t id);

#endif /* __BSP_KEY_H */
