/**
  ******************************************************************************
  * @file    lcd.c
  * @brief   ILI9341 驱动：FSMC NOR / 16 位 / 模式 B（ADDSET=1, DATAST=4），
  *           MADCTL=0x88，直接写显存绘图，不依赖 emWin。
  *           延时借用 dht11.c 的 DWT 微秒延时（DHT11_Init 须先于 LCD_Init）。
  ******************************************************************************
  */
#include "lcd.h"
#include "font816.h"
#include "dht11.h"

/* ---- 显存访问（RS = FSMC_A16） ---- */
#define LCD_CMD_ADDR    ((volatile uint16_t *)0x60000000UL)
#define LCD_DATA_ADDR   ((volatile uint16_t *)0x60020000UL)
#define LCD_WR_CMD(c)   (*LCD_CMD_ADDR  = (uint16_t)(c))
#define LCD_WR_DATA(d)  (*LCD_DATA_ADDR = (uint16_t)(d))

/* ---- 背光 PD12：低电平点亮 ---- */
#define BL_PORT         GPIOD
#define BL_PIN          GPIO_Pin_12
#define BL_ON()         GPIO_ResetBits(BL_PORT, BL_PIN)
#define BL_OFF()        GPIO_SetBits(BL_PORT, BL_PIN)

/* ---- 复位 PE1 ---- */
#define RST_PORT        GPIOE
#define RST_PIN         GPIO_Pin_1

static uint8_t s_bl_on = 0U;

/* 毫秒延时（基于 DWT，初始化阶段使用） */
static void lcd_delay_ms(uint32_t ms)
{
    DHT11_DelayUs(ms * 1000U);
}

/* ==================== GPIO + FSMC 初始化 ==================== */
static void lcd_fsmc_init(void)
{
    GPIO_InitTypeDef        gpio;
    FSMC_NORSRAMInitTypeDef fsmc;
    FSMC_NORSRAMTimingInitTypeDef timing;

    /* 时钟：GPIOD/GPIOE 复用功能 + AHB 上的 FSMC */
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOD | RCC_APB2Periph_GPIOE |
                           RCC_APB2Periph_AFIO, ENABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_FSMC, ENABLE);

    /* FSMC 数据/控制脚：全部复用推挽 */
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    gpio.GPIO_Mode  = GPIO_Mode_AF_PP;

    /* D0 D1 D2 D3 D13 D14 D15 + RD WR CS RS (PD0 PD1 PD4 PD5 PD7 PD8 PD9 PD10 PD11 PD14 PD15) */
    gpio.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_4 | GPIO_Pin_5 |
                    GPIO_Pin_7 | GPIO_Pin_8 | GPIO_Pin_9 | GPIO_Pin_10 |
                    GPIO_Pin_11 | GPIO_Pin_14 | GPIO_Pin_15;
    GPIO_Init(GPIOD, &gpio);

    /* D4~D12 (PE7~PE15) */
    gpio.GPIO_Pin = GPIO_Pin_7 | GPIO_Pin_8 | GPIO_Pin_9 | GPIO_Pin_10 |
                    GPIO_Pin_11 | GPIO_Pin_12 | GPIO_Pin_13 | GPIO_Pin_14 |
                    GPIO_Pin_15;
    GPIO_Init(GPIOE, &gpio);

    /* 复位脚 PE1、背光脚 PD12 为普通推挽输出 */
    gpio.GPIO_Mode = GPIO_Mode_Out_PP;
    gpio.GPIO_Pin  = RST_PIN;
    GPIO_Init(RST_PORT, &gpio);
    gpio.GPIO_Pin  = BL_PIN;
    GPIO_Init(BL_PORT, &gpio);

    BL_OFF();                       /* 初始化期间先关背光 */
    GPIO_SetBits(RST_PORT, RST_PIN);

    /* FSMC：NOR / 16 位 / 模式 B / 扩展模式关闭，ADDSET=1 DATAST=4 */
    timing.FSMC_AddressSetupTime      = 1U;
    timing.FSMC_AddressHoldTime       = 0U;
    timing.FSMC_DataSetupTime         = 4U;
    timing.FSMC_BusTurnAroundDuration = 0U;
    timing.FSMC_CLKDivision           = 0U;
    timing.FSMC_DataLatency           = 0U;
    timing.FSMC_AccessMode            = FSMC_AccessMode_B;

    fsmc.FSMC_Bank                    = FSMC_Bank1_NORSRAM1;
    fsmc.FSMC_DataAddressMux          = FSMC_DataAddressMux_Disable;
    fsmc.FSMC_MemoryType              = FSMC_MemoryType_NOR;
    fsmc.FSMC_MemoryDataWidth         = FSMC_MemoryDataWidth_16b;
    fsmc.FSMC_BurstAccessMode         = FSMC_BurstAccessMode_Disable;
    fsmc.FSMC_AsynchronousWait        = FSMC_AsynchronousWait_Disable;
    fsmc.FSMC_WaitSignalPolarity      = FSMC_WaitSignalPolarity_Low;
    fsmc.FSMC_WrapMode                = FSMC_WrapMode_Disable;
    fsmc.FSMC_WaitSignalActive        = FSMC_WaitSignalActive_BeforeWaitState;
    fsmc.FSMC_WriteOperation          = FSMC_WriteOperation_Enable;
    fsmc.FSMC_WaitSignal              = FSMC_WaitSignal_Disable;
    fsmc.FSMC_ExtendedMode            = FSMC_ExtendedMode_Disable;
    fsmc.FSMC_WriteBurst              = FSMC_WriteBurst_Disable;
    fsmc.FSMC_ReadWriteTimingStruct   = &timing;
    fsmc.FSMC_WriteTimingStruct       = &timing;

    FSMC_NORSRAMInit(&fsmc);
    FSMC_NORSRAMCmd(FSMC_Bank1_NORSRAM1, ENABLE);
}

