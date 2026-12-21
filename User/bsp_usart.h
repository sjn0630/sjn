#ifndef __BSP_USART_H
#define __BSP_USART_H

#include "stm32f10x.h"
#include "FreeRTOS.h"
#include "task.h"

/* USART1: PA9 = TX, PA10 = RX, 115200 8N1.
 * Received bytes are pushed into a small FreeRTOS queue by the RX interrupt
 * and consumed by the command task. */
void       USART_Config(void);
BaseType_t USART_ReceiveChar(char *ch, TickType_t wait_ticks);
void       USART_Printf(const char *fmt, ...);

#endif /* __BSP_USART_H */
