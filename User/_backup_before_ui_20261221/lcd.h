/**
  ******************************************************************************
  * @file    lcd.h
  * @brief   3.2 寸 ILI9341 液晶驱动接口（240x320，FSMC 16 位 8080 并口）
  *
  * 硬件连接（依据野火指南者原理图“液晶接口”部分）：
  *   FSMC_D0~D15 : PD14 PD15 PD0 PD1 PE7~PE15 PD8 PD9 PD10
  *   CS  -> PD7  (FSMC_NE1)
  *   RD  -> PD4  (FSMC_NOE)
  *   WR  -> PD5  (FSMC_NWE)
  *   RS  -> PD11 (FSMC_A16) => 命令地址 0x60000000，数据地址 0x60020000
  *   RST -> PE1，BL（背光）-> PD12，低电平点亮
  *
  * FSMC 配置（按用户要求）：NOR / 16 位 / 模式 B / 扩展模式关闭
  *   ADDSET = 1，DATAST = 4
  * 显示方向：MADCTL = 0x88（不要用 0xC8，否则文字镜像）
  * 不依赖 emWin，直接 ILI9341_SetWindow() 写显存。
  ******************************************************************************
  */
#ifndef __LCD_H
#define __LCD_H

#include "stm32f10x.h"

#define LCD_WIDTH       240U
#define LCD_HEIGHT      320U

/* ---- 常用颜色（RGB565） ---- */
#define LCD_BLACK       0x0000U
#define LCD_WHITE       0xFFFFU
#define LCD_GREY        0x7BEFU
#define LCD_DARKGREY    0x4208U
#define LCD_RED         0xF800U
#define LCD_YELLOW      0xFFE0U
#define LCD_GREEN       0x07E0U
#define LCD_CYAN        0x07FFU
#define LCD_BLUE        0x001FU
#define LCD_MAGENTA     0xF81FU
#define LCD_NAVY        0x000FU

void    LCD_Init(void);                 /* FSMC + GPIO + ILI9341 初始化 */
void    LCD_BacklightOn(void);          /* 背光开（PD12 低电平） */
void    LCD_BacklightOff(void);         /* 背光关 */
uint8_t LCD_BacklightState(void);       /* 1=开 0=关 */

void    LCD_SetWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);
void    LCD_Clear(uint16_t color);
void    LCD_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void    LCD_DrawRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void    LCD_DrawPixel(uint16_t x, uint16_t y, uint16_t color);

/* 8x16 点阵字符（font816.c，字符坐标 = 左上角） */
void    LCD_DrawChar(uint16_t x, uint16_t y, char ch, uint16_t fg, uint16_t bg);
void    LCD_DrawString(uint16_t x, uint16_t y, const char *str, uint16_t fg, uint16_t bg);

/* 七段数码管风格大数字：w/h 为数字外形尺寸，t 为笔段粗细 */
void    LCD_Draw7Seg(uint16_t x, uint16_t y, uint8_t w, uint8_t h, uint8_t t,
                     uint8_t digit, uint16_t fg, uint16_t bg);
void    LCD_DrawColon(uint16_t x, uint16_t y, uint8_t h, uint8_t t,
                      uint16_t fg, uint16_t bg);
/* 用七段拼出的字母 C（a+d+e+f 段），给温度单位用 */
void    LCD_Draw7SegC(uint16_t x, uint16_t y, uint8_t w, uint8_t h, uint8_t t,
                      uint16_t fg, uint16_t bg);
/* 百分号：两个小方框 + 一条斜线（配大数字用） */
void    LCD_DrawPercent(uint16_t x, uint16_t y, uint8_t w, uint8_t h, uint8_t t,
                        uint16_t fg, uint16_t bg);

#endif /* __LCD_H */
