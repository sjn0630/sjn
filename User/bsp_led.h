#ifndef __BSP_LED_H
#define __BSP_LED_H

#include "stm32f10x.h"

/* Seven-colour LED, all active low:
 *   red = PB5, green = PB0, blue = PB1 */
#define LED_COLOR_COUNT   7u

typedef enum
{
    LED_COLOR_RED = 0,
    LED_COLOR_YELLOW,
    LED_COLOR_GREEN,
    LED_COLOR_CYAN,
    LED_COLOR_BLUE,
    LED_COLOR_PURPLE,
    LED_COLOR_WHITE
} led_color_t;

void LED_Init(void);
void LED_AllOff(void);
void LED_ShowColor(uint8_t color);

#endif /* __BSP_LED_H */