/* ==================== ILI9341 寄存器操作 ==================== */
static void lcd_write_reg(uint8_t cmd, const uint8_t *data, uint8_t len)
{
    uint8_t i;

    LCD_WR_CMD(cmd);
    for (i = 0U; i < len; i++)
    {
        LCD_WR_DATA(data[i]);
    }
}

static void ili9341_init_seq(void)
{
    static const uint8_t d_cf[3]  = {0x00U, 0xC1U, 0x30U};
    static const uint8_t d_ed[4]  = {0x64U, 0x03U, 0x12U, 0x81U};
    static const uint8_t d_e8[3]  = {0x85U, 0x10U, 0x7AU};
    static const uint8_t d_cb[5]  = {0x39U, 0x2CU, 0x00U, 0x34U, 0x02U};
    static const uint8_t d_f7[1]  = {0x20U};
    static const uint8_t d_ea[2]  = {0x00U, 0x00U};
    static const uint8_t d_c0[1]  = {0x1BU};                 /* Power control 1 */
    static const uint8_t d_c1[1]  = {0x12U};                 /* Power control 2 */
    static const uint8_t d_c5[2]  = {0x08U, 0x26U};          /* VCOM control 1 */
    static const uint8_t d_c7[1]  = {0xB7U};                 /* VCOM control 2 */
    static const uint8_t d_36[1]  = {0x88U};                 /* MADCTL=0x88（勿用 0xC8，会镜像） */
    static const uint8_t d_3a[1]  = {0x55U};                 /* 16 bit/pixel */
    static const uint8_t d_b1[2]  = {0x00U, 0x1BU};          /* Frame rate 70Hz */
    static const uint8_t d_b6[2]  = {0x0AU, 0xA2U};          /* Display function */
    static const uint8_t d_f2[1]  = {0x00U};                 /* 3Gamma off */
    static const uint8_t d_26[1]  = {0x01U};                 /* Gamma curve 1 */
    static const uint8_t d_e0[15] = {0x0FU, 0x1DU, 0x1AU, 0x0AU, 0x0FU,
                                     0x08U, 0x4AU, 0x76U, 0x3AU, 0x07U,
                                     0x11U, 0x01U, 0x0FU, 0x08U, 0x0BU};
    static const uint8_t d_e1[15] = {0x00U, 0x12U, 0x15U, 0x05U, 0x10U,
                                     0x07U, 0x35U, 0x09U, 0x45U, 0x08U,
                                     0x0EU, 0x0EU, 0x30U, 0x37U, 0x0FU};

    /* 硬件复位：PE1 拉低 100ms 再拉高，等 120ms */
    GPIO_ResetBits(RST_PORT, RST_PIN);
    lcd_delay_ms(100U);
    GPIO_SetBits(RST_PORT, RST_PIN);
    lcd_delay_ms(120U);

    lcd_write_reg(0xCFU, d_cf, 3U);
    lcd_write_reg(0xEDU, d_ed, 4U);
    lcd_write_reg(0xE8U, d_e8, 3U);
    lcd_write_reg(0xCBU, d_cb, 5U);
    lcd_write_reg(0xF7U, d_f7, 1U);
    lcd_write_reg(0xEAU, d_ea, 2U);
    lcd_write_reg(0xC0U, d_c0, 1U);
    lcd_write_reg(0xC1U, d_c1, 1U);
    lcd_write_reg(0xC5U, d_c5, 2U);
    lcd_write_reg(0xC7U, d_c7, 1U);
    lcd_write_reg(0x36U, d_36, 1U);
    lcd_write_reg(0x3AU, d_3a, 1U);
    lcd_write_reg(0xB1U, d_b1, 2U);
    lcd_write_reg(0xB6U, d_b6, 2U);
    lcd_write_reg(0xF2U, d_f2, 1U);
    lcd_write_reg(0x26U, d_26, 1U);
    lcd_write_reg(0xE0U, d_e0, 15U);
    lcd_write_reg(0xE1U, d_e1, 15U);

    LCD_WR_CMD(0x11U);              /* Sleep out */
    lcd_delay_ms(120U);
    LCD_WR_CMD(0x29U);              /* Display on */
}

