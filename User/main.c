/**
  ******************************************************************************
  * @file    main.c
  * @brief   SysTick 精准系统时钟 + 串口上位机控制
  *          （野火 STM32F103 指南者 / STM32F103VET6）
  *
  * 硬件连接（依据《野火_指南者原理图_2020-05-06.pdf》）：
  *   串口 USART1：PA9 = TX，PA10 = RX，经板载 CH340 接电脑（COM3），115200 8N1
  *   蜂鸣器：PA8 -> R19(1K) -> Q4(NPN) 基极；PA8 高电平响（有源蜂鸣器）
  *   按键：KEY1 = PA0，KEY2 = PC13；外部 4.7K 下拉，按下为高电平
  *   RGB 彩灯（共阳极，阳极接 3V3，引脚低电平点亮）
  *       红 R -> PB5（TIM3_CH2，必须 TIM3 部分重映射）
  *       绿 G -> PB0（TIM3_CH3）
  *       蓝 B -> PB1（TIM3_CH4）
  *
  * 上位机串口指令（单字符，收到立即执行并回显该字符）：
  *   1 -> 七彩灯 亮（PWM 平滑变色）
  *   2 -> 七彩灯 灭
  *   3 -> 蜂鸣器 响（循环发送 SOS 摩尔斯信号，直到收到 4 或 0）
  *   4 -> 蜂鸣器 关
  *   0 -> 关闭全部系统（灯灭 + 蜂鸣器停）
  *   5 -> 立即读取 DHT11 温湿度（PE6 单总线）并打印
  *   6 -> DHT11 自动上报（每 2 秒打印一次温湿度）开 / 关，上电默认开
  *
  * 精准时基：
  *   SysTick = SystemCoreClock/1000，严格 1ms 中断一次。
  *   SOS 摩尔斯时序（每 10ms 推进一段）、七彩灯色相（每 20ms 推进一步）、
  *   按键消抖，全部统一由这一个毫秒时基驱动，主循环不做任何软件延时。
  *
  * 中断资源：
  *   SysTick_IRQn    ：1ms 系统节拍，SOS 与彩灯时序都在这里推进
  *   USART1_IRQn     ：收到字节存入环形缓冲
  *   EXTI0_IRQn      ：K1（PA0）= 蜂鸣器 SOS 开/关
  *   EXTI15_10_IRQn  ：K2（PC13）= 七彩灯 开/关
  ******************************************************************************
  */

#include "stm32f10x.h"
#include "dht11.h"

/* ==================== 引脚定义 ==================== */
/* 蜂鸣器：PA8，高电平响 */
#define BEEP_PORT       GPIOA
#define BEEP_PIN        GPIO_Pin_8
#define BEEP_RCC        RCC_APB2Periph_GPIOA
#define BEEP_ON()       GPIO_SetBits(BEEP_PORT, BEEP_PIN)
#define BEEP_OFF()      GPIO_ResetBits(BEEP_PORT, BEEP_PIN)

/* 按键：KEY1=PA0，KEY2=PC13，外部 4.7K 下拉，按下为高电平 */
#define KEY1_PORT       GPIOA
#define KEY1_PIN        GPIO_Pin_0
#define KEY2_PORT       GPIOC
#define KEY2_PIN        GPIO_Pin_13
#define KEY_RCC         (RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOC)

#define KEY1_DOWN()     (GPIO_ReadInputDataBit(KEY1_PORT, KEY1_PIN) == Bit_SET)
#define KEY2_DOWN()     (GPIO_ReadInputDataBit(KEY2_PORT, KEY2_PIN) == Bit_SET)

/* 串口：USART1，PA9=TX，PA10=RX */
#define UART            USART1
#define UART_RCC        RCC_APB2Periph_USART1
#define UART_PORT       GPIOA
#define UART_TX_PIN     GPIO_Pin_9
#define UART_RX_PIN     GPIO_Pin_10
#define UART_BAUD       115200U
#define RX_BUF_SIZE     32U

