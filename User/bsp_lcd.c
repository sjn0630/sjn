#include "bsp_lcd.h"
#include <string.h>

/* FSMC data/command access */
#define LCD_CMD(cmd)     (*(__IO uint16_t *)FSMC_LCD_CMD_ADDR  = (uint16_t)(cmd))
#define LCD_DATA(dat)    (*(__IO uint16_t *)FSMC_LCD_DATA_ADDR = (uint16_t)(dat))

/* Backlight on PD12: low level lights the panel */
#define LCD_BL_PORT      GPIOD
#define LCD_BL_PIN       GPIO_Pin_12

/* Panel reset on PE1 (active low), same pin as the original lcd.c */
#define LCD_RST_PORT     GPIOE
#define LCD_RST_PIN      GPIO_Pin_1

static void lcd_delay_ms(uint32_t ms)
{
    volatile uint32_t n;
    while (ms-- > 0u)
    {
        for (n = 0u; n < 9000u; n++)
        {
            __NOP();
        }
    }
}

/* 1 = flash R/G/B once after power-up so a dead panel is easy to tell from
 *     a software problem.  Set to 0 to skip the colour flash. */
#ifndef LCD_BOOT_COLOR_TEST
#define LCD_BOOT_COLOR_TEST  1
#endif

static uint32_t s_lcd_id = 0u;

/* -------------------------------------------------------------------------
 * FSMC + GPIO configuration
 * PD0,1,4,5,7,8,9,10,11,14,15 and PE7..15: 16-bit parallel data bus,
 * NOE, NWE, NE1 (chip select, 0x60000000), A16 (RS, 0x60020000).
 * NOR/SRAM bank 1, 16-bit, mode B, extended mode disabled,
 * ADDSET = 1, DATAST = 4.
 * ------------------------------------------------------------------------- */
static void lcd_fsmc_config(void)
{
    GPIO_InitTypeDef          gpio;
    FSMC_NORSRAMInitTypeDef   fsmc;
    FSMC_NORSRAMTimingInitTypeDef timing;

    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_FSMC, ENABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOD | RCC_APB2Periph_GPIOE |
                           RCC_APB2Periph_AFIO, ENABLE);

    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    gpio.GPIO_Mode  = GPIO_Mode_AF_PP;

    /* PD0/1  = D2/D3,  PD4 = NOE, PD5 = NWE, PD7 = NE1,
       PD8..10 = D13..D15, PD11 = A16 (RS), PD14/15 = D0/D1 */
    gpio.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_4 | GPIO_Pin_5 |
                    GPIO_Pin_7 | GPIO_Pin_8 | GPIO_Pin_9 | GPIO_Pin_10 |
                    GPIO_Pin_11 | GPIO_Pin_14 | GPIO_Pin_15;
    GPIO_Init(GPIOD, &gpio);

    /* PE7..PE15 = D4..D12 */
    gpio.GPIO_Pin = GPIO_Pin_7 | GPIO_Pin_8 | GPIO_Pin_9 | GPIO_Pin_10 |
                    GPIO_Pin_11 | GPIO_Pin_12 | GPIO_Pin_13 | GPIO_Pin_14 | GPIO_Pin_15;
    GPIO_Init(GPIOE, &gpio);

    /* PE1 = LCD hardware reset, plain push-pull output, idle high */
    gpio.GPIO_Mode = GPIO_Mode_Out_PP;
    gpio.GPIO_Pin  = LCD_RST_PIN;
    GPIO_Init(LCD_RST_PORT, &gpio);
    GPIO_SetBits(LCD_RST_PORT, LCD_RST_PIN);

    timing.FSMC_AddressSetupTime      = 1;
    timing.FSMC_AddressHoldTime       = 0;
    timing.FSMC_DataSetupTime         = 4;
    timing.FSMC_BusTurnAroundDuration = 0;
    timing.FSMC_CLKDivision           = 0;
    timing.FSMC_DataLatency           = 0;
    timing.FSMC_AccessMode            = FSMC_AccessMode_B;

    fsmc.FSMC_Bank                  = FSMC_Bank1_NORSRAM1;
    fsmc.FSMC_DataAddressMux        = FSMC_DataAddressMux_Disable;
    fsmc.FSMC_MemoryType            = FSMC_MemoryType_NOR;
    fsmc.FSMC_MemoryDataWidth       = FSMC_MemoryDataWidth_16b;
    fsmc.FSMC_BurstAccessMode       = FSMC_BurstAccessMode_Disable;
    fsmc.FSMC_AsynchronousWait      = FSMC_AsynchronousWait_Disable;
    fsmc.FSMC_WaitSignalPolarity    = FSMC_WaitSignalPolarity_Low;
    fsmc.FSMC_WrapMode              = FSMC_WrapMode_Disable;
    fsmc.FSMC_WaitSignalActive      = FSMC_WaitSignalActive_BeforeWaitState;
    fsmc.FSMC_WriteOperation        = FSMC_WriteOperation_Enable;
    fsmc.FSMC_WaitSignal            = FSMC_WaitSignal_Disable;
    fsmc.FSMC_ExtendedMode          = FSMC_ExtendedMode_Disable;
    fsmc.FSMC_WriteBurst            = FSMC_WriteBurst_Disable;
    fsmc.FSMC_ReadWriteTimingStruct = &timing;
    fsmc.FSMC_WriteTimingStruct     = &timing;

    FSMC_NORSRAMInit(&fsmc);
    FSMC_NORSRAMCmd(FSMC_Bank1_NORSRAM1, ENABLE);
}

