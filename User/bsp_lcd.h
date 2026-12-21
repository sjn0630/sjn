#ifndef __BSP_LCD_H
#define __BSP_LCD_H

#include "stm32f10x.h"
#include "bsp_font.h"

/* Panel resolution in portrait orientation */
#define LCD_WIDTH    240u
#define LCD_HEIGHT   320u

/* 16-bit RGB565 colour helper: RGB565(255, 0, 0) = pure red */
#define RGB565(r, g, b)   ((uint16_t)((((r) & 0xF8u) << 8) | (((g) & 0xFCu) << 3) | ((b) >> 3)))

/* FSMC addresses of the LCD: A16 (PD11) is wired to the RS (command/data) pin.
 * 0x60000000 -> RS = 0 (command), 0x60020000 -> RS = 1 (data). */
#define FSMC_LCD_CMD_ADDR    ((uint32_t)0x60000000u)
#define FSMC_LCD_DATA_ADDR   ((uint32_t)0x60020000u)

void     LCD_Init(void);
uint32_t LCD_ReadID(void);
uint32_t LCD_GetID(void);
void     LCD_Backlight(uint8_t on);

void     ILI9341_SetWindow(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2);

void     LCD_Clear(uint16_t color);
void     LCD_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void     LCD_DrawRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void     LCD_DrawHLine(uint16_t x, uint16_t y, uint16_t w, uint16_t color);
void     LCD_DrawVLine(uint16_t x, uint16_t y, uint16_t h, uint16_t color);

uint16_t LCD_TextWidth(const lcd_font_t *font, const char *str);
void     LCD_DrawChar(uint16_t x, uint16_t y, char ch, const lcd_font_t *font,
                      uint16_t fg, uint16_t bg);
void     LCD_DrawString(uint16_t x, uint16_t y, const char *str, const lcd_font_t *font,
                        uint16_t fg, uint16_t bg);

#endif /* __BSP_LCD_H */