/* RGB 彩灯：共阳，低电平点亮，PWM 由 TIM3 的 CH2/CH3/CH4 输出 */
#define RGB_PORT        GPIOB
#define RGB_PINS        (GPIO_Pin_5 | GPIO_Pin_0 | GPIO_Pin_1)
#define RGB_RCC         RCC_APB2Periph_GPIOB
#define RGB_AFIO_RCC    RCC_APB2Periph_AFIO
#define RGB_TIM         TIM3

/* ==================== 参数定义 ==================== */
#define PWM_PSC         71U      /* 72MHz/(71+1)=1MHz 计数频率 */
#define PWM_ARR         999U     /* 1MHz/(999+1)=1kHz PWM 频率 */
#define DUTY_FULL       1000U    /* 100% 占空比 */

#define HUE_MAX         6000U    /* 色相一圈 0~5999 */
#define HUE_STEP        20U      /* 每步色相增量 */
#define HUE_TICK_MS     20U      /* 每 20ms 推进一步，一圈约 6 秒 */

#define SOS_TICK_MS     10U      /* SOS 每 10ms 推进一段 */
#define DHT11_PERIOD_MS 2000U   /* DHT11 温湿度自动上报周期 2 秒 */
#define KEY_DEBOUNCE_MS 50U      /* 两次有效按键之间至少 50ms */

/* EXTI 线掩码，直接操作寄存器，不依赖 stm32f10x_exti.c */
#define EXTI_LINE_0     ((uint32_t)0x00000001U)
#define EXTI_LINE_13    ((uint32_t)0x00002000U)

/* SOS 摩尔斯时序：1 个单位 = 200ms */
#define MORSE_UNIT_MS   200U
#define DOT_MS          (1U * MORSE_UNIT_MS)
#define DASH_MS         (3U * MORSE_UNIT_MS)
#define GAP_MS          (1U * MORSE_UNIT_MS)
#define LETTER_GAP_MS   (3U * MORSE_UNIT_MS)
#define WORD_GAP_MS     (7U * MORSE_UNIT_MS)

#define SOS_SEGMENTS    18U

/* 一段 SOS：S(...) + 字母间隔 + O(---) + 字母间隔 + S(...) + 单词间隔 */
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

/* ==================== 全局状态 ==================== */
volatile uint32_t ms_ticks = 0U;             /* SysTick 毫秒计数，全系统唯一时基（dht11.c 读后补偿） */

static volatile uint8_t  key1_event = 0U;    /* 中断置位、主循环清除 */
static volatile uint8_t  key2_event = 0U;
static uint32_t key1_last_ms = 0U;
static uint32_t key2_last_ms = 0U;

static volatile uint8_t  sos_on     = 0U;    /* 1-蜂鸣器 SOS 循环播放中 */
static volatile uint16_t sos_index  = 0U;
static volatile uint16_t sos_remain = 0U;

static volatile uint8_t  rx_buf[RX_BUF_SIZE];/* 串口接收环形缓冲 */
static volatile uint8_t  rx_head = 0U;
static volatile uint8_t  rx_tail = 0U;

static volatile uint8_t  rgb_on = 0U;        /* 七彩灯开关 */
static uint16_t hue     = 0U;                /* 当前色相 */

static uint8_t  dht11_auto    = 1U;   /* 1-自动上报温湿度 */
static uint32_t last_dht11_ms = 0U;   /* 上次上报时刻 */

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

static void uart_send_str(const char *str)
{
    while (*str != '\0')
    {
        uart_send_char((uint8_t)(*str));
        str++;
    }
}

/* 把收到的字符原样送回，形参与内容都是 char 型 */
static void uart_echo_char(char c)
{
    uart_send_char((uint8_t)c);
}

