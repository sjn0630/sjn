#include "bsp_key.h"

static TaskHandle_t s_key_task = NULL;

static void key_notify_from_isr(void)
{
    BaseType_t woken = pdFALSE;

    if (s_key_task != NULL)
    {
        /* only wake the key task, the real work is done there */
        xTaskNotifyFromISR(s_key_task, 1u, eSetBits, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

void KEY_Init(TaskHandle_t notify_task)
{
    GPIO_InitTypeDef gpio;
    EXTI_InitTypeDef exti;

    s_key_task = notify_task;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOC |
                           RCC_APB2Periph_AFIO, ENABLE);

    /* KEY1 = PA0, pull-down, pressed pulls the pin high */
    gpio.GPIO_Pin  = GPIO_Pin_0;
    gpio.GPIO_Mode = GPIO_Mode_IPD;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);

    /* KEY2 = PC13, pull-down.  PC13 is only usable as GPIO while the RTC
     * tamper function is disabled (RTC_Init() does that first). */
    gpio.GPIO_Pin  = GPIO_Pin_13;
    gpio.GPIO_Mode = GPIO_Mode_IPD;
    GPIO_Init(GPIOC, &gpio);

    /* EXTI line 0 <- PA0, EXTI line 13 <- PC13, rising edge */
    GPIO_EXTILineConfig(GPIO_PortSourceGPIOA, GPIO_PinSource0);
    GPIO_EXTILineConfig(GPIO_PortSourceGPIOC, GPIO_PinSource13);

    exti.EXTI_Line    = EXTI_Line0 | EXTI_Line13;
    exti.EXTI_Mode    = EXTI_Mode_Interrupt;
    exti.EXTI_Trigger = EXTI_Trigger_Rising;
    exti.EXTI_LineCmd = ENABLE;
    EXTI_Init(&exti);

    /* The NVIC channels are enabled later by KEY_EnableIrq(), once the
     * scheduler is running, so the ISR can safely notify the key task. */
}

void KEY_EnableIrq(void)
{
    NVIC_InitTypeDef nvic;

    /* Interrupt priority 6: numerically >= 5 so it may call FreeRTOS "FromISR"
     * APIs (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY = 5). */
    nvic.NVIC_IRQChannel                   = EXTI0_IRQn;
    nvic.NVIC_IRQChannelPreemptionPriority = 6;
    nvic.NVIC_IRQChannelSubPriority        = 0;
    nvic.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&nvic);

    nvic.NVIC_IRQChannel                   = EXTI15_10_IRQn;
    nvic.NVIC_IRQChannelPreemptionPriority = 6;
    nvic.NVIC_IRQChannelSubPriority        = 1;
    NVIC_Init(&nvic);
}

uint8_t KEY_ReadRaw(key_id_t id)
{
    if (id == KEY_ID_K1)
    {
        return (GPIO_ReadInputDataBit(GPIOA, GPIO_Pin_0) != Bit_RESET) ? 1u : 0u;
    }
    return (GPIO_ReadInputDataBit(GPIOC, GPIO_Pin_13) != Bit_RESET) ? 1u : 0u;
}

void EXTI0_IRQHandler(void)
{
    if (EXTI_GetITStatus(EXTI_Line0) != RESET)
    {
        EXTI_ClearITPendingBit(EXTI_Line0);
        key_notify_from_isr();
    }
}

void EXTI15_10_IRQHandler(void)
{
    if (EXTI_GetITStatus(EXTI_Line13) != RESET)
    {
        EXTI_ClearITPendingBit(EXTI_Line13);
        key_notify_from_isr();
    }
}
