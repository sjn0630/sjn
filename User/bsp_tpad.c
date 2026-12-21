#include "bsp_tpad.h"

#define TPAD_GPIO_PORT        GPIOA
#define TPAD_GPIO_PIN         GPIO_Pin_1

#define TPAD_BASELINE_DEFAULT 218u    /* fallback when calibration looks wrong */
#define TPAD_PRESS_DELTA      100u    /* pressed  : sample > baseline + 100     */
#define TPAD_RELEASE_DELTA    50u     /* released : sample < baseline + 50      */
#define TPAD_CONFIRM_TIMES    2u      /* two consecutive scans = debounce       */
#define TPAD_SAMPLE_COUNT     5u
#define TPAD_TIMEOUT_COUNTS   6000u   /* ~4 ms at 1.5 MHz: charge never ended   */

static uint16_t s_baseline = TPAD_BASELINE_DEFAULT;
static uint8_t  s_press_cnt = 0u;      /* consecutive samples above press level  */
static uint8_t  s_release_cnt = 0u;    /* consecutive samples below release level */
static uint8_t  s_pressed = 0u;        /* debounced state                        */

/* Short busy delay used only to fully discharge the pad (a few microseconds) */
static void tpad_discharge_delay(void)
{
    volatile uint32_t i;
    for (i = 0u; i < 80u; i++)
    {
    }
}

/* One charge-time measurement.  Returns 0xFFFF when no rising edge arrived. */
static uint16_t tpad_sample_once(void)
{
    GPIO_InitTypeDef gpio;
    uint16_t value;

    gpio.GPIO_Pin   = TPAD_GPIO_PIN;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;

    /* 1. PA1 = push-pull output low: discharge the pad capacitor */
    gpio.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_Init(TPAD_GPIO_PORT, &gpio);
    GPIO_ResetBits(TPAD_GPIO_PORT, TPAD_GPIO_PIN);
    tpad_discharge_delay();

    /* 2. reset the counter and clear the old capture flag */
    TIM5->CNT = 0u;
    TIM_ClearFlag(TIM5, TIM_FLAG_CC2);

    /* 3. release PA1: input floating -> PA1 is connected to TIM5_CH2 and the
     *    external R20 starts charging the pad towards 3V3 */
    gpio.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(TPAD_GPIO_PORT, &gpio);

    /* 4. wait for the rising-edge capture (voltage passed the input threshold) */
    while ((TIM5->SR & TIM_FLAG_CC2) == 0u)
    {
        if (TIM5->CNT > TPAD_TIMEOUT_COUNTS)
        {
            return 0xFFFFu;
        }
    }
    value = (uint16_t)TIM5->CCR2;
    TIM_ClearFlag(TIM5, TIM_FLAG_CC2);
    return value;
}

/* Take TPAD_SAMPLE_COUNT measurements, drop the broken ones and return the
 * median.  Returns 1 on success, 0 when fewer than 3 samples were valid. */
static uint8_t tpad_median(uint16_t *result)
{
    uint16_t buf[TPAD_SAMPLE_COUNT];
    uint8_t  n = 0u;
    uint8_t  i;
    uint8_t  j;

    for (i = 0u; i < TPAD_SAMPLE_COUNT; i++)
    {
        uint16_t v = tpad_sample_once();
        if ((v != 0xFFFFu) && (v > 20u) && (v < TPAD_TIMEOUT_COUNTS))
        {
            buf[n] = v;                            /* n <= i < 5, no overflow */
            n++;
        }
    }
    if (n < 3u)
    {
        return 0u;
    }
    for (i = 0u; i < n; i++)
    {
        for (j = (uint8_t)(i + 1u); j < n; j++)
        {
            if (buf[j] < buf[i])
            {
                uint16_t t = buf[i];
                buf[i] = buf[j];
                buf[j] = t;
            }
        }
    }
    *result = buf[n / 2u];
    return 1u;
}

void TPAD_Init(void)
{
    GPIO_InitTypeDef        gpio;
    TIM_TimeBaseInitTypeDef tb;
    TIM_ICInitTypeDef       ic;
    uint16_t v;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM5, ENABLE);

    gpio.GPIO_Pin   = TPAD_GPIO_PIN;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(TPAD_GPIO_PORT, &gpio);
    GPIO_ResetBits(TPAD_GPIO_PORT, TPAD_GPIO_PIN);

    TIM_TimeBaseStructInit(&tb);
    tb.TIM_Prescaler     = 47u;        /* 72 MHz / (47 + 1) = 1.5 MHz */
    tb.TIM_CounterMode   = TIM_CounterMode_Up;
    tb.TIM_Period        = 0xFFFFu;
    tb.TIM_ClockDivision = TIM_CKD_DIV1;
    tb.TIM_RepetitionCounter = 0u;
    TIM_TimeBaseInit(TIM5, &tb);

    TIM_ICStructInit(&ic);
    ic.TIM_Channel     = TIM_Channel_2;
    ic.TIM_ICPolarity  = TIM_ICPolarity_Rising;
    ic.TIM_ICSelection = TIM_ICSelection_DirectTI;
    ic.TIM_ICPrescaler = TIM_ICPSC_DIV1;
    ic.TIM_ICFilter    = 3u;
    TIM_ICInit(TIM5, &ic);

    TIM_Cmd(TIM5, ENABLE);

    /* Calibrate: median of 5 samples, fall back to 218 if the result is not
     * plausible (e.g. pad touched during power-up or hardware fault). */
    s_baseline = TPAD_BASELINE_DEFAULT;
    if (tpad_median(&v) != 0u)
    {
        if ((v >= 60u) && (v <= 600u))
        {
            s_baseline = v;
        }
    }

    s_press_cnt   = 0u;
    s_release_cnt = 0u;
    s_pressed     = 0u;
}

uint8_t TPAD_Scan(void)
{
    uint16_t v;

    if (tpad_median(&v) == 0u)
    {
        return 0u;                                 /* keep previous state */
    }

    if (v > (uint16_t)(s_baseline + TPAD_PRESS_DELTA))
    {
        s_release_cnt = 0u;
        if (s_press_cnt < TPAD_CONFIRM_TIMES)
        {
            s_press_cnt++;
        }
        if ((s_press_cnt >= TPAD_CONFIRM_TIMES) && (s_pressed == 0u))
        {
            s_pressed = 1u;
            return 1u;                             /* one event per press, no repeat */
        }
    }
    else if (v < (uint16_t)(s_baseline + TPAD_RELEASE_DELTA))
    {
        s_press_cnt = 0u;
        if (s_release_cnt < TPAD_CONFIRM_TIMES)
        {
            s_release_cnt++;
        }
        if (s_release_cnt >= TPAD_CONFIRM_TIMES)
        {
            s_pressed = 0u;
            /* very slow baseline tracking, only while far away from the
             * pressed level, to follow temperature / humidity drift */
            if ((v + 30u > s_baseline) && (v < s_baseline + 30u))
            {
                s_baseline = (uint16_t)(((uint32_t)s_baseline * 15u + v + 8u) / 16u);
            }
        }
    }
    else
    {
        /* in the hysteresis band: do nothing */
    }
    return 0u;
}

uint16_t TPAD_GetBaseline(void)
{
    return s_baseline;
}