void LCD_Init(void)
{
    lcd_fsmc_init();
    ili9341_init_seq();
    LCD_Clear(LCD_BLACK);
}

/* ==================== 背光 ==================== */
void LCD_BacklightOn(void)
{
    BL_ON();
    s_bl_on = 1U;
}

void LCD_BacklightOff(void)
{
    BL_OFF();
    s_bl_on = 0U;
}

uint8_t LCD_BacklightState(void)
{
    return s_bl_on;
}

/* ==================== 显存窗口 ==================== */
void LCD_SetWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    LCD_WR_CMD(0x2AU);              /* Column address */
    LCD_WR_DATA((uint16_t)(x0 >> 8));
    LCD_WR_DATA((uint16_t)(x0 & 0xFFU));
    LCD_WR_DATA((uint16_t)(x1 >> 8));
    LCD_WR_DATA((uint16_t)(x1 & 0xFFU));

    LCD_WR_CMD(0x2BU);              /* Row address */
    LCD_WR_DATA((uint16_t)(y0 >> 8));
    LCD_WR_DATA((uint16_t)(y0 & 0xFFU));
    LCD_WR_DATA((uint16_t)(y1 >> 8));
    LCD_WR_DATA((uint16_t)(y1 & 0xFFU));

    LCD_WR_CMD(0x2CU);              /* Memory write */
}

void LCD_Clear(uint16_t color)
{
    LCD_FillRect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, color);
}

void LCD_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    uint32_t n = (uint32_t)w * (uint32_t)h;

    LCD_SetWindow(x, y, (uint16_t)(x + w - 1U), (uint16_t)(y + h - 1U));
    while (n > 0UL)
    {
        LCD_WR_DATA(color);
        n--;
    }
}

void LCD_DrawRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    LCD_FillRect(x, y, w, 1U, color);
    LCD_FillRect(x, (uint16_t)(y + h - 1U), w, 1U, color);
    LCD_FillRect(x, y, 1U, h, color);
    LCD_FillRect((uint16_t)(x + w - 1U), y, 1U, h, color);
}

void LCD_DrawPixel(uint16_t x, uint16_t y, uint16_t color)
{
    LCD_SetWindow(x, y, x, y);
    LCD_WR_DATA(color);
}

/* ==================== 8x16 字符 ==================== */
void LCD_DrawChar(uint16_t x, uint16_t y, char ch, uint16_t fg, uint16_t bg)
{
    uint8_t row;
    uint8_t col;
    uint8_t idx;
    uint8_t bits;

    if ((ch < ' ') || (ch > '~'))
    {
        ch = ' ';
    }
    idx = (uint8_t)((uint8_t)ch - 32U);

    for (row = 0U; row < FONT816_HEIGHT; row++)
    {
        bits = font816[idx][row];
        for (col = 0U; col < FONT816_WIDTH; col++)
        {
            if ((bits & (uint8_t)(0x80U >> col)) != 0U)
            {
                LCD_DrawPixel((uint16_t)(x + col), (uint16_t)(y + row), fg);
            }
            else
            {
                LCD_DrawPixel((uint16_t)(x + col), (uint16_t)(y + row), bg);
            }
        }
    }
}

void LCD_DrawString(uint16_t x, uint16_t y, const char *str, uint16_t fg, uint16_t bg)
{
    uint16_t cx = x;

    while (*str != '\0')
    {
        LCD_DrawChar(cx, y, *str, fg, bg);
        cx = (uint16_t)(cx + FONT816_WIDTH);
        str++;
    }
}

/* ==================== 七段大数字 ==================== */
/* 段序：bit0=a(上横) bit1=b(右上) bit2=c(右下) bit3=d(下横)
         bit4=e(左下) bit5=f(左上) bit6=g(中横) */
