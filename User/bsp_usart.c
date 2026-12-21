#include "bsp_usart.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include <stdarg.h>
#include <stdio.h>

static QueueHandle_t     s_rx_queue  = NULL;
static SemaphoreHandle_t s_tx_mutex  = NULL;

void USART_Config(void)
{
    GPIO_InitTypeDef  gpio;
    USART_InitTypeDef init;
    NVIC_InitTypeDef  nvic;

    /* Create RTOS objects first, the RX interrupt is enabled afterwards */
    s_rx_queue = xQueueCreate(16, sizeof(char));
    s_tx_mutex = xSemaphoreCreateMutex();

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_USART1 | RCC_APB2Periph_GPIOA, ENABLE);

    /* PA9 = TX, alternate function push-pull */
    gpio.GPIO_Pin   = GPIO_Pin_9;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    gpio.GPIO_Mode  = GPIO_Mode_AF_PP;
    GPIO_Init(GPIOA, &gpio);

    /* PA10 = RX, input floating */
    gpio.GPIO_Pin   = GPIO_Pin_10;
    gpio.GPIO_Mode  = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &gpio);

    USART_StructInit(&init);
    init.USART_BaudRate            = 115200u;
    init.USART_WordLength          = USART_WordLength_8b;
    init.USART_StopBits            = USART_StopBits_1;
    init.USART_Parity              = USART_Parity_No;
    init.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    init.USART_Mode                = USART_Mode_Rx | USART_Mode_Tx;
    USART_Init(USART1, &init);

    USART_ITConfig(USART1, USART_IT_RXNE, ENABLE);

    /* Priority 6: allowed to call FreeRTOS FromISR APIs (max syscall = 5) */
    nvic.NVIC_IRQChannel                   = USART1_IRQn;
    nvic.NVIC_IRQChannelPreemptionPriority = 6;
    nvic.NVIC_IRQChannelSubPriority        = 0;
    nvic.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&nvic);

    USART_Cmd(USART1, ENABLE);
}

BaseType_t USART_ReceiveChar(char *ch, TickType_t wait_ticks)
{
    if (s_rx_queue == NULL)
    {
        return pdFALSE;
    }
    return xQueueReceive(s_rx_queue, ch, wait_ticks);
}

void USART_Printf(const char *fmt, ...)
{
    char    buf[128];
    va_list ap;
    int     len;
    int     i;
    BaseType_t locked = pdFALSE;

    va_start(ap, fmt);
    len = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    if (len <= 0)
    {
        return;
    }
    if (len >= (int)sizeof(buf))
    {
        len = (int)sizeof(buf) - 1;
    }

    /* Take the mutex only when the scheduler is running (the boot messages
     * are printed from main() before vTaskStartScheduler()). */
    if ((s_tx_mutex != NULL) && (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING))
    {
        if (xSemaphoreTake(s_tx_mutex, portMAX_DELAY) == pdTRUE)
        {
            locked = pdTRUE;
        }
    }

    for (i = 0; i < len; i++)
    {
        while (USART_GetFlagStatus(USART1, USART_FLAG_TXE) == RESET)
        {
        }
        USART_SendData(USART1, (uint16_t)(uint8_t)buf[i]);
    }

    if (locked == pdTRUE)
    {
        xSemaphoreGive(s_tx_mutex);
    }
}

void USART1_IRQHandler(void)
{
    BaseType_t woken = pdFALSE;

    if (USART_GetFlagStatus(USART1, USART_FLAG_RXNE) != RESET)
    {
        char ch = (char)(USART_ReceiveData(USART1) & 0xFFu);
        if (s_rx_queue != NULL)
        {
            (void)xQueueSendFromISR(s_rx_queue, &ch, &woken);
        }
    }

    if (USART_GetFlagStatus(USART1, USART_FLAG_ORE) != RESET)
    {
        (void)USART_ReceiveData(USART1);           /* reading SR + DR clears ORE */
    }

    portYIELD_FROM_ISR(woken);
}
