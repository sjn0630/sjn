/**
  ******************************************************************************
  * @file    main.c
  * @brief   FreeRTOS V10.5.1 多任务版：5 个功能全部交给 RTOS 任务调度管理
  *          （野火 STM32F103 指南者 / STM32F103VET6）
  *
  * 任务划分（对应课程的 5 个功能点）：
  *   [任务1] vKeyTask   K1/K2 按键输入：EXTI 中断 -> 二值信号量 -> 任务消抖
  *                      K1 = 蜂鸣器 SOS 开/关，K2 = 七彩灯 开/关
  *   [任务2] vLedTask   七彩灯：TIM3 PWM 硬件输出，任务每 20ms 推进一次色相
  *   [任务3] vBeepTask  蜂鸣器 SOS：任务内用 vTaskDelay 打摩尔斯节拍，
  *                      循环播放，直到收到关闭命令
  *   [任务4] vUartTask  串口：RXNE 中断 -> 队列 -> 任务解析指令并应答
  *   [任务5] vDht11Task DHT11：每 2s 读一次温湿度并主动从串口上报
  *
  * 时基说明（对应"用滴答时钟替代 delay"）：
  *   SysTick 由 FreeRTOS 用作 1ms 内核节拍，任务内所有延时一律使用
  *   vTaskDelay()，不再手写任何 delay 死等；DHT11 需要的微秒级时序
  *   用 DWT 周期计数器实现（与 SysTick 无关，见 dht11.c）。
  *
  * 中断与 RTOS 的关系（优先级数值越小级别越高）：
  *   USART1_IRQn = 6，EXTI0_IRQn = EXTI15_10_IRQn = 7
  *   （>= configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY(5)，可安全调用
  *     xxxFromISR）；
  *   PendSV / SysTick = 15（最低，由 FreeRTOS 内核自动配置）。
  *
  * 上位机串口指令（USART1 115200 8N1，收到字符先原样回显再执行）：
  *   1 七彩灯开      2 七彩灯关
  *   3 蜂鸣器 SOS 开 4 蜂鸣器关
  *   0 全部关闭（灯 + 蜂鸣器）
  *   5 立即读取并打印 DHT11 温湿度
  *   6 DHT11 每 2s 自动上报 开/关（上电默认开）
  *   7/8 硬件自检：蜂鸣器直接通电常响 / 断电（不在横幅中列出）
  ******************************************************************************
  */

#include "stm32f10x.h"
#include "dht11.h"

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"

/* ==================== 引脚定义 ==================== */
/* 蜂鸣器：PA8，高电平响（有源蜂鸣器，PA8 -> BEEP1 跳线 -> R19(1K) -> Q4） */
#define BEEP_PORT       GPIOA
#define BEEP_PIN        GPIO_Pin_8
#define BEEP_RCC        RCC_APB2Periph_GPIOA
#define BEEP_ON()       GPIO_SetBits(BEEP_PORT, BEEP_PIN)
#define BEEP_OFF()      GPIO_ResetBits(BEEP_PORT, BEEP_PIN)

/* 按键：KEY1 = PA0，KEY2 = PC13，外部 4.7K 下拉，按下为高电平 */
#define KEY1_PORT       GPIOA
#define KEY1_PIN        GPIO_Pin_0
#define KEY2_PORT       GPIOC
#define KEY2_PIN        GPIO_Pin_13
#define KEY_RCC         (RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOC)

#define KEY1_DOWN()     (GPIO_ReadInputDataBit(KEY1_PORT, KEY1_PIN) == Bit_SET)
#define KEY2_DOWN()     (GPIO_ReadInputDataBit(KEY2_PORT, KEY2_PIN) == Bit_SET)

/* 串口：USART1，PA9 = TX，PA10 = RX，经 CH340 接电脑（COM3，115200 8N1） */
#define UART            USART1
#define UART_RCC        RCC_APB2Periph_USART1
#define UART_PORT       GPIOA
#define UART_TX_PIN     GPIO_Pin_9
#define UART_RX_PIN     GPIO_Pin_10
#define UART_BAUD       115200U

