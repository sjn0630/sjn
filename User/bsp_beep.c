#include "bsp_beep.h"

#define BEEP_PORT   GPIOA
#define BEEP_PIN    GPIO_Pin_8

void BEEP_Init(void)
{
    GPIO_InitTypeDef gpio;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);

    /* PA8 is a normal GPIO here; the buzzer is switched on/off, not driven
     * with a PWM tone (TIM1_CH1 is not used). */
    gpio.GPIO_Pin   = BEEP_PIN;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(BEEP_PORT, &gpio);

    BEEP_Off();
}

void BEEP_On(void)
{
    GPIO_SetBits(BEEP_PORT, BEEP_PIN);             /* high = sound */
}

void BEEP_Off(void)
{
    GPIO_ResetBits(BEEP_PORT, BEEP_PIN);           /* low = silent */
}