/* ILI9341 power-on initialisation sequence (240x320, 16-bit RGB565) */
static void ili9341_init_sequence(void)
{
    /* ---- Wildfire ILI9341 register values recovered from the board's
     *      original bsp_ili9341_lcd.c object file (verified on this panel) ---- */
    LCD_CMD(0xCF); LCD_DATA(0x00); LCD_DATA(0x81); LCD_DATA(0x30);
    LCD_CMD(0xED); LCD_DATA(0x64); LCD_DATA(0x03); LCD_DATA(0x12); LCD_DATA(0x81);
    LCD_CMD(0xE8); LCD_DATA(0x85); LCD_DATA(0x10); LCD_DATA(0x78);
    LCD_CMD(0xCB); LCD_DATA(0x39); LCD_DATA(0x2C); LCD_DATA(0x00); LCD_DATA(0x34); LCD_DATA(0x02);
    LCD_CMD(0xF7); LCD_DATA(0x20);
    LCD_CMD(0xEA); LCD_DATA(0x00); LCD_DATA(0x00);
    LCD_CMD(0xB1); LCD_DATA(0x00); LCD_DATA(0x1B); /* frame rate 70 Hz   */
    LCD_CMD(0xB6); LCD_DATA(0x0A); LCD_DATA(0xA2); /* display function   */
    LCD_CMD(0xC0); LCD_DATA(0x35);                 /* power control      */
    LCD_CMD(0xC1); LCD_DATA(0x11);
    LCD_CMD(0xC5); LCD_DATA(0x45); LCD_DATA(0x45); /* VCOM control       */
    LCD_CMD(0xC7); LCD_DATA(0xA2);                 /* VCOM offset        */
    LCD_CMD(0xF2); LCD_DATA(0x00);
    LCD_CMD(0x26); LCD_DATA(0x01);

    LCD_CMD(0xE0);                                 /* positive gamma */
    LCD_DATA(0x0F); LCD_DATA(0x26); LCD_DATA(0x24); LCD_DATA(0x0B); LCD_DATA(0x0E);
    LCD_DATA(0x09); LCD_DATA(0x54); LCD_DATA(0xA8); LCD_DATA(0x46); LCD_DATA(0x0C);
    LCD_DATA(0x17); LCD_DATA(0x09); LCD_DATA(0x0F); LCD_DATA(0x07); LCD_DATA(0x00);

    LCD_CMD(0xE1);                                 /* negative gamma */
    LCD_DATA(0x00); LCD_DATA(0x19); LCD_DATA(0x1B); LCD_DATA(0x04); LCD_DATA(0x10);
    LCD_DATA(0x07); LCD_DATA(0x2A); LCD_DATA(0x47); LCD_DATA(0x39); LCD_DATA(0x03);
    LCD_DATA(0x06); LCD_DATA(0x06); LCD_DATA(0x30); LCD_DATA(0x38); LCD_DATA(0x0F);

    LCD_CMD(0x36); LCD_DATA(0x88);                 /* MADCTL: MY + BGR, NOT 0xC8 */
    LCD_CMD(0x2A); LCD_DATA(0x00); LCD_DATA(0x00); LCD_DATA(0x00); LCD_DATA(0xEF);
    LCD_CMD(0x2B); LCD_DATA(0x00); LCD_DATA(0x00); LCD_DATA(0x01); LCD_DATA(0x3F);
    LCD_CMD(0x3A); LCD_DATA(0x55);                 /* 16 bit/pixel       */

    LCD_CMD(0x11);                                 /* sleep out */
    lcd_delay_ms(120);
    LCD_CMD(0x29);                                 /* display on */
    lcd_delay_ms(20);
}

