/**
  ******************************************************************************
  * @file    tpad.h
  * @brief   板载电容触摸按键 TPAD1 驱动接口（PA1 / TIM5_CH2 输入捕获）
  ******************************************************************************
  */
#ifndef __TPAD_H
#define __TPAD_H

#include "stm32f10x.h"

void     TPAD_Init(void);       /* 初始化 TIM5_CH2 输入捕获并校准基准 */
uint16_t TPAD_ReadRaw(void);    /* 读一次原始捕获值 */
uint8_t  TPAD_ScanTap(void);    /* 扫描：每次轻触返回一次 1，按住不连发 */

#endif /* __TPAD_H */
