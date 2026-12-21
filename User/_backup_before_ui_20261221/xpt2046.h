/**
  ******************************************************************************
  * @file    xpt2046.h
  * @brief   液晶电阻触摸 XPT2046 驱动接口
  *          说明：触摸屏翻页已停用（容易误触发），本文件仅保留驱动，
  *          不在任何任务里轮询；页面切换只用 TPAD1 电容按键。
  *
  * 引脚（原理图“液晶接口”）：CS=PD13  CLK=PE0  DIN=PE2  DOUT=PE3  PENIRQ=PE4
  ******************************************************************************
  */
#ifndef __XPT2046_H
#define __XPT2046_H

#include "stm32f10x.h"

#define XPT2046_CMD_X   0x90U     /* X 通道 */
#define XPT2046_CMD_Y   0xD0U     /* Y 通道 */

void     XPT2046_Init(void);                  /* GPIO 初始化 */
uint8_t  XPT2046_PenDown(void);               /* 1=有按压（PENIRQ 低） */
uint16_t XPT2046_ReadADC(uint8_t cmd);        /* 读一路 12 位 ADC */

#endif /* __XPT2046_H */
