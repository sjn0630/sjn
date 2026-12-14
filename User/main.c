/**
  ******************************************************************************
  * @file    main.c
  * @brief   串口（USART1）+ 按键 控制蜂鸣器 SOS 与七彩灯
  *          （野火 STM32F103 指南者 / STM32F103VET6）
  *
  * 硬件连接（依据《野火_指南者原理图_2020-05-06.pdf》）：
  *   串口 USART1：PA9 = TX，PA10 = RX，经板载 CH340 接到电脑（COM3），115200 8N1
  *   蜂鸣器：PA8 -> R19(1K) -> Q4(NPN) 基极；PA8 高电平响（有源蜂鸣器）
  *   按键：KEY1 = PA0，KEY2 = PC13；外部 4.7K 下拉，按下为高电平
  *
  *   RGB 彩灯（共阳极，阳极接 3V3，引脚输出低电平点亮）
  *       红 R -> PB5（TIM3_CH2，必须开启 TIM3 部分重映射，否则红灯不受控）
  *       绿 G -> PB0（TIM3_CH3）
  *       蓝 B -> PB1（TIM3_CH4）
  *
  * 串口指令（单个字符，回车/换行自动忽略）：
  *   回响：收到任意字符都会把这个字符原样送回（char 型），方便串口助手观察
  *   1 -> 蜂鸣器 SOS：发一次完整三短三长三短，再发一次立即停止
  *   2 -> 七彩灯：开 / 关
  *   h 或 ? -> 打印指令表
  *
  * 中断资源：
  *   USART1_IRQn     ：收到一个字节就存入环形缓冲
  *   EXTI0_IRQn      ：K1（PA0）上升沿
  *   EXTI15_10_IRQn  ：K2（PC13）上升沿
  *   SysTick_IRQn    ：1ms 时基，每 10ms 推进一次 SOS 时序
  ******************************************************************************
  */

#include "stm32f10x.h"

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
#define UART_ECHO_ENABLE 1U       /* 1-开启串口回响(echo)，0-关闭 */
#define UART_ERR_HINT   0U        /* 1-未知字符额外回 ERR，0-只回响不打扰 */
#define UART_CMD_ENABLE  0U       /* 1-启用 1/2/h 指令；0-纯回显，收到什么回什么 */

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
#define HUE_STEP        20U      /* 色相步进 */
#define HUE_PERIOD_MS   20U      /* 20ms 更新一次色相，一圈约 6 秒 */

#define KEY_DEBOUNCE_MS 50U      /* 两次有效按下之间至少间隔 50ms */
#define TICK_MS         1U       /* SysTick 1ms 中断 */
#define SOS_TICK_MS     10U      /* SOS 每 10ms 推进一段 */

/* EXTI 线掩码，直接操作寄存器，避免依赖 stm32f10x_exti.c */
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
    1U, 0U,  1U, 0U,  1U, 0U,      /* S 点、点、点，最后为字母间隔 */
    1U, 0U,  1U, 0U,  1U, 0U,      /* O 划、划、划，最后为字母间隔 */
    1U, 0U,  1U, 0U,  1U, 0U       /* S 点、点、点，最后为单词间隔 */
};

static const uint16_t sos_time[SOS_SEGMENTS] =
{
    DOT_MS, GAP_MS,  DOT_MS, GAP_MS,  DOT_MS, LETTER_GAP_MS,
    DASH_MS, GAP_MS, DASH_MS, GAP_MS, DASH_MS, LETTER_GAP_MS,
    DOT_MS, GAP_MS,  DOT_MS, GAP_MS,  DOT_MS, WORD_GAP_MS
};

/* ==================== 全局状态 ==================== */
static volatile uint32_t ms_ticks = 0U;      /* SysTick 毫秒计数 */

static volatile uint8_t  key1_event = 0U;    /* 中断置位、主循环清除 */
static volatile uint8_t  key2_event = 0U;
static uint32_t key1_last_ms = 0U;
static uint32_t key2_last_ms = 0U;

