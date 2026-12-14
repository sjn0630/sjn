/**
  ******************************************************************************
  * @file    main.c
  * @brief   K1/K2 外部中断控制：K1 触发 SOS 蜂鸣，K2 开关七彩灯
  *          （野火 STM32F103 指南者 / STM32F103VET6）
  *
  * 硬件连接（依据《野火_指南者原理图_2020-05-06.pdf》）：
  *   KEY1 -> PA0 ：4.7K 下拉到 GND，按键另一端接 3V3，按下为高电平
  *   KEY2 -> PC13：4.7K 下拉到 GND，按键另一端接 3V3，按下为高电平
  *
  *   RGB 彩灯（共阳极，阳极接 3V3，引脚输出低电平点亮）
  *       红 R -> PB5（TIM3_CH2，必须开启 TIM3 部分重映射，否则红灯不受控）
  *       绿 G -> PB0（TIM3_CH3）
  *       蓝 B -> PB1（TIM3_CH4）
  *
  *   蜂鸣器：PA8 -> R19(1K) -> Q4(NPN) 基极
  *           PA8 输出高电平 -> 三极管导通 -> 蜂鸣器响
  *
  * 控制方式：
  *   K1 接 EXTI0（PA0，上升沿中断）
  *   K2 接 EXTI13（PC13，上升沿中断）
  *   SysTick 1ms 中断提供系统时基，每 10ms 推进一次 SOS 时序
  *   中断只负责“记下按键事件”，具体开关动作在主循环里完成，避免在中断里
  *   做耗时的 GPIO 重配置
  *
  * 功能：
  *   K1 按一下 -> 蜂鸣器发出一次完整 SOS（三短、三长、三短）；播放中再按一下 -> 立即停止
  *   K2 按一下 -> 七彩灯亮并渐变；再按一下 -> 熄灭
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
/* SysTick 维护的毫秒计数 */
static volatile uint32_t ms_ticks = 0U;

/* 外部中断置位、主循环清除的按键事件 */
static volatile uint8_t key1_event = 0U;
static volatile uint8_t key2_event = 0U;

/* 每个按键上一次被接受的时间，用于中断里做 50ms 消抖 */
static uint32_t key1_last_ms = 0U;
static uint32_t key2_last_ms = 0U;

/* SOS 状态机（SysTick 中断和主循环都会访问，加 volatile） */
static volatile uint8_t  sos_on      = 0U;   /* 1-用户请求 SOS */
static volatile uint8_t  sos_playing = 0U;   /* 1-当前有鸣叫序列在走 */
static volatile uint16_t sos_index   = 0U;   /* 当前段序号 */
static volatile uint16_t sos_remain  = 0U;   /* 当前段剩余时间（ms） */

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

    /* 按键按下是由低变高，因此只开上升沿触发 */
    EXTI->IMR  |= (EXTI_LINE_0 | EXTI_LINE_13);
    EXTI->RTSR |= (EXTI_LINE_0 | EXTI_LINE_13);
    EXTI->FTSR &= ~(EXTI_LINE_0 | EXTI_LINE_13);

    /* 清除可能残留的挂起标志 */
    EXTI->PR = (EXTI_LINE_0 | EXTI_LINE_13);

    /* EXTI 优先级高于 SysTick，保证按键能被及时响应 */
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
/* 三路引脚切到定时器复用输出 */
static void rgb_pins_af(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    GPIO_InitStructure.GPIO_Pin   = RGB_PINS;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(RGB_PORT, &GPIO_InitStructure);
}