/* 以十进制打印 0~255（不依赖 sprintf / 微库） */
static void uart_send_u8(uint8_t v)
{
    char   s[4];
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

/* 读取 DHT11 并打印温湿度；传感器异常时打印 FAIL */
static void dht11_report(void)
{
    uint8_t dt;
    uint8_t dh;

    if (DHT11_ReadData(&dt, &dh) == DHT11_OK)
    {
        uart_send_str("DHT11: TEMP=");
        uart_send_u8(dt);
        uart_send_str("C  HUMI=");
        uart_send_u8(dh);
        uart_send_str("%\r\n");
    }
    else
    {
        uart_send_str("DHT11:FAIL\r\n");
    }
}

/* 从环形缓冲取一个字节，返回 1 表示取到 */
static uint8_t uart_read_char(uint8_t *ch)
{
    if (rx_head == rx_tail)
    {
        return 0U;
    }

    *ch = rx_buf[rx_tail];
    rx_tail = (uint8_t)((rx_tail + 1U) % RX_BUF_SIZE);
    return 1U;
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

    NVIC_SetPriority(USART1_IRQn, 2U);
    NVIC_EnableIRQ(USART1_IRQn);

    USART_Cmd(UART, ENABLE);
}

/* ==================== 按键 + EXTI 初始化 ==================== */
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
    EXTI->RTSR |= (EXTI_LINE_0 | EXTI_LINE_13);
    EXTI->FTSR &= ~(EXTI_LINE_0 | EXTI_LINE_13);

    EXTI->PR = (EXTI_LINE_0 | EXTI_LINE_13);

    NVIC_SetPriority(EXTI0_IRQn, 1U);
    NVIC_EnableIRQ(EXTI0_IRQn);
    NVIC_SetPriority(EXTI15_10_IRQn, 1U);
    NVIC_EnableIRQ(EXTI15_10_IRQn);
}

/* ==================== SysTick 精准 1ms 系统时钟 ==================== */
static void systick_init(void)
{
    /* SystemCoreClock=72MHz，装载值=72000，误差为零，严格 1ms 一拍 */
    (void)SysTick_Config(SystemCoreClock / 1000U);
    NVIC_SetPriority(SysTick_IRQn, 0U);   /* 时基最高优先级，保证时序精准 */
}

/* ==================== RGB 彩灯 ==================== */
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

    GPIO_SetBits(RGB_PORT, RGB_PINS);
}