/* RGB 七彩灯：共阳（阳极接 3V3，低电平点亮），PWM 用 TIM3 的 CH2/CH3/CH4 */
#define RGB_PORT        GPIOB
#define RGB_PINS        (GPIO_Pin_5 | GPIO_Pin_0 | GPIO_Pin_1)
#define RGB_RCC         RCC_APB2Periph_GPIOB
#define RGB_AFIO_RCC    RCC_APB2Periph_AFIO
#define RGB_TIM         TIM3

/* EXTI 线路号，直接操作寄存器，未启用 stm32f10x_exti.c */
#define EXTI_LINE_0     ((uint32_t)0x00000001U)
#define EXTI_LINE_13    ((uint32_t)0x00002000U)

/* ==================== 参数常量 ==================== */
#define PWM_PSC         71U      /* 72MHz/(71+1) = 1MHz 计数频率 */
#define PWM_ARR         999U     /* 1MHz/(999+1) = 1kHz PWM 频率 */
#define DUTY_FULL       1000U    /* 100% 占空比 */

#define HUE_MAX         6000U    /* 色相一圈 0~5999 */
#define HUE_STEP        20U      /* 每次色相步进 */
#define HUE_TICK_MS     20U      /* 七彩灯每 20ms 推进一步，一圈约 6 秒 */

#define DHT11_PERIOD_MS 2000U    /* DHT11 温湿度自动上报周期 2 秒 */
#define KEY_DEBOUNCE_MS 50U      /* 按键消抖时间 50ms */

/* SOS 摩尔斯时基：1 个单位 = 200ms */
#define MORSE_UNIT_MS   200U
#define DOT_MS          (1U * MORSE_UNIT_MS)
#define DASH_MS         (3U * MORSE_UNIT_MS)
#define GAP_MS          (1U * MORSE_UNIT_MS)
#define LETTER_GAP_MS   (3U * MORSE_UNIT_MS)
#define WORD_GAP_MS     (7U * MORSE_UNIT_MS)

#define SOS_SEGMENTS    18U

/* 一轮 SOS：S(...) + 字母间隔 + O(---) + 字母间隔 + S(...) + 词间隔 */
static const uint8_t sos_level[SOS_SEGMENTS] =
{
    1U, 0U,  1U, 0U,  1U, 0U,
    1U, 0U,  1U, 0U,  1U, 0U,
    1U, 0U,  1U, 0U,  1U, 0U
};

static const uint16_t sos_time[SOS_SEGMENTS] =
{
    DOT_MS, GAP_MS,  DOT_MS, GAP_MS,  DOT_MS, LETTER_GAP_MS,
    DASH_MS, GAP_MS, DASH_MS, GAP_MS, DASH_MS, LETTER_GAP_MS,
    DOT_MS, GAP_MS,  DOT_MS, GAP_MS,  DOT_MS, WORD_GAP_MS
};

/* ==================== RTOS 对象 ==================== */
static QueueHandle_t      xCmdQueue  = NULL;   /* 串口指令队列（元素为 char） */
static SemaphoreHandle_t  xKey1Sem   = NULL;   /* K1 按键二值信号量（ISR 释放） */
static SemaphoreHandle_t  xKey2Sem   = NULL;   /* K2 按键二值信号量（ISR 释放） */
static SemaphoreHandle_t  xUartMutex = NULL;   /* 串口打印互斥量（防输出交错） */
static SemaphoreHandle_t  xDhtMutex  = NULL;   /* DHT11 读取互斥量（防并发读） */

/* ==================== 任务间共享状态（单字节，读写原子） ==================== */
static volatile uint8_t g_sos_on   = 0U;   /* 1 = 蜂鸣器 SOS 循环播放 */
static volatile uint8_t g_led_on   = 0U;   /* 1 = 七彩灯亮 */
static volatile uint8_t g_dht_auto = 1U;   /* 1 = DHT11 每 2s 自动上报 */

