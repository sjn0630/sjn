#ifndef __BSP_MPU6050_H
#define __BSP_MPU6050_H

#include <stdint.h>

/* MPU6050 (GY-521) on PB8 = SCL, PB9 = SDA.
 * I2C is bit-banged in software, so the pins only need to be GPIOs
 * (they are also the hardware I2C1 remap pins, so the wiring works
 * for hardware I2C later if you want it).
 * AD0 tied to GND -> 7-bit slave address 0x68. */

#define MPU6050_ADDR              0x68u
#define MPU6050_REG_PWR_MGMT_1    0x6Bu
#define MPU6050_REG_WHO_AM_I      0x75u
#define MPU6050_REG_ACCEL_XOUT_H  0x3Bu

void    MPU6050_InitPins(void);
uint8_t MPU6050_ReadReg(uint8_t reg);
void    MPU6050_WriteReg(uint8_t reg, uint8_t value);
uint8_t MPU6050_SelfTest(void);        /* returns WHO_AM_I; 0x68 = wiring OK */

#endif /* __BSP_MPU6050_H */
