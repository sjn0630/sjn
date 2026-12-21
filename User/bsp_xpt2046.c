#include "bsp_xpt2046.h"
#include <stddef.h>

#define XPT_CS_PORT     GPIOD
#define XPT_CS_PIN      GPIO_Pin_13
#define XPT_CLK_PORT    GPIOE
#define XPT_CLK_PIN     GPIO_Pin_0
#define XPT_DIN_PORT    GPIOE
#define XPT_DIN_PIN     GPIO_Pin_2
#define XPT_DOUT_PORT   GPIOE
#define XPT_DOUT_PIN    GPIO_Pin_3
#define XPT_IRQ_PORT    GPIOE
#define XPT_IRQ_PIN     GPIO_Pin_4

#define XPT_CS_LOW()    GPIO_ResetBits(XPT_CS_PORT, XPT_CS_PIN)
#define XPT_CS_HIGH()   GPIO_SetBits(XPT_CS_PORT, XPT_CS_PIN)
#define XPT_CLK_LOW()   GPIO_ResetBits(XPT_CLK_PORT, XPT_CLK_PIN)
#define XPT_CLK_HIGH()  GPIO_SetBits(XPT_CLK_PORT, XPT_CLK_PIN)
#define XPT_DIN_LOW()   GPIO_ResetBits(XPT_DIN_PORT, XPT_DIN_PIN)
#define XPT_DIN_HIGH()  GPIO_SetBits(XPT_DIN_PORT, XPT_DIN_PIN)
#define XPT_DOUT_READ() ((GPIO_ReadInputDataBit(XPT_DOUT_PORT, XPT_DOUT_PIN) != Bit_RESET) ? 1u : 0u)

/* Command bytes: start bit + channel + 12-bit + single ended + power down */
#define XPT_CMD_X   0x90u   /* X position, 12 bit */
#define XPT_CMD_Y   0xD0u   /* Y position, 12 bit */

static void xpt_delay(void)
{
    volatile uint8_t i;
    for (i = 0u; i < 6u; i++)
    {
    }
}

void XPT2046_Init(void)
{
    GPIO_InitTypeDef gpio;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOD | RCC_APB2Periph_GPIOE, ENABLE);

    gpio.GPIO_Speed = GPIO_Speed_50MHz;

    /* CS, CLK, DIN: push-pull outputs, idle high / low / low */
    gpio.GPIO_Mode = GPIO_Mode_Out_PP;
    gpio.GPIO_Pin  = XPT_CS_PIN;
    GPIO_Init(XPT_CS_PORT, &gpio);
    XPT_CS_HIGH();

    gpio.GPIO_Pin  = XPT_CLK_PIN | XPT_DIN_PIN;
    GPIO_Init(GPIOE, &gpio);
    XPT_CLK_LOW();
    XPT_DIN_LOW();

    /* DOUT, PENIRQ: inputs with pull-up (PENIRQ is low while touched) */
    gpio.GPIO_Mode = GPIO_Mode_IPU;
    gpio.GPIO_Pin  = XPT_DOUT_PIN | XPT_IRQ_PIN;
    GPIO_Init(GPIOE, &gpio);
}

uint16_t XPT2046_ReadAD(uint8_t cmd)
{
    uint16_t value = 0u;
    uint8_t  i;

    XPT_CS_LOW();
    XPT_CLK_LOW();

    /* send 8 command bits, MSB first, latched on the rising edge of DCLK */
    for (i = 0u; i < 8u; i++)
    {
        if ((cmd & 0x80u) != 0u)
        {
            XPT_DIN_HIGH();
        }
        else
        {
            XPT_DIN_LOW();
        }
        cmd = (uint8_t)(cmd << 1);
        xpt_delay();
        XPT_CLK_HIGH();
        xpt_delay();
        XPT_CLK_LOW();
    }

    /* one idle clock while the chip samples the touch panel */
    xpt_delay();
    XPT_CLK_HIGH();
    xpt_delay();
    XPT_CLK_LOW();

    /* read 12 data bits, MSB first */
    for (i = 0u; i < 12u; i++)
    {
        value = (uint16_t)(value << 1);
        XPT_CLK_HIGH();
        xpt_delay();
        if (XPT_DOUT_READ() != 0u)
        {
            value |= 1u;
        }
        XPT_CLK_LOW();
        xpt_delay();
    }

    XPT_CS_HIGH();
    return (uint16_t)(value & 0x0FFFu);
}

uint8_t XPT2046_ReadTouch(uint16_t *x, uint16_t *y)
{
    uint16_t raw_x;
    uint16_t raw_y;

    if (GPIO_ReadInputDataBit(XPT_IRQ_PORT, XPT_IRQ_PIN) != Bit_RESET)
    {
        return 0u;                                 /* PENIRQ high: not touched */
    }

    raw_x = XPT2046_ReadAD(XPT_CMD_X);
    raw_y = XPT2046_ReadAD(XPT_CMD_Y);

    /* Rough 12-bit to 240x320 mapping, good enough for diagnostics */
    if (x != NULL)
    {
        *x = (uint16_t)(((uint32_t)raw_x * 240u) / 4096u);
    }
    if (y != NULL)
    {
        *y = (uint16_t)(((uint32_t)raw_y * 320u) / 4096u);
    }
    return 1u;
}