/* ==================== 蜂鸣器 ==================== */
static void beep_init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(BEEP_RCC, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = BEEP_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(BEEP_PORT, &GPIO_InitStructure);

    BEEP_OFF();
}

/* ==================== 串口 USART1 ==================== */
static void uart_send_char(uint8_t ch)
{
    while (USART_GetFlagStatus(UART, USART_FLAG_TXE) == RESET)
    {
    }
    USART_SendData(UART, (uint16_t)ch);
}

/* 底层发送（不加锁，供 ISR 回显和已持锁的任务使用） */
static void uart_send_str(const char *str)
{
    while (*str != '\0')
    {
        uart_send_char((uint8_t)(*str));
        str++;
    }
}

/* 任务内打印：带互斥量，防止多个任务的输出互相穿插 */
static void os_puts(const char *str)
{
    xSemaphoreTake(xUartMutex, portMAX_DELAY);
    uart_send_str(str);
    xSemaphoreGive(xUartMutex);
}

/* 十进制打印 0~255（不依赖 sprintf / 微库） */
static void uart_send_u8(uint8_t v)
{
    char    s[4];
    uint8_t i = 0U;

    if (v >= 100U)
    {
        s[i] = (char)('0' + (v / 100U));
        i++;
    }

    if (v >= 10U)
    {
        s[i] = (char)('0' + ((v / 10U) % 10U));
        i++;
    }

    s[i] = (char)('0' + (v % 10U));
    i++;
    s[i] = '\0';

    uart_send_str(s);
}