/* 三路引脚切到普通输出并输出高电平：共阳彩灯关断 */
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

    /* PB5 作为 TIM3_CH2 必须部分重映射：
     *   TIM3_CH1 -> PB4，TIM3_CH2 -> PB5，TIM3_CH3 -> PB0，TIM3_CH4 -> PB1
     * 不做这一步，PB5 不受 TIM3 控制，红灯会一直亮。
     */
    GPIO_PinRemapConfig(GPIO_PartialRemap_TIM3, ENABLE);

    /* 先把引脚输出高，保证上电瞬间彩灯是灭的 */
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
static void rgb_show(uint16_t hue)
{
    uint16_t sector = hue / 1000U;
    uint16_t frac   = hue % 1000U;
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

/* 每 10ms 由 SysTick 中断调用一次，按时间推进 SOS 各段 */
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

    /* 当前段结束，进入下一段；整轮结束后停止（只发一遍） */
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

/* ==================== 外部中断服务函数 ==================== */
/* PA0：K1 */
void EXTI0_IRQHandler(void)
{
    uint32_t now;

    if ((EXTI->PR & EXTI_LINE_0) == 0U)
    {
        return;
    }

    EXTI->PR = EXTI_LINE_0;          /* 写 1 清除挂起位 */

    now = ms_ticks;
    if ((now - key1_last_ms) >= KEY_DEBOUNCE_MS)
    {
        if (KEY1_DOWN() != 0U)       /* 确认按下时仍为高电平 */
        {
            key1_last_ms = now;
            key1_event   = 1U;
        }
    }
}

/* EXTI10~15 共用向量，这里只处理 PC13：K2 */
void EXTI15_10_IRQHandler(void)
{
    uint32_t now;

    if ((EXTI->PR & EXTI_LINE_13) == 0U)
    {
        return;
    }

    EXTI->PR = EXTI_LINE_13;         /* 写 1 清除挂起位 */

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

/* ==================== SysTick 中断 ==================== */
void SysTick_Handler(void)
{
    static uint8_t tick10 = 0U;

    ms_ticks++;

    tick10++;
    if (tick10 >= (SOS_TICK_MS / TICK_MS))
    {
        tick10 = 0U;
        sos_tick();                  /* 每 10ms 推进一次 SOS */
    }
}

/* ==================== 主函数 ==================== */
int main(void)
{
    uint8_t  rgb_on       = 0U;      /* 七彩灯开关标志：0-灭，1-亮 */
    uint16_t hue          = 0U;      /* 当前色相 */
    uint32_t last_hue_ms  = 0U;      /* 上一次色相更新时间 */

    rgb_init();                      /* 上电默认熄灭 */
    beep_init();                     /* 上电默认不响 */
    systick_init();                  /* 启动 1ms 系统时基 */
    key_init();                      /* 配置 PA0/PC13 上升沿中断 */

    /* 允许上电后立刻按 K1/K2（否则前 50ms 内会被消抖逻辑忽略） */
    key1_last_ms = ms_ticks - KEY_DEBOUNCE_MS;
    key2_last_ms = ms_ticks - KEY_DEBOUNCE_MS;

    while (1)
    {
        /* ---- K1：按一下开始 SOS，播放中再按一下停止 ---- */
        if (key1_event != 0U)
        {
            key1_event = 0U;
            sos_on = (uint8_t)(sos_on ^ 1U);

            if (sos_on != 0U)
            {
                sos_restart();
            }
            else
            {
                sos_stop();
            }
        }

        /* ---- K2：按一下亮，再按一下灭 ---- */
        if (key2_event != 0U)
        {
            key2_event = 0U;
            rgb_on = (uint8_t)(rgb_on ^ 1U);

            if (rgb_on != 0U)
            {
                rgb_pins_af();           /* 引脚交给 TIM3 的 CH2/CH3/CH4 */
                rgb_show(hue);           /* 立即亮起当前颜色 */
                hue += HUE_STEP;
                if (hue >= HUE_MAX)
                {
                    hue = 0U;
                }
                last_hue_ms = ms_ticks;
            }
            else
            {
                rgb_off();               /* 占空比清零并强制引脚为高 */
            }
        }

        /* ---- 七彩渐变：每 20ms 更新一次色相 ---- */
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