static const uint8_t s_seg7[10] =
{
    0x3FU,      /* 0: a b c d e f   */
    0x06U,      /* 1: b c           */
    0x5BU,      /* 2: a b d e g     */
    0x4FU,      /* 3: a b c d g     */
    0x66U,      /* 4: b c f g       */
    0x6DU,      /* 5: a c d f g     */
    0x7DU,      /* 6: a c d e f g   */
    0x07U,      /* 7: a b c         */
    0x7FU,      /* 8: 全部          */
    0x6FU       /* 9: a b c d f g   */
};

static void lcd_seg_fill(uint8_t on, uint16_t x, uint16_t y, uint16_t w,
                         uint16_t h, uint16_t fg, uint16_t bg)
{
    LCD_FillRect(x, y, w, h, (on != 0U) ? fg : bg);
}

void LCD_Draw7Seg(uint16_t x, uint16_t y, uint8_t w, uint8_t h, uint8_t t,
                  uint8_t digit, uint16_t fg, uint16_t bg)
{
    uint8_t  m;
    uint16_t vlen;

    if (digit > 9U)
    {
        digit = 0U;
    }
    m    = s_seg7[digit];
    vlen = (uint16_t)(((uint16_t)h - 3U * (uint16_t)t) / 2U);

    lcd_seg_fill((uint8_t)(m & 0x01U), (uint16_t)(x + t), y,                                   (uint16_t)(w - 2U * t), t, fg, bg);  /* a */
    lcd_seg_fill((uint8_t)(m & 0x02U), (uint16_t)(x + w - t), (uint16_t)(y + t),               t, vlen, fg, bg);                      /* b */
    lcd_seg_fill((uint8_t)(m & 0x04U), (uint16_t)(x + w - t), (uint16_t)(y + 2U * t + vlen),   t, vlen, fg, bg);                      /* c */
    lcd_seg_fill((uint8_t)(m & 0x08U), (uint16_t)(x + t), (uint16_t)(y + h - t),               (uint16_t)(w - 2U * t), t, fg, bg);      /* d */
    lcd_seg_fill((uint8_t)(m & 0x10U), x, (uint16_t)(y + 2U * t + vlen),                       t, vlen, fg, bg);                      /* e */
    lcd_seg_fill((uint8_t)(m & 0x20U), x, (uint16_t)(y + t),                                   t, vlen, fg, bg);                      /* f */
    lcd_seg_fill((uint8_t)(m & 0x40U), (uint16_t)(x + t), (uint16_t)(y + h / 2U - t / 2U),     (uint16_t)(w - 2U * t), t, fg, bg);      /* g */
}

void LCD_DrawColon(uint16_t x, uint16_t y, uint8_t h, uint8_t t,
                   uint16_t fg, uint16_t bg)
{
    LCD_FillRect(x, (uint16_t)(y + h / 3U), t, t, fg);
    LCD_FillRect(x, (uint16_t)(y + 2U * h / 3U - t), t, t, fg);
    (void)bg;
}

void LCD_Draw7SegC(uint16_t x, uint16_t y, uint8_t w, uint8_t h, uint8_t t,
                   uint16_t fg, uint16_t bg)
{
    uint16_t vlen = (uint16_t)(((uint16_t)h - 3U * (uint16_t)t) / 2U);

    /* C = a + d + e + f */
    LCD_FillRect((uint16_t)(x + t), y,                                 (uint16_t)(w - 2U * t), t, fg);
    LCD_FillRect((uint16_t)(x + t), (uint16_t)(y + h - t),             (uint16_t)(w - 2U * t), t, fg);
    LCD_FillRect(x, (uint16_t)(y + t),                                 t, vlen, fg);
    LCD_FillRect(x, (uint16_t)(y + 2U * t + vlen),                     t, vlen, fg);
    (void)bg;
}

void LCD_DrawPercent(uint16_t x, uint16_t y, uint8_t w, uint8_t h, uint8_t t,
                     uint16_t fg, uint16_t bg)
{
    uint8_t  i;
    uint16_t box = (uint16_t)(w / 2U);

    /* 左上小方框 */
    LCD_DrawRect(x, y, box, box, fg);
    /* 右下小方框 */
    LCD_DrawRect((uint16_t)(x + w - box), (uint16_t)(y + h - box), box, box, fg);
    /* 从右上到左下的斜线（沿主对角线走 w 步，宽度 t） */
    for (i = 0U; i < w; i++)
    {
        uint16_t px = (uint16_t)(x + (uint16_t)(w - 1U) - i);
        uint16_t py = (uint16_t)(y + (uint16_t)(((uint32_t)i * (uint32_t)(h - 1U)) / (uint32_t)(w - 1U)));
        LCD_FillRect(px, py, t, t, fg);
    }
    (void)bg;
}