static void uart_init(void)
{
    GPIO_InitTypeDef  GPIO_InitStructure;
    USART_InitTypeDef USART_InitStructure;

    RCC_APB2PeriphClockCmd(UART_RCC | RCC_APB2Periph_GPIOA, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = UART_TX_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(UART_PORT, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin  = UART_RX_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(UART_PORT, &GPIO_InitStructure);

    USART_InitStructure.USART_BaudRate            = UART_BAUD;
    USART_InitStructure.USART_WordLength          = USART_WordLength_8b;
    USART_InitStructure.USART_StopBits            = USART_StopBits_1;
    USART_InitStructure.USART_Parity              = USART_Parity_No;
    USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    USART_InitStructure.USART_Mode                = USART_Mode_Rx | USART_Mode_Tx;
    USART_Init(UART, &USART_InitStructure);

    USART_ITConfig(UART, USART_IT_RXNE, ENABLE);

    /* 优先级 6 >= 5，ISR 内可安全调用 xQueueSendFromISR */
    NVIC_SetPriority(USART1_IRQn, 6U);
    NVIC_EnableIRQ(USART1_IRQn);

    USART_Cmd(UART, ENABLE);
}

/* ==================== DHT11 读取并打印（任务1/4 共用，互斥保护） ==================== */
static void dht11_report(void)
{
    uint8_t t  = 0U;
    uint8_t h  = 0U;
    uint8_t ok;

    xSemaphoreTake(xDhtMutex, portMAX_DELAY);
    ok = DHT11_ReadData(&t, &h);
    xSemaphoreGive(xDhtMutex);

    xSemaphoreTake(xUartMutex, portMAX_DELAY);

    if (ok == DHT11_OK)
    {
        uart_send_str("DHT11: TEMP=");
        uart_send_u8(t);
        uart_send_str("C  HUMI=");
        uart_send_u8(h);
        uart_send_str("%\r\n");
    }
    else
    {
        uart_send_str("DHT11:FAIL\r\n");
    }

    xSemaphoreGive(xUartMutex);
}

/* ==================== RGB 七彩灯 ==================== */
static void rgb_pins_af(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    GPIO_InitStructure.GPIO_Pin   = RGB_PINS;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(RGB_PORT, &GPIO_InitStructure);
}

static void rgb_pins_off(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    GPIO_InitStructure.GPIO_Pin   = RGB_PINS;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(RGB_PORT, &GPIO_InitStructure);

    GPIO_SetBits(RGB_PORT, RGB_PINS);   /* 共阳拉高 = 熄灭 */
}

static void rgb_init(void)
{
    TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;
    TIM_OCInitTypeDef       TIM_OCInitStructure;

    RCC_APB2PeriphClockCmd(RGB_RCC | RGB_AFIO_RCC, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3, ENABLE);

    /* PB5 作为 TIM3_CH2 需部分重映射，与彩屏所用的 TIM3 引脚错开 */
    GPIO_PinRemapConfig(GPIO_PartialRemap_TIM3, ENABLE);

    rgb_pins_off();

    TIM_TimeBaseStructure.TIM_Prescaler     = PWM_PSC;
    TIM_TimeBaseStructure.TIM_Period        = PWM_ARR;
    TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;
    TIM_TimeBaseStructure.TIM_CounterMode   = TIM_CounterMode_Up;
    TIM_TimeBaseInit(RGB_TIM, &TIM_TimeBaseStructure);

    TIM_OCInitStructure.TIM_OCMode      = TIM_OCMode_PWM1;
    TIM_OCInitStructure.TIM_OutputState = TIM_OutputState_Enable;
    TIM_OCInitStructure.TIM_OCPolarity  = TIM_OCPolarity_Low;   /* 共阳低电平点亮 */
    TIM_OCInitStructure.TIM_Pulse       = 0U;

    TIM_OC2Init(RGB_TIM, &TIM_OCInitStructure);    /* 红 PB5 */
    TIM_OC3Init(RGB_TIM, &TIM_OCInitStructure);    /* 绿 PB0 */
    TIM_OC4Init(RGB_TIM, &TIM_OCInitStructure);    /* 蓝 PB1 */

    TIM_OC2PreloadConfig(RGB_TIM, TIM_OCPreload_Enable);
    TIM_OC3PreloadConfig(RGB_TIM, TIM_OCPreload_Enable);
    TIM_OC4PreloadConfig(RGB_TIM, TIM_OCPreload_Enable);
    TIM_ARRPreloadConfig(RGB_TIM, ENABLE);

    TIM_SetCompare2(RGB_TIM, 0U);
    TIM_SetCompare3(RGB_TIM, 0U);
    TIM_SetCompare4(RGB_TIM, 0U);

    TIM_Cmd(RGB_TIM, ENABLE);
}

/* 六色渐变驱动：hue 0~5999 -> 红-黄-绿-青-蓝-品红-红 */
static void rgb_show(uint16_t h)
{
    uint16_t sector = h / 1000U;
    uint16_t frac   = h % 1000U;
    uint16_t up     = frac;
    uint16_t down   = DUTY_FULL - frac;
    uint16_t r = 0U, g = 0U, b = 0U;

    switch (sector)
    {
        case 0U:  r = DUTY_FULL; g = up;        b = 0U;        break;
        case 1U:  r = down;      g = DUTY_FULL; b = 0U;        break;
        case 2U:  r = 0U;        g = DUTY_FULL; b = up;        break;
        case 3U:  r = 0U;        g = down;      b = DUTY_FULL; break;
        case 4U:  r = up;        g = 0U;        b = DUTY_FULL; break;
        default:  r = DUTY_FULL; g = 0U;        b = down;      break;
    }

    TIM_SetCompare2(RGB_TIM, r);
    TIM_SetCompare3(RGB_TIM, g);
    TIM_SetCompare4(RGB_TIM, b);
}

static void led_on(void)
{
    g_led_on = 1U;
    rgb_pins_af();
}

static void led_off(void)
{
    g_led_on = 0U;

    TIM_SetCompare2(RGB_TIM, 0U);
    TIM_SetCompare3(RGB_TIM, 0U);
    TIM_SetCompare4(RGB_TIM, 0U);

    rgb_pins_off();
}

/* ==================== 按键 EXTI 初始化 ==================== */
static void key_init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(KEY_RCC | RCC_APB2Periph_AFIO, ENABLE);

    GPIO_InitStructure.GPIO_Pin  = KEY1_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPD;
    GPIO_Init(KEY1_PORT, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin  = KEY2_PIN;
    GPIO_Init(KEY2_PORT, &GPIO_InitStructure);

    GPIO_EXTILineConfig(GPIO_PortSourceGPIOA, GPIO_PinSource0);
    GPIO_EXTILineConfig(GPIO_PortSourceGPIOC, GPIO_PinSource13);

    EXTI->IMR  |= (EXTI_LINE_0 | EXTI_LINE_13);
    EXTI->RTSR |= (EXTI_LINE_0 | EXTI_LINE_13);     /* 上升沿触发（按下变高） */
    EXTI->FTSR &= ~(EXTI_LINE_0 | EXTI_LINE_13);

    EXTI->PR = (EXTI_LINE_0 | EXTI_LINE_13);

    /* 优先级 7 >= 5，ISR 内可安全调用 xSemaphoreGiveFromISR */
    NVIC_SetPriority(EXTI0_IRQn, 7U);
    NVIC_EnableIRQ(EXTI0_IRQn);
    NVIC_SetPriority(EXTI15_10_IRQn, 7U);
    NVIC_EnableIRQ(EXTI15_10_IRQn);
}

/* ==================== 任务 1：按键（K1 = 蜂鸣器 SOS，K2 = 七彩灯） ====================
   EXTI 中断只负责"释放信号量"，真正的消抖与动作在任务里完成 */
static void vKeyTask(void *pvParameters)
{
    (void)pvParameters;

    for (;;)
    {
        /* K1：按一下蜂鸣器 SOS 响，再按一下停 */
        if (xSemaphoreTake(xKey1Sem, pdMS_TO_TICKS(10)) == pdTRUE)
        {
            vTaskDelay(pdMS_TO_TICKS(KEY_DEBOUNCE_MS));   /* 任务级消抖 */

            if (KEY1_DOWN() != 0U)
            {
                if (g_sos_on == 0U)
                {
                    g_sos_on = 1U;
                    os_puts("BEEP:ON\r\n");
                }
                else
                {
                    g_sos_on = 0U;
                    BEEP_OFF();                            /* 立即静音 */
                    os_puts("BEEP:OFF\r\n");
                }
            }
        }

        /* K2：按一下七彩灯亮，再按一下灭 */
        if (xSemaphoreTake(xKey2Sem, pdMS_TO_TICKS(10)) == pdTRUE)
        {
            vTaskDelay(pdMS_TO_TICKS(KEY_DEBOUNCE_MS));

            if (KEY2_DOWN() != 0U)
            {
                if (g_led_on == 0U)
                {
                    led_on();
                    os_puts("LED:ON\r\n");
                }
                else
                {
                    led_off();
                    os_puts("LED:OFF\r\n");
                }
            }
        }
    }
}

/* ==================== 任务 2：七彩灯（每 20ms 推进色相） ==================== */
static void vLedTask(void *pvParameters)
{
    static uint16_t hue = 0U;

    (void)pvParameters;

    for (;;)
    {
        if (g_led_on != 0U)
        {
            rgb_show(hue);

            hue += HUE_STEP;
            if (hue >= HUE_MAX)
            {
                hue = 0U;
            }
        }

        vTaskDelay(pdMS_TO_TICKS(HUE_TICK_MS));
    }
}

/* ==================== 任务 3：蜂鸣器 SOS（循环播放直到关闭） ==================== */
static void vBeepTask(void *pvParameters)
{
    uint16_t i;

    (void)pvParameters;

    for (;;)
    {
        if (g_sos_on == 0U)
        {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        /* 播一轮 SOS（18 段），中途收到关闭立即退出循环 */
        for (i = 0U; (i < SOS_SEGMENTS) && (g_sos_on != 0U); i++)
        {
            if (sos_level[i] != 0U)
            {
                BEEP_ON();
            }
            else
            {
                BEEP_OFF();
            }

            vTaskDelay(pdMS_TO_TICKS(sos_time[i]));   /* RTOS 节拍延时 */
        }
    }
}

/* ==================== 任务 4：串口指令（队列收一个处理一个） ==================== */
static void vUartTask(void *pvParameters)
{
    char ch;

    (void)pvParameters;

    for (;;)
    {
        if (xQueueReceive(xCmdQueue, &ch, portMAX_DELAY) != pdTRUE)
        {
            continue;
        }

        switch (ch)
        {
            case '1':                       /* 七彩灯 开 */
                led_on();
                os_puts("LED:ON\r\n");
                break;

            case '2':                       /* 七彩灯 关 */
                led_off();
                os_puts("LED:OFF\r\n");
                break;

            case '3':                       /* 蜂鸣器 SOS 开 */
                g_sos_on = 1U;
                os_puts("BEEP:ON\r\n");
                break;

            case '4':                       /* 蜂鸣器 关 */
                g_sos_on = 0U;
                BEEP_OFF();
                os_puts("BEEP:OFF\r\n");
                break;

            case '0':                       /* 关闭全部系统 */
                g_sos_on = 0U;
                BEEP_OFF();
                led_off();
                os_puts("ALL:OFF\r\n");
                break;

            case '5':                       /* 立即读取并打印 DHT11 温湿度 */
                dht11_report();
                break;

            case '6':                       /* DHT11 自动上报 开/关 */
                g_dht_auto = (uint8_t)(g_dht_auto ^ 1U);

                if (g_dht_auto != 0U)
                {
                    os_puts("DHT11 AUTO:ON\r\n");
                }
                else
                {
                    os_puts("DHT11 AUTO:OFF\r\n");
                }
                break;

            case '7':                       /* 硬件自检：蜂鸣器直接通电常响 */
                g_sos_on = 0U;
                BEEP_ON();
                os_puts("BEEP DIRECT ON\r\n");
                break;

            case '8':                       /* 硬件自检结束：蜂鸣器断电 */
                g_sos_on = 0U;
                BEEP_OFF();
                os_puts("BEEP DIRECT OFF\r\n");
                break;

            case '\r':
            case '\n':
            case ' ':
                break;

            default:
                os_puts("ERR: 1~6,0\r\n");
                break;
        }
    }
}

/* ==================== 任务 5：DHT11 温湿度每 2s 自动上报 ==================== */
static void vDht11Task(void *pvParameters)
{
    (void)pvParameters;

    vTaskDelay(pdMS_TO_TICKS(1000));   /* 上电稳定 1s 再开始读 */

    for (;;)
    {
        if (g_dht_auto != 0U)
        {
            dht11_report();
        }

        vTaskDelay(pdMS_TO_TICKS(DHT11_PERIOD_MS));
    }
}

/* ==================== 中断服务函数 ==================== */
/* K1（PA0）：蜂鸣器 SOS 开/关，ISR 里做 50ms 间隔过滤后释放信号量 */
void EXTI0_IRQHandler(void)
{
    static TickType_t last = 0;
    TickType_t  now;
    BaseType_t  woken = pdFALSE;

    if ((EXTI->PR & EXTI_LINE_0) == 0U)
    {
        return;
    }

    EXTI->PR = EXTI_LINE_0;

    now = xTaskGetTickCountFromISR();
    if ((now - last) >= pdMS_TO_TICKS(KEY_DEBOUNCE_MS))
    {
        if (KEY1_DOWN() != 0U)
        {
            last = now;
            xSemaphoreGiveFromISR(xKey1Sem, &woken);
        }
    }

    portYIELD_FROM_ISR(woken);
}

/* K2（PC13）：七彩灯 开/关，EXTI10~15 共享入口，本工程只接 PC13 */
void EXTI15_10_IRQHandler(void)
{
    static TickType_t last = 0;
    TickType_t  now;
    BaseType_t  woken = pdFALSE;

    if ((EXTI->PR & EXTI_LINE_13) == 0U)
    {
        return;
    }

    EXTI->PR = EXTI_LINE_13;

    now = xTaskGetTickCountFromISR();
    if ((now - last) >= pdMS_TO_TICKS(KEY_DEBOUNCE_MS))
    {
        if (KEY2_DOWN() != 0U)
        {
            last = now;
            xSemaphoreGiveFromISR(xKey2Sem, &woken);
        }
    }

    portYIELD_FROM_ISR(woken);
}

/* 串口接收：每来一个字节，先 char 型原样回显，再入指令队列 */
void USART1_IRQHandler(void)
{
    uint8_t    ch;
    BaseType_t woken = pdFALSE;

    /* 先处理溢出：读 DR 清 ORE，防止中断锁死 */
    if (USART_GetFlagStatus(UART, USART_FLAG_ORE) != RESET)
    {
        (void)USART_ReceiveData(UART);
        return;
    }

    if (USART_GetITStatus(UART, USART_IT_RXNE) != RESET)
    {
        ch = (uint8_t)USART_ReceiveData(UART);

        uart_send_char(ch);                                   /* 回显 */
        (void)xQueueSendFromISR(xCmdQueue, &ch, &woken);      /* 入队 */

        portYIELD_FROM_ISR(woken);
    }
}

/* ==================== 主函数 ==================== */
int main(void)
{
    /* 优先级分组 4：4 位全部用作抢占优先级（FreeRTOS 在 Cortex-M3 上的要求） */
    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_4);

    /* 硬件初始化（此阶段先不打开外设中断） */
    rgb_init();
    beep_init();
    DHT11_Init();

    /* 创建 RTOS 通信与同步对象 */
    xCmdQueue  = xQueueCreate(32, sizeof(char));
    xKey1Sem   = xSemaphoreCreateBinary();
    xKey2Sem   = xSemaphoreCreateBinary();
    xUartMutex = xSemaphoreCreateMutex();
    xDhtMutex  = xSemaphoreCreateMutex();

    /* 创建 5 个功能任务（栈单位为字，即 x4 字节） */
    (void)xTaskCreate(vKeyTask,   "KEY",   128, NULL, 3, NULL);
    (void)xTaskCreate(vLedTask,   "LED",   128, NULL, 2, NULL);
    (void)xTaskCreate(vBeepTask,  "BEEP",  128, NULL, 2, NULL);
    (void)xTaskCreate(vUartTask,  "UART",  256, NULL, 4, NULL);
    (void)xTaskCreate(vDht11Task, "DHT11", 256, NULL, 2, NULL);

    /* 对象与任务就绪后再开串口/按键中断，避免 ISR 访问到空句柄 */
    uart_init();
    key_init();

    uart_send_str("\r\n=== STM32F103 FreeRTOS V10.5.1 (5 tasks) ===\r\n");
    uart_send_str("Tasks: KEY / LED / BEEP-SOS / UART / DHT11\r\n");
    uart_send_str("1=LED ON  2=LED OFF  3=BEEP SOS ON  4=BEEP OFF  0=ALL OFF\r\n");
    uart_send_str("5=DHT11 read  6=DHT11 auto ON/OFF  K1=BEEP  K2=LED\r\n");
    uart_send_str("Ready.\r\n");

    /* 启动调度器：从此 5 个任务由 FreeRTOS 接管，正常不会返回 */
    vTaskStartScheduler();

    /* 只有在堆不足导致 IDLE 任务创建失败时才会走到这里 */
    while (1)
    {
    }
}
