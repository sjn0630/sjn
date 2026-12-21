/**
  ******************************************************************************
  * @file    xpt2046.c
  * @brief   XPT2046 电阻触摸控制器驱动（纯 GPIO 模拟 SPI）。
  *          仅保留驱动文件：翻页逻辑不使用它（见 xpt2046.h 说明）。
  ******************************************************************************
  */
#include "xpt2046.h"
#include "dht11.h"      /* 借用 DHT11_DelayUs */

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

#define XPT_CS_HIGH()   GPIO_SetBits(XPT_CS_PORT, XPT_CS_PIN)
#define XPT_CS_LOW()    GPIO_ResetBits(XPT_CS_PORT, XPT_CS_PIN)
#define XPT_CLK_HIGH()  GPIO_SetBits(XPT_CLK_PORT, XPT_CLK_PIN)
#define XPT_CLK_LOW()   GPIO_ResetBits(XPT_CLK_PORT, XPT_CLK_PIN)
#define XPT_DIN_HIGH()  GPIO_SetBits(XPT_DIN_PORT, XPT_DIN_PIN)
#define XPT_DIN_LOW()   GPIO_ResetBits(XPT_DIN_PORT, XPT_DIN_PIN)
#define XPT_DOUT_READ() GPIO_ReadInputDataBit(XPT_DOUT_PORT, XPT_DOUT_PIN)
#define XPT_IRQ_READ()  GPIO_ReadInputDataBit(XPT_IRQ_PORT, XPT_IRQ_PIN)

void XPT2046_Init(void)
{
    GPIO_InitTypeDef gpio;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOD | RCC_APB2Periph_GPIOE, ENABLE);

    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;

    gpio.GPIO_Pin = XPT_CS_PIN;
    GPIO_Init(XPT_CS_PORT, &gpio);
    gpio.GPIO_Pin = XPT_CLK_PIN;
    GPIO_Init(XPT_CLK_PORT, &gpio);
    gpio.GPIO_Pin = XPT_DIN_PIN;
    GPIO_Init(XPT_DIN_PORT, &gpio);

    gpio.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    gpio.GPIO_Pin  = XPT_DOUT_PIN;
    GPIO_Init(XPT_DOUT_PORT, &gpio);
    gpio.GPIO_Pin  = XPT_IRQ_PIN;
    GPIO_Init(XPT_IRQ_PORT, &gpio);

    XPT_CS_HIGH();
    XPT_CLK_LOW();
}

uint8_t XPT2046_PenDown(void)
{
    return (XPT_IRQ_READ() == Bit_RESET) ? 1U : 0U;
}

/* 模拟 SPI：先送 8 位命令，再收 12 位数据 */
uint16_t XPT2046_ReadADC(uint8_t cmd)
{
    uint8_t  i;
    uint16_t val = 0U;

    XPT_CLK_LOW();
    XPT_CS_LOW();

    for (i = 0U; i < 8U; i++)                 /* 写命令 */
    {
        if ((cmd & 0x80U) != 0U)
        {
            XPT_DIN_HIGH();
        }
        else
        {
            XPT_DIN_LOW();
        }
        cmd <<= 1;
        XPT_CLK_HIGH();
        DHT11_DelayUs(1U);
        XPT_CLK_LOW();
        DHT11_DelayUs(1U);
    }

    DHT11_DelayUs(10U);                       /* 等待转换 */

    for (i = 0U; i < 12U; i++)                /* 读 12 位 */
    {
        val <<= 1;
        XPT_CLK_HIGH();
        DHT11_DelayUs(1U);
        if (XPT_DOUT_READ() != Bit_RESET)
        {
            val |= 1U;
        }
        XPT_CLK_LOW();
        DHT11_DelayUs(1U);
    }

    XPT_CS_HIGH();
    return val;
}