static volatile uint8_t  sos_on      = 0U;   /* 1-用户请求 SOS */
static volatile uint8_t  sos_playing = 0U;   /* 1-当前有鸣叫序列在走 */
static volatile uint16_t sos_index   = 0U;
static volatile uint16_t sos_remain  = 0U;

static volatile uint8_t  rx_buf[RX_BUF_SIZE];/* 串口接收环形缓冲 */
static volatile uint8_t  rx_head = 0U;
static volatile uint8_t  rx_tail = 0U;

static uint8_t  rgb_on      = 0U;            /* 七彩灯开关 */
static uint16_t hue         = 0U;            /* 当前色相 */
static uint32_t last_hue_ms = 0U;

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

    /* 外部 4.7K 下拉 + 内部下拉，双重保证松开时为低电平 */
    GPIO_InitStructure.GPIO_Pin  = KEY1_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPD;
    GPIO_Init(KEY1_PORT, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin  = KEY2_PIN;
    GPIO_Init(KEY2_PORT, &GPIO_InitStructure);

    /* PA0 接到 EXTI0，PC13 接到 EXTI13 */
    GPIO_EXTILineConfig(GPIO_PortSourceGPIOA, GPIO_PinSource0);
    GPIO_EXTILineConfig(GPIO_PortSourceGPIOC, GPIO_PinSource13);

    /* 按键按下是由低变高，只开上升沿触发 */
    EXTI->IMR  |= (EXTI_LINE_0 | EXTI_LINE_13);
    EXTI->RTSR |= (EXTI_LINE_0 | EXTI_LINE_13);
    EXTI->FTSR &= ~(EXTI_LINE_0 | EXTI_LINE_13);

    EXTI->PR = (EXTI_LINE_0 | EXTI_LINE_13);

    NVIC_SetPriority(EXTI0_IRQn, 1U);
    NVIC_EnableIRQ(EXTI0_IRQn);
    NVIC_SetPriority(EXTI15_10_IRQn, 1U);
    NVIC_EnableIRQ(EXTI15_10_IRQn);
}

/* ==================== SysTick 1ms 时基 ==================== */
static void systick_init(void)
{
    (void)SysTick_Config(SystemCoreClock / 1000U);
    NVIC_SetPriority(SysTick_IRQn, 3U);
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
        case 0U:  r = DUTY_FULL; g = up;        b = 0U;        break;   /* 红 -> 黄 */
        case 1U:  r = down;      g = DUTY_FULL; b = 0U;        break;   /* 黄 -> 绿 */
        case 2U:  r = 0U;        g = DUTY_FULL; b = up;        break;   /* 绿 -> 青 */
        case 3U:  r = 0U;        g = down;      b = DUTY_FULL; break;   /* 青 -> 蓝 */
        case 4U:  r = up;        g = 0U;        b = DUTY_FULL; break;   /* 蓝 -> 紫 */
        default:  r = DUTY_FULL; g = 0U;        b = down;      break;   /* 紫 -> 红 */
    }

    TIM_SetCompare2(RGB_TIM, r);
    TIM_SetCompare3(RGB_TIM, g);
    TIM_SetCompare4(RGB_TIM, b);
}

/* 熄灯：三路占空比清零，并把引脚强制输出高电平 */
static void rgb_off(void)
{
    TIM_SetCompare2(RGB_TIM, 0U);
    TIM_SetCompare3(RGB_TIM, 0U);
    TIM_SetCompare4(RGB_TIM, 0U);

    rgb_pins_off();
}

/* 开灯：引脚交给 TIM3，立即刷一次当前色相 */
static void rgb_lamp_on(void)
{
    rgb_pins_af();
    rgb_show(hue);

    hue += HUE_STEP;
    if (hue >= HUE_MAX)
    {
        hue = 0U;
    }
    last_hue_ms = ms_ticks;
}

/* ==================== SOS 状态机 ==================== */
static void sos_restart(void)
{
    /* 先清 playing，配置完再置 1，避免 SysTick 在配置中途推进状态 */
    sos_playing = 0U;
    sos_index   = 0U;
    sos_remain  = sos_time[0];

    if (sos_level[0] != 0U)
    {
        BEEP_ON();
    }
    else
    {
        BEEP_OFF();
    }

    sos_playing = 1U;
}

