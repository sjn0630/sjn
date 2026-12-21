#include "bsp_led.h"

#define LED_PORT    GPIOB
#define LED_R_PIN   GPIO_Pin_5
#define LED_G_PIN   GPIO_Pin_0
#define LED_B_PIN   GPIO_Pin_1

/* {red, green, blue} on/off for red, yellow, green, cyan, blue, purple, white */
static const uint8_t s_color_table[LED_COLOR_COUNT][3] =
{
    {1, 0, 0},   /* red    : R          */
    {1, 1, 0},   /* yellow : R + G      */
    {0, 1, 0},   /* green  : G          */
    {0, 1, 1},   /* cyan   : G + B      */
    {0, 0, 1},   /* blue   : B          */
    {1, 0, 1},   /* purple : R + B      */
    {1, 1, 1}    /* white  : R + G + B  */
};

static void led_pin_set(uint16_t pin, uint8_t on)
{
    if (on != 0u)
    {
        GPIO_ResetBits(LED_PORT, pin);             /* low  = LED on  */
    }
    else
    {
        GPIO_SetBits(LED_PORT, pin);               /* high = LED off */
    }
}

void LED_Init(void)
{
    GPIO_InitTypeDef gpio;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);

    /* Both PB0/PB1 (LEDs) and PB5 are plain push-pull outputs here.
     * No JTAG pin is touched (PB3/PB4 stay with SWD/JTAG). */
    gpio.GPIO_Pin   = LED_R_PIN | LED_G_PIN | LED_B_PIN;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(LED_PORT, &gpio);

    LED_AllOff();
}

void LED_AllOff(void)
{
    GPIO_SetBits(LED_PORT, LED_R_PIN | LED_G_PIN | LED_B_PIN);
}

void LED_ShowColor(uint8_t color)
{
    if (color >= LED_COLOR_COUNT)
    {
        color = LED_COLOR_RED;
    }
    led_pin_set(LED_R_PIN, s_color_table[color][0]);
    led_pin_set(LED_G_PIN, s_color_table[color][1]);
    led_pin_set(LED_B_PIN, s_color_table[color][2]);
}
