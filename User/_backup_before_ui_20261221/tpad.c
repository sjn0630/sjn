/**
  ******************************************************************************
  * @file    tpad.c
  * @brief   TPAD1 电容触摸按键：PA1 / TIM5_CH2 输入捕获，R20 上拉 3V3。
  *
  * 原理：手指靠近会增大焊盘对地电容，充电时间变长，捕获值变大。
  *   TIM5：预分频 47（72MHz/48 = 1.5MHz），ARR=0xFFFF，上升沿捕获，
  *   输入滤波 ICFilter=3。
  *   每次测量先把引脚拉低放电，再切回输入让它经 R20 充电，
  *   捕获从 0 充到高电平所需的计数。
  *   空载约 218；按下门限 = 基准+100，松手门限 = 基准+50。
  *   校准：5 次采样取中位数，基准异常时回退 218。
  *   去抖：连续 2 次超过门限才确认，按住只触发一次（不连发）。
  ******************************************************************************
  */
#include "tpad.h"
#include "dht11.h"      /* 借用 DHT11_DelayUs 微秒延时 */

#define TPAD_GPIO_PORT      GPIOA
#define TPAD_GPIO_PIN       GPIO_Pin_1
#define TPAD_GPIO_RCC       RCC_APB2Periph_GPIOA

#define TPAD_DEFAULT_BASE   218U    /* 基准回退值 */
#define TPAD_PRESS_DELTA    100U    /* 按下门限偏移 */
#define TPAD_RELEASE_DELTA  50U     /* 松手门限偏移 */

static uint16_t s_base   = TPAD_DEFAULT_BASE;   /* 基准值 */
static uint8_t  s_held   = 0U;                  /* 1=已触发未松手 */
static uint8_t  s_hit    = 0U;                  /* 连续超门限计数 */

/* ---- 放电：把 PA1 临时拉低，再切回浮空输入 ---- */
static void tpad_reset(void)
{
    GPIO_InitTypeDef gpio;

    gpio.GPIO_Pin   = TPAD_GPIO_PIN;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(TPAD_GPIO_PORT, &gpio);
    GPIO_ResetBits(TPAD_GPIO_PORT, TPAD_GPIO_PIN);
    DHT11_DelayUs(200U);                        /* 放电 200us */

    gpio.GPIO_Mode = GPIO_Mode_IN_FLOATING;     /* 切回输入，开始充电 */
    GPIO_Init(TPAD_GPIO_PORT, &gpio);

    TIM_SetCounter(TIM5, 0U);
    TIM_ClearFlag(TIM5, TIM_FLAG_Update | TIM_FLAG_CC2);
}

/* ---- 读一次原始捕获值（溢出/超时返回 0xFFFF） ---- */
uint16_t TPAD_ReadRaw(void)
{
    uint32_t timeout = 200000UL;

    tpad_reset();

    while (TIM_GetFlagStatus(TIM5, TIM_FLAG_CC2) == RESET)
    {
        if (TIM_GetFlagStatus(TIM5, TIM_FLAG_Update) != RESET)
        {
            TIM_ClearFlag(TIM5, TIM_FLAG_Update);
            return 0xFFFFU;                     /* 计数溢出：视为异常 */
        }
        timeout--;
        if (timeout == 0UL)
        {
            return 0xFFFFU;
        }
    }

    return TIM_GetCapture2(TIM5);
}

/* ---- 5 次采样取中位数做基准 ---- */
static uint16_t tpad_calibrate(void)
{
    uint16_t v[5];
    uint8_t  i;
    uint8_t  j;
    uint16_t tmp;

    for (i = 0U; i < 5U; i++)
    {
        v[i] = TPAD_ReadRaw();
        DHT11_DelayUs(5000U);
    }

    /* 冒泡排序（只有 5 个） */
    for (i = 0U; i < 4U; i++)
    {
        for (j = (uint8_t)(i + 1U); j < 5U; j++)
        {
            if (v[j] < v[i])
            {
                tmp  = v[i];
                v[i] = v[j];
                v[j] = tmp;
            }
        }
    }

    /* 中位数不合理（溢出/过小）则回退默认值 218 */
    if ((v[2] == 0xFFFFU) || (v[2] < 50U) || (v[2] > 2000U))
    {
        return TPAD_DEFAULT_BASE;
    }
    return v[2];
}

void TPAD_Init(void)
{
    GPIO_InitTypeDef     gpio;
    TIM_TimeBaseInitTypeDef tim;
    TIM_ICInitTypeDef    ic;

    RCC_APB2PeriphClockCmd(TPAD_GPIO_RCC | RCC_APB2Periph_AFIO, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM5, ENABLE);

    gpio.GPIO_Pin   = TPAD_GPIO_PIN;
    gpio.GPIO_Mode  = GPIO_Mode_IN_FLOATING;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(TPAD_GPIO_PORT, &gpio);

    /* 1.5MHz 计数（72MHz/48），ARR=0xFFFF */
    tim.TIM_Prescaler     = 47U;
    tim.TIM_Period        = 0xFFFFU;
    tim.TIM_ClockDivision = TIM_CKD_DIV1;
    tim.TIM_CounterMode   = TIM_CounterMode_Up;
    TIM_TimeBaseInit(TIM5, &tim);

    /* CH2 输入捕获：上升沿、直连、滤波 3 */
    ic.TIM_Channel     = TIM_Channel_2;
    ic.TIM_ICPolarity  = TIM_ICPolarity_Rising;
    ic.TIM_ICSelection = TIM_ICSelection_DirectTI;
    ic.TIM_ICPrescaler = TIM_ICPSC_DIV1;
    ic.TIM_ICFilter    = 3U;
    TIM_ICInit(TIM5, &ic);

    TIM_Cmd(TIM5, ENABLE);

    s_base = tpad_calibrate();
}

/* ---- 扫描一次；轻触返回 1（每次触碰只报一次，按住不连发） ---- */
uint8_t TPAD_ScanTap(void)
{
    uint16_t raw = TPAD_ReadRaw();
    uint8_t  tap = 0U;

    if (raw == 0xFFFFU)
    {
        return 0U;                              /* 异常样本直接丢弃 */
    }

    if (s_held == 0U)
    {
        /* 等待确认按下：连续 2 次 > 基准+100 */
        if (raw > (uint16_t)(s_base + TPAD_PRESS_DELTA))
        {
            s_hit++;
            if (s_hit >= 2U)
            {
                s_hit  = 0U;
                s_held = 1U;
                tap    = 1U;
            }
        }
        else
        {
            s_hit = 0U;
        }
    }
    else
    {
        /* 等松手：< 基准+50 才允许下一次触发 */
        if (raw < (uint16_t)(s_base + TPAD_RELEASE_DELTA))
        {
            s_held = 0U;
        }
    }

    return tap;
}
