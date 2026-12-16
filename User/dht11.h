/**
  ******************************************************************************
  * @file    dht11.h
  * @brief   DHT11 温湿度传感器单总线驱动（STM32F103 标准库）
  *
  * 硬件连接（《野火_指南者原理图_2020-05-06.pdf》第 3 页 DHT11/DS18B20 接口）：
  *   DATA -> PE6，R20 4.7K 上拉到 3V3（板载）
  *
  * 返回值约定：DHT11_OK = 0 读取成功，DHT11_FAIL = 1 读取失败
  ******************************************************************************
  */
#ifndef __DHT11_H
#define __DHT11_H

#include "stm32f10x.h"

/* ---- 硬件配置：数据脚 PE6 ---- */
#define DHT11_PORT      GPIOE
#define DHT11_PIN       GPIO_Pin_6
#define DHT11_RCC       RCC_APB2Periph_GPIOE

#define DHT11_HIGH()    GPIO_SetBits(DHT11_PORT, DHT11_PIN)
#define DHT11_LOW()     GPIO_ResetBits(DHT11_PORT, DHT11_PIN)
#define DHT11_READ()    GPIO_ReadInputDataBit(DHT11_PORT, DHT11_PIN)

/* ---- 返回值 ---- */
#define DHT11_OK        0U      /* 读取成功 */
#define DHT11_FAIL      1U      /* 读取失败：无应答 / 超时 / 校验错误 */

void    DHT11_Init(void);
void    DHT11_DelayUs(uint32_t us);
uint8_t DHT11_ReadFrame(uint8_t data[5]);
uint8_t DHT11_ReadData(uint8_t *temp, uint8_t *humi);

#endif /* __DHT11_H */