static void sos_stop(void)
{
    sos_playing = 0U;
    sos_index   = 0U;
    sos_remain  = 0U;

    BEEP_OFF();
}

/* 每 10ms 由 SysTick 中断调用一次 */
static void sos_tick(void)
{
    if (sos_playing == 0U)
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
        sos_index = 0U;
        sos_on    = 0U;
        sos_stop();
        return;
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

/* ==================== 业务动作（按键与串口共用） ==================== */
static uint8_t sos_toggle(void)
{
    sos_on = (uint8_t)(sos_on ^ 1U);

    if (sos_on != 0U)
    {
        sos_restart();
    }
    else
    {
        sos_stop();
    }

    return sos_on;
}

static uint8_t rgb_toggle(void)
{
    rgb_on = (uint8_t)(rgb_on ^ 1U);

    if (rgb_on != 0U)
    {
        rgb_lamp_on();
    }
    else
    {
        rgb_off();
    }

    return rgb_on;
}

/* ==================== 串口回响 echo ==================== */
/* 把收到的字符原样送回，形参与内容都是 char 型 */
static void uart_echo_char(char c)
{
    uart_send_char((uint8_t)c);
}

#if (UART_CMD_ENABLE != 0U)
/* 一行最多缓存这么多字符；空闲 CMD_IDLE_MS 毫秒后判定这一行 */
#define CMD_LINE_SIZE   16U
#define CMD_IDLE_MS     30U

static char     cmd_line[CMD_LINE_SIZE];
static uint8_t  cmd_len     = 0U;
static uint32_t cmd_last_ms = 0U;

/* 判定已缓存的一行：整行恰好是 1 / 2 / h / ? 才算指令，其它当普通文本 */
static void uart_exec_line(void)
{
    uint8_t i;

    if (cmd_len == 0U)
    {
        return;
    }

    cmd_line[cmd_len] = '\0';

    /* 去掉行尾空格 */
    i = cmd_len;
    while ((i > 0U) && (cmd_line[i - 1U] == ' '))
    {
        i--;
        cmd_line[i] = '\0';
    }
    cmd_len = 0U;

    if (cmd_line[1] != '\0')          /* 超过一个字符：普通文本，只回响不响应 */
    {
        return;
    }

    switch (cmd_line[0])
    {
        case '1':
            if (sos_toggle() != 0U)
            {
                uart_send_str("SOS:ON\r\n");
            }
            else
            {
                uart_send_str("SOS:OFF\r\n");
            }
            break;

        case '2':
            if (rgb_toggle() != 0U)
            {
                uart_send_str("LED:ON\r\n");
            }
            else
            {
                uart_send_str("LED:OFF\r\n");
            }
            break;

        case 'h':
        case 'H':
        case '?':
            uart_send_str("CMD: 1=SOS  2=LED  h=help\r\n");
            break;

        default:
#if (UART_ERR_HINT != 0U)
            uart_send_str("ERR: unknown cmd, h for help\r\n");
#endif
            break;
    }
}
#endif

/* ==================== 一帧只回显最后一个字符 ==================== */
/* 一帧 = 一次连续发来的若干个字节；空闲 FRAME_GAP_MS 毫秒或收到回车换行即算一帧结束 */
#define FRAME_GAP_MS    30U

#if (UART_ECHO_ENABLE != 0U)
static char     echo_ch      = 0;        /* 本帧最后一个字符 */
static uint8_t  echo_pending = 0U;       /* 1-有字符等着回显 */
static uint32_t echo_last_ms = 0U;       /* 最后一个字符到达的时刻 */
#endif

/* 把本帧保留的那个字符回显出去（char 进、char 出） */
static void uart_flush_echo(void)
{
#if (UART_ECHO_ENABLE != 0U)
    if (echo_pending == 0U)
    {
        return;
    }

    echo_pending = 0U;
    uart_echo_char(echo_ch);
#endif
}

/* 主循环轮询：这一帧安静够久了，就把最后一个字符回显 */
static void uart_echo_poll(void)
{
#if (UART_ECHO_ENABLE != 0U)
    if ((echo_pending != 0U) && ((ms_ticks - echo_last_ms) >= FRAME_GAP_MS))
    {
        uart_flush_echo();
    }
#endif
}

/* 收到一个字符：只记住它，等这一帧结束再回显 —— 发 123 回 3，发 234 回 4 */
static void uart_handle_cmd(char ch)
{
    if ((ch == '\r') || (ch == '\n'))
    {
        uart_flush_echo();            /* 回车/换行：这一帧到此为止，立即回显 */
        return;
    }

#if (UART_ECHO_ENABLE != 0U)
    echo_ch      = ch;                /* 后面的字符覆盖前面的，只留最后一个 */
    echo_pending = 1U;
    echo_last_ms = ms_ticks;
#endif

#if (UART_CMD_ENABLE != 0U)
    if (cmd_len < (CMD_LINE_SIZE - 1U))
    {
        cmd_line[cmd_len] = ch;
        cmd_len++;
        cmd_last_ms = ms_ticks;
    }
    else
    {
        cmd_len = 0U;                 /* 一行太长，整行丢弃 */
    }
#endif
}
/* ==================== 中断服务函数 ==================== */
/* PA0：K1 */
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

/* EXTI10~15 共用向量，只处理 PC13：K2 */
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

/* 1ms 时基，每 10ms 推进一次 SOS */
void SysTick_Handler(void)
{
    static uint8_t tick10 = 0U;

    ms_ticks++;

    tick10++;
    if (tick10 >= (SOS_TICK_MS / TICK_MS))
    {
        tick10 = 0U;
        sos_tick();
    }
}

/* ==================== 主函数 ==================== */
int main(void)
{
    uint8_t uch;

    rgb_init();            /* 上电默认熄灭 */
    beep_init();           /* 上电默认不响 */
    uart_init();           /* USART1 115200 */
    systick_init();        /* 1ms 时基 */
    key_init();            /* PA0 / PC13 上升沿中断 */

    /* 允许上电后立刻按键，不被 50ms 消抖挡住 */
    key1_last_ms = ms_ticks - KEY_DEBOUNCE_MS;
    key2_last_ms = ms_ticks - KEY_DEBOUNCE_MS;

    uart_send_str("\r\n=== STM32F103 USART1 RXNE interrupt echo ===\r\n");
    uart_send_str("Baud 115200 8-N-1. Type a char, MCU echoes it.\r\n");
    uart_send_str("Ready.\r\n");

    while (1)
    {
        /* ---- 串口指令 ---- */
        while (uart_read_char(&uch) != 0U)
        {
            uart_handle_cmd((char)uch);     /* 以 char 型交给回响和命令解析 */
        }

        uart_echo_poll();                   /* 一帧结束就把最后一个字符回显 */

#if (UART_CMD_ENABLE != 0U)
        /* 一段时间没有新字符，就把缓存的一行当命令判定 */
        if ((cmd_len != 0U) && ((ms_ticks - cmd_last_ms) >= CMD_IDLE_MS))
        {
            uart_exec_line();
        }
#endif

        /* ---- K1：SOS ---- */
        if (key1_event != 0U)
        {
            key1_event = 0U;

            if (sos_toggle() != 0U)
            {
                uart_send_str("SOS:ON\r\n");
            }
            else
            {
                uart_send_str("SOS:OFF\r\n");
            }
        }

        /* ---- K2：七彩灯开关 ---- */
        if (key2_event != 0U)
        {
            key2_event = 0U;

            if (rgb_toggle() != 0U)
            {
                uart_send_str("LED:ON\r\n");
            }
            else
            {
                uart_send_str("LED:OFF\r\n");
            }
        }

        /* ---- 七彩渐变：每 20ms 换一次色相 ---- */
        if (rgb_on != 0U)
        {
            if ((ms_ticks - last_hue_ms) >= HUE_PERIOD_MS)
            {
                last_hue_ms = ms_ticks;

                rgb_show(hue);
                hue += HUE_STEP;
                if (hue >= HUE_MAX)
                {
                    hue = 0U;
                }
            }
        }
    }
}