/* Read the 24-bit ID (command 0xD3). A healthy ILI9341 answers 0x009341. */
uint32_t LCD_ReadID(void)
{
    uint16_t a;
    uint16_t b;
    uint16_t c;

    LCD_CMD(0xD3);
    (void)*(__IO uint16_t *)FSMC_LCD_DATA_ADDR;    /* dummy read */
    a = *(__IO uint16_t *)FSMC_LCD_DATA_ADDR;
    b = *(__IO uint16_t *)FSMC_LCD_DATA_ADDR;
    c = *(__IO uint16_t *)FSMC_LCD_DATA_ADDR;
    return ((uint32_t)(a & 0xFFu) << 16) | ((uint32_t)(b & 0xFFu) << 8) | (uint32_t)(c & 0xFFu);
}

void LCD_Init(void)
{
    GPIO_InitTypeDef gpio;

    /* Backlight pin: keep it dark while the panel is being initialised */
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOD, ENABLE);
    gpio.GPIO_Pin   = LCD_BL_PIN;
    gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(LCD_BL_PORT, &gpio);
    GPIO_SetBits(LCD_BL_PORT, LCD_BL_PIN);         /* high = backlight off */

    lcd_fsmc_config();
    lcd_delay_ms(50);

    /* Hardware reset on PE1: low >= 10 us, then wait >= 120 ms. */
    GPIO_ResetBits(LCD_RST_PORT, LCD_RST_PIN);
    lcd_delay_ms(100);
    GPIO_SetBits(LCD_RST_PORT, LCD_RST_PIN);
    lcd_delay_ms(120);

    s_lcd_id = LCD_ReadID();                       /* diagnostic, printed by main */

    ili9341_init_sequence();

    LCD_Clear(RGB565(10, 14, 22));                 /* same as the UI background */
    LCD_Backlight(1);

#if (LCD_BOOT_COLOR_TEST != 0)
    LCD_Clear(RGB565(255, 0, 0));   lcd_delay_ms(200);
    LCD_Clear(RGB565(0, 255, 0));   lcd_delay_ms(200);
    LCD_Clear(RGB565(0, 0, 255));   lcd_delay_ms(200);
#endif

    /* DIAGNOSTIC: four colour bands mark the end of LCD_Init.  If the bands
     * stay on the glass the panel is stable and the fault is somewhere after
     * LCD_Init; if the screen turns white instead of keeping the bands, the
     * panel lost its state after initialisation (reset / power / cable). */
    LCD_FillRect(0u,   0u,   LCD_WIDTH, 80u, RGB565(220, 40, 40));
    LCD_FillRect(0u,   80u,  LCD_WIDTH, 80u, RGB565(40, 200, 80));
    LCD_FillRect(0u,   160u, LCD_WIDTH, 80u, RGB565(40, 90, 230));
    LCD_FillRect(0u,   240u, LCD_WIDTH, 80u, RGB565(240, 210, 40));
}

uint32_t LCD_GetID(void)
{
    return s_lcd_id;
}

void LCD_Backlight(uint8_t on)
{
    if (on != 0u)
    {
        GPIO_ResetBits(LCD_BL_PORT, LCD_BL_PIN);   /* low  = light on  */
    }
    else
    {
        GPIO_SetBits(LCD_BL_PORT, LCD_BL_PIN);     /* high = light off */
    }
}

/* -------------------------------------------------------------------------
 * Window + memory write.
 *
 * MADCTL = 0x88 sets MY = 1: the panel's row address 0 is at the BOTTOM of
 * the glass.  The whole UI uses the natural convention "y = 0 is the top",
 * so this function converts the row range:
 *      panel page = (LCD_HEIGHT - 1) - ui_y
 * Drawing routines therefore send a block from its bottom row to its top
 * row, which cancels the flip and produces an upright, non-mirrored picture.
 * ------------------------------------------------------------------------- */
void ILI9341_SetWindow(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2)
{
    uint16_t page_start;
    uint16_t page_end;

    if ((x1 >= LCD_WIDTH) || (y1 >= LCD_HEIGHT))
    {
        return;
    }
    if (x2 >= LCD_WIDTH)
    {
        x2 = LCD_WIDTH - 1u;
    }
    if (y2 >= LCD_HEIGHT)
    {
        y2 = LCD_HEIGHT - 1u;
    }
    if (x1 > x2)
    {
        uint16_t t = x1; x1 = x2; x2 = t;
    }
    if (y1 > y2)
    {
        uint16_t t = y1; y1 = y2; y2 = t;
    }

    page_start = (uint16_t)((LCD_HEIGHT - 1u) - y2);
    page_end   = (uint16_t)((LCD_HEIGHT - 1u) - y1);

    LCD_CMD(0x2A);                                 /* column address set */
    LCD_DATA(x1 >> 8); LCD_DATA(x1 & 0xFFu);
    LCD_DATA(x2 >> 8); LCD_DATA(x2 & 0xFFu);

    LCD_CMD(0x2B);                                 /* page address set   */
    LCD_DATA(page_start >> 8); LCD_DATA(page_start & 0xFFu);
    LCD_DATA(page_end >> 8);   LCD_DATA(page_end & 0xFFu);

    LCD_CMD(0x2C);                                 /* memory write       */
}