static void rgb_init(void)
{
    TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;
    TIM_OCInitTypeDef       TIM_OCInitStructure;

    RCC_APB2PeriphClockCmd(RGB_RCC | RGB_AFIO_RCC, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3, ENABLE);

    /* PB5 作为 TIM3_CH2 必须部分重映射，否则红灯不受 TIM3 控制而常亮 */
    GPIO_PinRemapConfig(GPIO_PartialRemap_TIM3, ENABLE);

    rgb_pins_off();

    TIM_TimeBaseStructure.TIM_Prescaler     = PWM_PSC;
    TIM_TimeBaseStructure.TIM_Period        = PWM_ARR;
    TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;
    TIM_TimeBaseStructure.TIM_CounterMode   = TIM_CounterMode_Up;
    TIM_TimeBaseInit(RGB_TIM, &TIM_TimeBaseStructure);

    TIM_OCInitStructure.TIM_OCMode      = TIM_OCMode_PWM1;
    TIM_OCInitStructure.TIM_OutputState = TIM_OutputState_Enable;
    TIM_OCInitStructure.TIM_OCPolarity  = TIM_OCPolarity_Low;   /* 共阳，低电平点亮 */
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

/* 按色相输出颜色：hue 0~5999 -> 红-黄-绿-青-蓝-紫-红 */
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

/* 七彩渐变：SysTick 中断里每 20ms 调用一次 */
static void rgb_hue_tick(void)
{
    if (rgb_on == 0U)
    {
        return;
    }

    rgb_show(hue);

    hue += HUE_STEP;
    if (hue >= HUE_MAX)
    {
        hue = 0U;
    }
}

/* ==================== SOS 摩尔斯信号 ==================== */
static void sos_start(void)
{
    sos_on     = 0U;              /* 先停，再配，最后开，防止中断中途推进 */
    sos_index  = 0U;
    sos_remain = sos_time[0];

    if (sos_level[0] != 0U)
    {
        BEEP_ON();
    }
    else
    {
        BEEP_OFF();
    }

    sos_on = 1U;
}

static void sos_stop(void)
{
    sos_on     = 0U;
    sos_index  = 0U;
    sos_remain = 0U;

    BEEP_OFF();
}

/* SysTick 中断里每 10ms 调用一次：循环播放，直到 sos_on 被清 0 */
static void sos_tick(void)
{
    if (sos_on == 0U)
    {
        return;
    }

    if (sos_remain > SOS_TICK_MS)
    {
        sos_remain -= SOS_TICK_MS;
        return;
    }

    sos_index++;
    if (sos_index >= SOS_SEGMENTS)
    {
        sos_index = 0U;           /* 一轮播完回到开头，循环发送 SOS */
    }

    sos_remain = sos_time[sos_index];

    if (sos_level[sos_index] != 0U)
    {
        BEEP_ON();
    }
    else
    {
        BEEP_OFF();
    }
}

/* ==================== 系统动作（串口指令与按键共用） ==================== */
static void led_on(void)
{
    rgb_on = 1U;
    rgb_pins_af();
    rgb_show(hue);
}

static void led_off(void)
{
    rgb_on = 0U;

    TIM_SetCompare2(RGB_TIM, 0U);
    TIM_SetCompare3(RGB_TIM, 0U);
    TIM_SetCompare4(RGB_TIM, 0U);

    rgb_pins_off();
}

static void beep_sos_on(void)
{
    sos_start();
}

static void beep_sos_off(void)
{
    sos_stop();
}

/* 0：关闭全部系统 */
static void all_off(void)
{
    sos_stop();
    led_off();
}

/* ==================== 串口指令解析 ==================== */
/* 收到一个字符（char 型）：先原样回显，再按指令表执行 */
static void uart_handle_cmd(char ch)
{
    uart_echo_char(ch);           /* 回显：发什么字符回什么字符 */

    switch (ch)
    {
        case '1':                       /* 七彩灯 亮 */
            led_on();
            uart_send_str("LED:ON\r\n");
            break;

        case '2':                       /* 七彩灯 灭 */
            led_off();
            uart_send_str("LED:OFF\r\n");
            break;

        case '3':                       /* 蜂鸣器 SOS 响 */
            beep_sos_on();
            uart_send_str("BEEP:ON\r\n");
            break;

        case '4':                       /* 蜂鸣器 关 */
            beep_sos_off();
            uart_send_str("BEEP:OFF\r\n");
            break;

        case '0':                       /* 关闭全部系统 */
            all_off();
            uart_send_str("ALL:OFF\r\n");
            break;

        case '5':                       /* 立即读取并打印 DHT11 温湿度 */
            dht11_report();
            break;

        case '6':                       /* DHT11 自动上报 开/关 */
            dht11_auto = (uint8_t)(dht11_auto ^ 1U);

            if (dht11_auto != 0U)
            {
                uart_send_str("DHT11 AUTO:ON\r\n");
            }
            else
            {
                uart_send_str("DHT11 AUTO:OFF\r\n");
            }
            break;

        case '7':                       /* 硬件测试：蜂鸣器引脚直接通电（常响） */
            sos_stop();                 /* 先停 SOS 状态机，避免它改写电平 */
            BEEP_ON();
            uart_send_str("BEEP DIRECT ON\r\n");
            break;

        case '8':                       /* 硬件测试结束：蜂鸣器断电 */
            sos_stop();
            uart_send_str("BEEP DIRECT OFF\r\n");
            break;

        case '\r':
        case '\n':
        case ' ':
            break;

        default:
            uart_send_str("ERR: 1~4,0\r\n");
            break;
    }
}

/* ==================== 中断服务函数 ==================== */
/* PA0：K1 = 蜂鸣器 SOS 开/关 */
void EXTI0_IRQHandler(void)
{
    uint32_t now;

    if ((EXTI->PR & EXTI_LINE_0) == 0U)
    {
        return;
    }

    EXTI->PR = EXTI_LINE_0;

    now = ms_ticks;
    if ((now - key1_last_ms) >= KEY_DEBOUNCE_MS)
    {
        if (KEY1_DOWN() != 0U)
        {
            key1_last_ms = now;
            key1_event   = 1U;
        }
    }
}

/* EXTI10~15 共用向量，只处理 PC13：K2 = 七彩灯 开/关 */
void EXTI15_10_IRQHandler(void)
{
    uint32_t now;

    if ((EXTI->PR & EXTI_LINE_13) == 0U)
    {
        return;
    }

    EXTI->PR = EXTI_LINE_13;

    now = ms_ticks;
    if ((now - key2_last_ms) >= KEY_DEBOUNCE_MS)
    {
        if (KEY2_DOWN() != 0U)
        {
            key2_last_ms = now;
            key2_event   = 1U;
        }
    }
}

/* 串口接收：每来一个字节就塞进环形缓冲 */
void USART1_IRQHandler(void)
{
    uint8_t ch;
    uint8_t next;

    /* 先处理溢出，读 DR 即可清 ORE */
    if (USART_GetFlagStatus(UART, USART_FLAG_ORE) != RESET)
    {
        (void)USART_ReceiveData(UART);
        return;
    }

    if (USART_GetITStatus(UART, USART_IT_RXNE) != RESET)
    {
        ch   = (uint8_t)USART_ReceiveData(UART);
        next = (uint8_t)((rx_head + 1U) % RX_BUF_SIZE);

        if (next != rx_tail)
        {
            rx_buf[rx_head] = ch;
            rx_head = next;
        }
    }
}

/* SysTick 1ms 系统节拍：SOS 每 10ms 一段，彩灯每 20ms 一步 */
void SysTick_Handler(void)
{
    static uint8_t tick10 = 0U;
    static uint8_t tick20 = 0U;

    ms_ticks++;

    tick10++;
    if (tick10 >= SOS_TICK_MS)
    {
        tick10 = 0U;
        sos_tick();
    }

    tick20++;
    if (tick20 >= HUE_TICK_MS)
    {
        tick20 = 0U;
        rgb_hue_tick();
    }
}

/* ==================== 主函数 ==================== */
int main(void)
{
    uint8_t uch;

    rgb_init();            /* 上电默认灯灭 */
    beep_init();           /* 上电默认不响 */
    uart_init();           /* USART1 115200 */
    DHT11_Init();          /* PE6 单总线温湿度传感器 */
    systick_init();        /* 精准 1ms 系统时钟 */
    key_init();            /* PA0 / PC13 上升沿中断 */

    key1_last_ms = ms_ticks - KEY_DEBOUNCE_MS;
    key2_last_ms = ms_ticks - KEY_DEBOUNCE_MS;

    uart_send_str("\r\n=== STM32F103 SysTick + USART1 control ===\r\n");
    uart_send_str("1=LED ON  2=LED OFF  3=BEEP ON  4=BEEP OFF  0=ALL OFF\r\n");
    uart_send_str("5=DHT11 read  6=DHT11 auto ON/OFF\r\n");
    uart_send_str("Ready.\r\n");

    while (1)
    {
        /* ---- 上位机串口指令：收到立即回显并执行 ---- */
        while (uart_read_char(&uch) != 0U)
        {
            uart_handle_cmd((char)uch);
        }

        /* ---- DHT11：每 2 秒自动打印一次温湿度 ----
           读取约 4ms，期间 SysTick 节拍事后补偿、PWM 由硬件运行，
           蜂鸣器 SOS 与七彩灯均不受影响 */
        if (dht11_auto != 0U)
        {
            if ((ms_ticks - last_dht11_ms) >= DHT11_PERIOD_MS)
            {
                last_dht11_ms = ms_ticks;
                dht11_report();
            }
        }

        /* ---- K1：蜂鸣器 SOS 开/关 ---- */
        if (key1_event != 0U)
        {
            key1_event = 0U;

            if (sos_on == 0U)
            {
                beep_sos_on();
                uart_send_str("BEEP:ON\r\n");
            }
            else
            {
                beep_sos_off();
                uart_send_str("BEEP:OFF\r\n");
            }
        }

        /* ---- K2：七彩灯 开/关 ---- */
        if (key2_event != 0U)
        {
            key2_event = 0U;

            if (rgb_on == 0U)
            {
                led_on();
                uart_send_str("LED:ON\r\n");
            }
            else
            {
                led_off();
                uart_send_str("LED:OFF\r\n");
            }
        }

        /* 时序推进全部在 SysTick 中断里完成，主循环没有任何软件延时 */
    }
}
