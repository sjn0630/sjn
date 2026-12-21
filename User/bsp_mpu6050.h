#ifndef __BSP_MPU6050_H
#define __BSP_MPU6050_H

#include <stdint.h>

/* MPU6050 (GY-521) on PB8 = SCL, PB9 = SDA.
 * I2C is bit-banged in software, so the pins only need to be GPIOs
 * (they are also the hardware I2C1 remap pins, so the wiring works
 * for hardware I2C later if you want it).
 * AD0 tied to GND -> 7-bit slave address 0x68. */

#define MPU6050_ADDR              0x68u

/* register map (only the ones this project uses) */
#define MPU6050_REG_SMPLRT_DIV    0x19u   /* sample rate divider            */
#define MPU6050_REG_CONFIG        0x1Au   /* DLPF low-pass filter           */
#define MPU6050_REG_GYRO_CONFIG   0x1Bu
#define MPU6050_REG_ACCEL_CONFIG  0x1Cu
#define MPU6050_REG_INT_PIN_CFG   0x37u
#define MPU6050_REG_INT_ENABLE    0x38u
#define MPU6050_REG_ACCEL_XOUT_H  0x3Bu   /* 6 bytes: AXH AXL AYH AYL AZH AZL */
#define MPU6050_REG_PWR_MGMT_1    0x6Bu
#define MPU6050_REG_WHO_AM_I      0x75u

/* 1 = the MPU6050 INT pin (wire it to PB6) triggers every sample read,
 *       the step task is woken by EXTI instead of polling;
 * 0 = plain 50 Hz polling from the step task (default, nothing to wire). */
#ifndef MPU_USE_INT
#define MPU_USE_INT  0
#endif

#if (MPU_USE_INT != 0)
#include "FreeRTOS.h"
#include "task.h"
void    MPU6050_ConfigDataReadyInt(TaskHandle_t notify_task);
#endif

void    MPU6050_InitPins(void);

/* basic I2C primitives (do not change: other code depends on them) */
uint8_t MPU6050_ReadReg(uint8_t reg);
uint8_t MPU6050_ReadRegs(uint8_t reg, uint8_t *buf, uint8_t len);
void    MPU6050_WriteReg(uint8_t reg, uint8_t value);

uint8_t MPU6050_SelfTest(void);          /* returns WHO_AM_I; 0x68 = wiring OK */

/* full setup for the pedometer: wake up, +/-2 g, DLPF 44 Hz, 50 Hz output.
 * returns WHO_AM_I; 0x68 = sensor online. */
uint8_t MPU6050_Init(void);

/* read the 3-axis acceleration, converted to milli-g (1000 mg = 1 g).
 * returns 0 on success, 1 on I2C error. */
uint8_t MPU6050_ReadAccelMg(int16_t *ax_mg, int16_t *ay_mg, int16_t *az_mg);

#endif /* __BSP_MPU6050_H */