void LCD_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    uint32_t n;

    if ((w == 0u) || (h == 0u) || (x >= LCD_WIDTH) || (y >= LCD_HEIGHT))
    {
        return;
    }
    if ((uint32_t)x + w > LCD_WIDTH)
    {
        w = (uint16_t)(LCD_WIDTH - x);
    }
    if ((uint32_t)y + h > LCD_HEIGHT)
    {
        h = (uint16_t)(LCD_HEIGHT - y);
    }

    ILI9341_SetWindow(x, y, (uint16_t)(x + w - 1u), (uint16_t)(y + h - 1u));
    for (n = (uint32_t)w * h; n > 0u; n--)
    {
        LCD_DATA(color);
    }
}

void LCD_Clear(uint16_t color)
{
    LCD_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, color);
}

void LCD_DrawRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    if ((w < 2u) || (h < 2u))
    {
        return;
    }
    LCD_FillRect(x, y, w, 1u, color);
    LCD_FillRect(x, (uint16_t)(y + h - 1u), w, 1u, color);
    LCD_FillRect(x, y, 1u, h, color);
    LCD_FillRect((uint16_t)(x + w - 1u), y, 1u, h, color);
}

void LCD_DrawHLine(uint16_t x, uint16_t y, uint16_t w, uint16_t color)
{
    LCD_FillRect(x, y, w, 1u, color);
}

void LCD_DrawVLine(uint16_t x, uint16_t y, uint16_t h, uint16_t color)
{
    LCD_FillRect(x, y, 1u, h, color);
}

/* Find the glyph index of a character inside a font table, -1 if absent */
static int16_t lcd_font_index(const lcd_font_t *font, char ch)
{
    const char *p = strchr(font->charset, ch);
    if (p == NULL)
    {
        return -1;
    }
    return (int16_t)(p - font->charset);
}

uint16_t LCD_TextWidth(const lcd_font_t *font, const char *str)
{
    return (uint16_t)(strlen(str) * (uint32_t)font->width);
}

void LCD_DrawChar(uint16_t x, uint16_t y, char ch, const lcd_font_t *font,
                  uint16_t fg, uint16_t bg)
{
    uint16_t w = font->width;
    uint16_t h = font->height;
    uint16_t col;
    int16_t  row;
    int16_t  idx;
    const uint8_t *glyph;

    if (((uint32_t)x + w > LCD_WIDTH) || ((uint32_t)y + h > LCD_HEIGHT))
    {
        return;                                    /* never draw outside the panel */
    }

    idx = lcd_font_index(font, ch);
    if (idx < 0)
    {
        LCD_FillRect(x, y, w, h, bg);              /* unknown char -> empty cell */
        return;
    }

    glyph = font->bitmap + ((uint32_t)idx * h * font->bytes_per_row);

    ILI9341_SetWindow(x, y, (uint16_t)(x + w - 1u), (uint16_t)(y + h - 1u));

    /* Rows are sent bottom -> top because of the MY = 1 remap (see above) */
    for (row = (int16_t)(h - 1); row >= 0; row--)
    {
        const uint8_t *line = glyph + ((uint32_t)row * font->bytes_per_row);
        for (col = 0u; col < w; col++)
        {
            uint8_t mask = (uint8_t)(0x80u >> (col & 7u));
            if ((line[col >> 3] & mask) != 0u)
            {
                LCD_DATA(fg);
            }
            else
            {
                LCD_DATA(bg);
            }
        }
    }
}

void LCD_DrawString(uint16_t x, uint16_t y, const char *str, const lcd_font_t *font,
                    uint16_t fg, uint16_t bg)
{
    while (*str != '\0')
    {
        if ((uint32_t)x + font->width > LCD_WIDTH)
        {
            break;                                 /* stop at the right edge */
        }
        LCD_DrawChar(x, y, *str, font, fg, bg);
        x = (uint16_t)(x + font->width);
        str++;
    }
}
