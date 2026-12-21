#ifndef __BSP_XPT2046_H
#define __BSP_XPT2046_H

#include "stm32f10x.h"

/* Resistive touch controller XPT2046 (bit-banged SPI):
 *   CS = PD13, CLK = PE0, DIN = PE2, DOUT = PE3, PENIRQ = PE4
 *
 * NOTE: the page switching of this project uses the capacitive key TPAD1.
 * This driver is kept for reference / optional use and is NOT polled by the
 * UI task (polling it was the source of false page flips). */
void     XPT2046_Init(void);
uint16_t XPT2046_ReadAD(uint8_t cmd);
uint8_t  XPT2046_ReadTouch(uint16_t *x, uint16_t *y);   /* 1 = pressed */

#endif /* __BSP_XPT2046_H */
