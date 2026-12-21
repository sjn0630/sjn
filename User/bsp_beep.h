#ifndef __BSP_BEEP_H
#define __BSP_BEEP_H

#include "stm32f10x.h"

/* Buzzer on PA8, active high */
void BEEP_Init(void);
void BEEP_On(void);
void BEEP_Off(void);

#endif /* __BSP_BEEP_H */
