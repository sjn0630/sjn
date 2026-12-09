/**
  ******************************************************************************
  * @file    main.c
  * @brief   蜂鸣器 + RGB 七彩灯（野火 STM32F103 指南者 / STM32F103VET6）
  *
  * 硬件（见《野火_指南者原理图》2020-05-06 第 2、3 页）：
  *   RGB 灯 D3/D4/D5 为共阳极，公共阳极接 3V3，三路阴极经限流电阻接 MCU：
  *       红 R -> PB5（TIM3_CH2，串 470R）
  *       绿 G -> PB0（TIM3_CH3，串 330R）
  *       蓝 B -> PB1（TIM3_CH4，串 100R）
  *     引脚输出低电平灯才亮，所以 PWM 极性用 TIM_OCPolarity_Low
  *
  *   蜂鸣器：PA8 -> R19(1K) -> Q4(NPN) 基极；
  *           BEEP1 的 1 脚接 3V3，2 脚接 Q4 集电极；D6 为续流二极管
  *           PA8 输出高电平 -> 三极管导通 -> 蜂鸣器响
  *
  * 现象：
  *   灯按色环连续渐变：红→黄→绿→青→蓝→紫→红，一圈约 6 秒；
  *   每进入一种主色，蜂鸣器“嘀”一声（60ms）。
  ******************************************************************************
  */

#include "stm32f10x.h"

/* ===================== 硬件引脚定义 ===================== */
#define RGB_PORT_RCC    RCC_APB2Periph_GPIOB
#define RGB_R_PIN       GPIO_Pin_5      /* 红：PB5  TIM3_CH2 */
#define RGB_G_PIN       GPIO_Pin_0      /* 绿：PB0  TIM3_CH3 */
#define RGB_B_PIN       GPIO_Pin_1      /* 蓝：PB1  TIM3_CH4 */

#define BEEP_PORT       GPIOA
#define BEEP_PIN        GPIO_Pin_8
#define BEEP_PORT_RCC   RCC_APB2Periph_GPIOA

/* 蜂鸣器为 NPN 三极管驱动：高电平响 */
#define BEEP_ON()       GPIO_SetBits(BEEP_PORT, BEEP_PIN)
#define BEEP_OFF()      GPIO_ResetBits(BEEP_PORT, BEEP_PIN)

/* ===================== PWM 参数 ===================== */
/* TIM3 时钟 72MHz：72MHz / 72 = 1MHz 计数，1000 级占空比 -> 1kHz PWM */
#define PWM_PSC         72U
#define PWM_ARR         1000U
#define DUTY_FULL       1000U

/* 色环：0~5999，6 个扇区，每扇区 1000 */
#define HUE_MAX         6000U
#define HUE_STEP        20U

