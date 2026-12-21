#include "bsp_dht11.h"
#include "FreeRTOS.h"
#include "task.h"

#define DHT11_PORT    GPIOE
#define DHT11_PIN     GPIO_Pin_6

static void dht11_pin_input(void)
{
    GPIO_InitTypeDef gpio;

    gpio.GPIO_Pin   = DHT11_PIN;
    gpio.GPIO_Mode  = GPIO_Mode_IPU;               /* release the bus, pull-up keeps it high */
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(DHT11_PORT, &gpio);
}

static void dht11_pin_output(void)
{
    GPIO_InitTypeDef gpio;

    gpio.GPIO_Pin   = DHT11_PIN;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(DHT11_PORT, &gpio);
}

/* TIM2 runs at 1 MHz (72 MHz / (71 + 1)), free running, 16-bit */
static void dht11_delay_us(uint16_t us)
{
    uint16_t start = (uint16_t)TIM2->CNT;
    while ((uint16_t)((uint16_t)TIM2->CNT - start) < us)
    {
    }
}

/* Wait until the bus reaches 'level'.  Returns 1 when reached, 0 on timeout. */
static uint8_t dht11_wait_level(uint8_t level, uint16_t timeout_us)
{
    uint16_t start = (uint16_t)TIM2->CNT;

    for (;;)
    {
        uint8_t is_high = ((DHT11_PORT->IDR & DHT11_PIN) != 0u) ? 1u : 0u;
        if (is_high == level)
        {
            return 1u;
        }
        if ((uint16_t)((uint16_t)TIM2->CNT - start) > timeout_us)
        {
            return 0u;
        }
    }
}

void DHT11_Init(void)
{
    TIM_TimeBaseInitTypeDef tb;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOE, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM2, ENABLE);

    TIM_TimeBaseStructInit(&tb);
    tb.TIM_Prescaler     = 71u;                    /* 72 MHz / 72 = 1 MHz */
    tb.TIM_CounterMode   = TIM_CounterMode_Up;
    tb.TIM_Period        = 0xFFFFu;
    tb.TIM_ClockDivision = TIM_CKD_DIV1;
    tb.TIM_RepetitionCounter = 0u;
    TIM_TimeBaseInit(TIM2, &tb);
    TIM_Cmd(TIM2, ENABLE);

    dht11_pin_input();                             /* idle: bus released (high) */
}

uint8_t DHT11_Read(dht11_data_t *out)
{
    uint8_t buf[5] = {0u, 0u, 0u, 0u, 0u};
    uint8_t i;

    if (out == NULL)
    {
        return DHT11_ERR_TIMEOUT;
    }

    /* 1. host start signal: hold the bus low for at least 18 ms */
    dht11_pin_output();
    GPIO_ResetBits(DHT11_PORT, DHT11_PIN);
    dht11_delay_us(20000u);

    /* 2. release the bus, wait 20-40 us for the sensor response */
    dht11_pin_input();
    dht11_delay_us(30u);

    /* 3. sensor answers: 80 us low, 80 us high, then pulls low again */
    if (dht11_wait_level(0u, 100u) == 0u)
    {
        return DHT11_ERR_TIMEOUT;
    }
    if (dht11_wait_level(1u, 150u) == 0u)
    {
        return DHT11_ERR_TIMEOUT;
    }
    if (dht11_wait_level(0u, 150u) == 0u)
    {
        return DHT11_ERR_TIMEOUT;
    }

    /* 4. 40 data bits, MSB first: 50 us low, then high for 26-28 us (0)
     *    or 70 us (1).  Only the high-pulse measurement runs with interrupts
     *    masked (<= 120 us per bit) so a FreeRTOS tick cannot stretch a bit. */
    for (i = 0u; i < 40u; i++)
    {
        uint16_t start;
        uint16_t width;

        if (dht11_wait_level(1u, 100u) == 0u)
        {
            return DHT11_ERR_TIMEOUT;
        }

        taskENTER_CRITICAL();
        start = (uint16_t)TIM2->CNT;
        while (((DHT11_PORT->IDR & DHT11_PIN) != 0u) &&
               ((uint16_t)((uint16_t)TIM2->CNT - start) < 200u))
        {
        }
        width = (uint16_t)((uint16_t)TIM2->CNT - start);
        taskEXIT_CRITICAL();

        buf[i >> 3] = (uint8_t)(buf[i >> 3] << 1);
        if (width > 50u)
        {
            buf[i >> 3] |= 1u;
        }
    }

    /* 5. checksum: the low byte of the sum of the first four bytes */
    if ((uint8_t)(buf[0] + buf[1] + buf[2] + buf[3]) != buf[4])
    {
        return DHT11_ERR_CHECKSUM;
    }

    out->humi_int = buf[0];
    out->humi_dec = buf[1];
    out->temp_int = buf[2];
    out->temp_dec = buf[3];
    return DHT11_OK;
}
