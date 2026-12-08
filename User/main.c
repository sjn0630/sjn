/**
  ******************************************************************************
  * @file    main.c
  * @brief   蜂鸣器按 SOS 摩尔斯电码鸣叫 —— 野火 F103 指南者（STM32F103VET6）
  *
  * 硬件（《野火_指南者原理图》第 3 页）：
  *   PA8 --[R19 1K]--> Q4(NPN) 基极；
  *   Q4 发射极 --> GND，Q4 集电极 --> 蜂鸣器 BEEP1 的 2 脚，BEEP1 的 1 脚 --> 3V3；
  *   D6(IN4148) 跨接蜂鸣器两端，做续流保护。
  *   => PA8 高电平 -> 三极管导通 -> 蜂鸣器响；PA8 低电平 -> 停。
  *
  * 两种驱动方式，由下面的 BEEP_USE_PWM 选择：
  *   0：有源蜂鸣器，PA8 直接输出高低电平（板载默认，建议先用这个）
  *   1：无源蜂鸣器，PA8 复用为 TIM1_CH1，输出约 2.7kHz 方波
  *
  * SOS 时序（1 个时间单位 = 200ms）：
  *   点      ：响 1 单位 + 停 1 单位
  *   划      ：响 3 单位 + 停 1 单位
  *   字母间隔：停 3 单位（符号已含 1 单位，再补 2 单位）
  *   单词间隔：停 7 单位（再补 6 单位）
  *   S = ...    O = ---    S = ...
  ******************************************************************************
  */

#include "stm32f10x.h"

/* ======================= 驱动方式选择 ======================= */
/* 0：有源蜂鸣器（给电平就响）—— 板载默认
 * 1：无源蜂鸣器（需要方波）  —— 记得把 Libraries/FWlib/src/stm32f10x_tim.c 加入工程
 */
#define BEEP_USE_PWM    0

/* ======================= 引脚与时钟 ========================= */
#define BEEP_PORT       GPIOA
#define BEEP_PIN        GPIO_Pin_8
#define BEEP_GPIO_CLK   RCC_APB2Periph_GPIOA
#define BEEP_TIM_CLK    RCC_APB2Periph_TIM1

/* 摩尔斯基本时间单位：改大整体变慢，改小整体变快 */
#define MORSE_UNIT_MS   200U

/* ======================= 开关宏 ============================= */
#if (BEEP_USE_PWM == 0)

#define BEEP_ON()       GPIO_SetBits(BEEP_PORT, BEEP_PIN)
#define BEEP_OFF()      GPIO_ResetBits(BEEP_PORT, BEEP_PIN)

#else

/* 72MHz / 72 = 1MHz 计数；1MHz / 370 ≈ 2.7kHz；比较值 185 -> 50% 占空比 */
#define BEEP_PWM_PSC    72U
#define BEEP_PWM_ARR    370U
#define BEEP_PWM_CCR    185U

#define BEEP_ON()   do { TIM_Cmd(TIM1, ENABLE);  TIM_CtrlPWMOutputs(TIM1, ENABLE);  } while (0)
#define BEEP_OFF()  do { TIM_Cmd(TIM1, DISABLE); TIM_CtrlPWMOutputs(TIM1, DISABLE); } while (0)

#endif

/* ---------------------------------------------------------------- */
/* SysTick 轮询延时（不开中断，不占用中断资源）                       */
/* ---------------------------------------------------------------- */
static void delay_ms(uint32_t ms)
{
    SysTick->LOAD = SystemCoreClock / 1000U - 1U;   /* 计满 1ms */
    SysTick->VAL  = 0U;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;

    while (ms--)
    {
        while ((SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) == 0U)
        {
            /* 等待 1ms 计数到 0 */
        }
    }

    SysTick->CTRL = 0U;
}

/* ---------------------------------------------------------------- */
/* 初始化：上电默认不响                                              */
/* ---------------------------------------------------------------- */
#if (BEEP_USE_PWM == 0)

/* 有源蜂鸣器：PA8 普通推挽输出 */
static void beep_init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(BEEP_GPIO_CLK, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = BEEP_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(BEEP_PORT, &GPIO_InitStructure);

    BEEP_OFF();
}

#else

/* 无源蜂鸣器：PA8 复用为 TIM1_CH1，PWM 输出方波 */
static void beep_init(void)
{
    GPIO_InitTypeDef        GPIO_InitStructure;
    TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;
    TIM_OCInitTypeDef       TIM_OCInitStructure;

    RCC_APB2PeriphClockCmd(BEEP_GPIO_CLK | BEEP_TIM_CLK, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = BEEP_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(BEEP_PORT, &GPIO_InitStructure);

    TIM_TimeBaseStructure.TIM_Prescaler     = BEEP_PWM_PSC - 1U;
    TIM_TimeBaseStructure.TIM_Period        = BEEP_PWM_ARR - 1U;
    TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;
    TIM_TimeBaseStructure.TIM_CounterMode   = TIM_CounterMode_Up;
    TIM_TimeBaseInit(TIM1, &TIM_TimeBaseStructure);

    TIM_OCInitStructure.TIM_OCMode      = TIM_OCMode_PWM1;
    TIM_OCInitStructure.TIM_OutputState = TIM_OutputState_Enable;
    TIM_OCInitStructure.TIM_Pulse       = BEEP_PWM_CCR;
    TIM_OCInitStructure.TIM_OCPolarity  = TIM_OCPolarity_High;
    TIM_OC1Init(TIM1, &TIM_OCInitStructure);

    TIM_OC1PreloadConfig(TIM1, TIM_OCPreload_Enable);
    TIM_ARRPreloadConfig(TIM1, ENABLE);

    BEEP_OFF();
}

#endif

/* ---------------------------------------------------------------- */
/* 摩尔斯码基本元素                                                  */
/* ---------------------------------------------------------------- */
static void beep_for(uint32_t ms)
{
    BEEP_ON();
    delay_ms(ms);
    BEEP_OFF();
}

/* 点：响 1 单位 + 停 1 单位 */
static void morse_dot(void)
{
    beep_for(MORSE_UNIT_MS);
    delay_ms(MORSE_UNIT_MS);
}

/* 划：响 3 单位 + 停 1 单位 */
static void morse_dash(void)
{
    beep_for(3U * MORSE_UNIT_MS);
    delay_ms(MORSE_UNIT_MS);
}

/* 字母间隔补 2 单位（加上符号后的 1 单位，共 3 单位） */
static void morse_letter_gap(void)
{
    delay_ms(2U * MORSE_UNIT_MS);
}

/* 单词间隔补 6 单位（加上符号后的 1 单位，共 7 单位） */
static void morse_word_gap(void)
{
    delay_ms(6U * MORSE_UNIT_MS);
}

/* ---------------------------------------------------------------- */
/* 完整一遍 SOS：三点、三划、三点                                     */
/* ---------------------------------------------------------------- */
static void beep_sos(void)
{
    /* S：... */
    morse_dot();
    morse_dot();
    morse_dot();
    morse_letter_gap();

    /* O：--- */
    morse_dash();
    morse_dash();
    morse_dash();
    morse_letter_gap();

    /* S：... */
    morse_dot();
    morse_dot();
    morse_dot();
    morse_word_gap();
}

int main(void)
{
    beep_init();

    while (1)
    {
        beep_sos();
    }
}