/* ---------------------------------------------------------------- */
/* 毫秒延时（SysTick 轮询，不占中断）                                */
/* ---------------------------------------------------------------- */
static void delay_ms(uint32_t ms)
{
    SysTick->LOAD = SystemCoreClock / 1000U - 1U;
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
/* RGB 灯初始化：PB5/PB0/PB1 复用推挽，TIM3 三通道 PWM                */
/* ---------------------------------------------------------------- */
static void rgb_init(void)
{
    GPIO_InitTypeDef        GPIO_InitStructure;
    TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;
    TIM_OCInitTypeDef       TIM_OCInitStructure;

    RCC_APB2PeriphClockCmd(RGB_PORT_RCC, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = RGB_R_PIN | RGB_G_PIN | RGB_B_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &GPIO_InitStructure);

    TIM_TimeBaseStructure.TIM_Prescaler     = PWM_PSC - 1U;
    TIM_TimeBaseStructure.TIM_Period        = PWM_ARR - 1U;
    TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;
    TIM_TimeBaseStructure.TIM_CounterMode   = TIM_CounterMode_Up;
    TIM_TimeBaseInit(TIM3, &TIM_TimeBaseStructure);

    TIM_OCInitStructure.TIM_OCMode      = TIM_OCMode_PWM1;
    TIM_OCInitStructure.TIM_OutputState = TIM_OutputState_Enable;
    TIM_OCInitStructure.TIM_Pulse       = 0U;
    TIM_OCInitStructure.TIM_OCPolarity  = TIM_OCPolarity_Low;   /* 共阳极：低电平亮 */

    TIM_OC2Init(TIM3, &TIM_OCInitStructure);    /* 红 */
    TIM_OC3Init(TIM3, &TIM_OCInitStructure);    /* 绿 */
    TIM_OC4Init(TIM3, &TIM_OCInitStructure);    /* 蓝 */

    TIM_OC2PreloadConfig(TIM3, TIM_OCPreload_Enable);
    TIM_OC3PreloadConfig(TIM3, TIM_OCPreload_Enable);
    TIM_OC4PreloadConfig(TIM3, TIM_OCPreload_Enable);
    TIM_ARRPreloadConfig(TIM3, ENABLE);

    TIM_SetCompare2(TIM3, 0U);
    TIM_SetCompare3(TIM3, 0U);
    TIM_SetCompare4(TIM3, 0U);

    TIM_Cmd(TIM3, ENABLE);
}

/* ---------------------------------------------------------------- */
/* 蜂鸣器初始化：PA8 推挽输出，默认不响                               */
/* ---------------------------------------------------------------- */
static void beep_init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(BEEP_PORT_RCC, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = BEEP_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(BEEP_PORT, &GPIO_InitStructure);

    BEEP_OFF();
}

/* ---------------------------------------------------------------- */
/* 按色环角度输出颜色：hue 0~5999                                    */
/* ---------------------------------------------------------------- */
static void rgb_show(uint16_t hue)
{
    uint16_t sector = hue / 1000U;          /* 0~5 */
    uint16_t frac   = hue % 1000U;          /* 0~999 */
    uint16_t up     = frac;                 /* 0 -> 1000   */
    uint16_t down   = DUTY_FULL - frac;     /* 1000 -> 0   */
    uint16_t r = 0U, g = 0U, b = 0U;

    switch (sector)
    {
        case 0U:  r = DUTY_FULL; g = up;   b = 0U;  break;   /* 红 -> 黄 */
        case 1U:  r = down; g = DUTY_FULL; b = 0U;  break;   /* 黄 -> 绿 */
        case 2U:  r = 0U;  g = DUTY_FULL; b = up;   break;   /* 绿 -> 青 */
        case 3U:  r = 0U;  g = down; b = DUTY_FULL; break;   /* 青 -> 蓝 */
        case 4U:  r = up;  g = 0U;  b = DUTY_FULL;  break;   /* 蓝 -> 紫 */
        default:  r = DUTY_FULL; g = 0U; b = down;  break;   /* 紫 -> 红 */
    }

    TIM_SetCompare2(TIM3, r);   /* PB5 红 */
    TIM_SetCompare3(TIM3, g);   /* PB0 绿 */
    TIM_SetCompare4(TIM3, b);   /* PB1 蓝 */
}

/* ---------------------------------------------------------------- */
/* 主函数                                                             */
/* ---------------------------------------------------------------- */
int main(void)
{
    uint16_t hue         = 0U;
    uint16_t last_sector = 0xFFFFU;

    rgb_init();
    beep_init();

    /* 开机提示音 */
    BEEP_ON();
    delay_ms(120U);
    BEEP_OFF();

    while (1)
    {
        uint16_t sector;

        rgb_show(hue);

        sector = hue / 1000U;
        if (sector != last_sector)          /* 进入一种主色，响一声 */
        {
            last_sector = sector;
            BEEP_ON();
            delay_ms(60U);
            BEEP_OFF();
        }

        hue += HUE_STEP;
        if (hue >= HUE_MAX)
        {
            hue = 0U;
        }

        delay_ms(20U);                      /* 每 20ms 走一步，一圈约 6 秒 */
    }
}
