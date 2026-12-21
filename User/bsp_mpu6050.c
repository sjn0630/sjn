#include "bsp_mpu6050.h"
#include "stm32f10x.h"

/* -------------------------------------------------------------------------
 * Bit-banged I2C master on PB8 (SCL) / PB9 (SDA).
 * Both pins are open-drain outputs; the GY-521 module already carries
 * pull-up resistors to 3.3 V, so no external resistors are needed.
 * Writing 1 releases the line (pulled high), writing 0 pulls it low.
 * ------------------------------------------------------------------------- */
#define I2C_PORT     GPIOB
#define I2C_SCL      GPIO_Pin_8
#define I2C_SDA      GPIO_Pin_9

static void i2c_delay(void)
{
    volatile uint16_t i = 40u;                 /* ~5 us -> bus ~100 kHz */
    while (i-- > 0u)
    {
        __NOP();
    }
}

static void scl_high(void)  { GPIO_SetBits(I2C_PORT, I2C_SCL);   }
static void scl_low(void)   { GPIO_ResetBits(I2C_PORT, I2C_SCL); }
static void sda_high(void)  { GPIO_SetBits(I2C_PORT, I2C_SDA);   }
static void sda_low(void)   { GPIO_ResetBits(I2C_PORT, I2C_SDA); }
static uint8_t sda_read(void) { return GPIO_ReadInputDataBit(I2C_PORT, I2C_SDA); }

static void i2c_start(void)
{
    sda_high();
    scl_high();
    i2c_delay();
    sda_low();                                 /* SDA falls while SCL high */
    i2c_delay();
    scl_low();
    i2c_delay();
}

static void i2c_stop(void)
{
    sda_low();
    scl_high();
    i2c_delay();
    sda_high();                                /* SDA rises while SCL high */
    i2c_delay();
}

/* 0 = the slave pulled SDA low (ACK), 1 = nobody answered (NACK) */
static uint8_t i2c_write_byte(uint8_t data)
{
    uint8_t i;
    uint8_t ack;

    for (i = 0u; i < 8u; i++)
    {
        if ((data & 0x80u) != 0u)
        {
            sda_high();
        }
        else
        {
            sda_low();
        }
        scl_high();
        i2c_delay();
        scl_low();
        i2c_delay();
        data = (uint8_t)(data << 1);
    }

    sda_high();                                /* release SDA for the ACK  */
    i2c_delay();
    scl_high();
    i2c_delay();
    ack = sda_read();
    scl_low();
    i2c_delay();
    return ack;
}

static uint8_t i2c_read_byte(uint8_t send_ack)
{
    uint8_t i;
    uint8_t data = 0u;

    sda_high();                                /* release SDA to the slave */
    for (i = 0u; i < 8u; i++)
    {
        data = (uint8_t)(data << 1);
        scl_high();
        i2c_delay();
        if (sda_read() != 0u)
        {
            data |= 0x01u;
        }
        scl_low();
        i2c_delay();
    }

    if (send_ack != 0u)
    {
        sda_low();                             /* ACK: more bytes wanted   */
    }
    else
    {
        sda_high();                            /* NACK: this was the last  */
    }
    scl_high();
    i2c_delay();
    scl_low();
    i2c_delay();
    sda_high();
    return data;
}

void MPU6050_InitPins(void)
{
    GPIO_InitTypeDef gpio;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);
    gpio.GPIO_Pin   = I2C_SCL | I2C_SDA;
    gpio.GPIO_Mode  = GPIO_Mode_Out_OD;        /* open drain, module pulls up */
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(I2C_PORT, &gpio);
    GPIO_SetBits(I2C_PORT, I2C_SCL | I2C_SDA); /* bus idle = both lines high */
}

uint8_t MPU6050_ReadReg(uint8_t reg)
{
    uint8_t value;

    i2c_start();
    if (i2c_write_byte((uint8_t)(MPU6050_ADDR << 1)) != 0u)   /* address + W */
    {
        i2c_stop();
        return 0xFFu;                            /* no ACK: wiring / power ? */
    }
    (void)i2c_write_byte(reg);
    i2c_start();                                 /* repeated start           */
    (void)i2c_write_byte((uint8_t)((MPU6050_ADDR << 1) | 0x01u)); /* addr + R */
    value = i2c_read_byte(0u);                   /* NACK after the last byte */
    i2c_stop();
    return value;
}

void MPU6050_WriteReg(uint8_t reg, uint8_t value)
{
    i2c_start();
    (void)i2c_write_byte((uint8_t)(MPU6050_ADDR << 1));
    (void)i2c_write_byte(reg);
    (void)i2c_write_byte(value);
    i2c_stop();
}

uint8_t MPU6050_SelfTest(void)
{
    uint8_t id;

    MPU6050_InitPins();
    id = MPU6050_ReadReg(MPU6050_REG_WHO_AM_I);
    if (id == MPU6050_ADDR)                      /* genuine MPU6050 answers 0x68 */
    {
        MPU6050_WriteReg(MPU6050_REG_PWR_MGMT_1, 0x00u);  /* leave sleep mode */
    }
    return id;
}

/* -------------------------------------------------------------------------
 * Burst read of len consecutive registers starting at reg.
 * returns 0 on success, 1 when the slave does not ACK.
 * ------------------------------------------------------------------------- */
uint8_t MPU6050_ReadRegs(uint8_t reg, uint8_t *buf, uint8_t len)
{
    uint8_t i;

    i2c_start();
    if (i2c_write_byte((uint8_t)(MPU6050_ADDR << 1)) != 0u)
    {
        i2c_stop();
        return 1u;
    }
    if (i2c_write_byte(reg) != 0u)
    {
        i2c_stop();
        return 1u;
    }
    i2c_start();                                          /* repeated start */
    if (i2c_write_byte((uint8_t)((MPU6050_ADDR << 1) | 0x01u)) != 0u)
    {
        i2c_stop();
        return 1u;
    }
    for (i = 0u; i < len; i++)
    {
        buf[i] = i2c_read_byte((uint8_t)((i + 1u < len) ? 1u : 0u)); /* NACK last */
    }
    i2c_stop();
    return 0u;
}

uint8_t MPU6050_Init(void)
{
    uint8_t          id;
    volatile uint32_t d;

    MPU6050_InitPins();
    id = MPU6050_ReadReg(MPU6050_REG_WHO_AM_I);
    if (id != MPU6050_ADDR)
    {
        return id;                                /* sensor not on the bus */
    }

    MPU6050_WriteReg(MPU6050_REG_PWR_MGMT_1, 0x01u);   /* clock = gyro X PLL */
    for (d = 0u; d < 720000u; d++)                     /* ~10 ms settle      */
    {
        __NOP();
    }
    MPU6050_WriteReg(MPU6050_REG_CONFIG,       0x03u); /* DLPF: accel 44 Hz  */
    MPU6050_WriteReg(MPU6050_REG_ACCEL_CONFIG, 0x00u); /* accel range +/-2 g */
    MPU6050_WriteReg(MPU6050_REG_SMPLRT_DIV,   19u);   /* 1kHz/(1+19) = 50Hz */
    return id;
}

/* +/-2 g range -> 16384 LSB per g */
static int16_t raw_to_mg(int16_t raw)
{
    return (int16_t)(((int32_t)raw * 1000) / 16384);
}

uint8_t MPU6050_ReadAccelMg(int16_t *ax_mg, int16_t *ay_mg, int16_t *az_mg)
{
    uint8_t buf[6];

    if (MPU6050_ReadRegs(MPU6050_REG_ACCEL_XOUT_H, buf, 6u) != 0u)
    {
        return 1u;
    }
    *ax_mg = raw_to_mg((int16_t)(((uint16_t)buf[0] << 8) | buf[1]));
    *ay_mg = raw_to_mg((int16_t)(((uint16_t)buf[2] << 8) | buf[3]));
    *az_mg = raw_to_mg((int16_t)(((uint16_t)buf[4] << 8) | buf[5]));
    return 0u;
}

/* -------------------------------------------------------------------------
 * Optional: MPU6050 INT pin (data-ready) wired to PB6.
 * Only compiled when MPU_USE_INT = 1 in bsp_mpu6050.h.
 * INT pin: active-high push-pull, pulse mode; reading the accel registers
 * clears the interrupt automatically (INT_RD_CLEAR).
 * ------------------------------------------------------------------------- */
#if (MPU_USE_INT != 0)
static TaskHandle_t s_mpu_task = NULL;

void MPU6050_ConfigDataReadyInt(TaskHandle_t notify_task)
{
    GPIO_InitTypeDef gpio;
    EXTI_InitTypeDef exti;
    NVIC_InitTypeDef nvic;

    s_mpu_task = notify_task;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB | RCC_APB2Periph_AFIO, ENABLE);
    gpio.GPIO_Pin   = GPIO_Pin_6;              /* PB6 <- MPU6050 INT        */
    gpio.GPIO_Mode  = GPIO_Mode_IPD;           /* pull-down: INT idles low  */
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &gpio);

    GPIO_EXTILineConfig(GPIO_PortSourceGPIOB, GPIO_PinSource6);
    exti.EXTI_Line    = EXTI_Line6;
    exti.EXTI_Mode    = EXTI_Mode_Interrupt;
    exti.EXTI_Trigger = EXTI_Trigger_Rising;
    exti.EXTI_LineCmd = ENABLE;
    EXTI_Init(&exti);

    /* priority 6 >= 5: safe to call FreeRTOS FromISR APIs */
    nvic.NVIC_IRQChannel                   = EXTI9_5_IRQn;
    nvic.NVIC_IRQChannelPreemptionPriority = 6;
    nvic.NVIC_IRQChannelSubPriority        = 0;
    nvic.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&nvic);

    MPU6050_WriteReg(MPU6050_REG_INT_PIN_CFG, 0x10u);  /* INT_RD_CLEAR      */
    MPU6050_WriteReg(MPU6050_REG_INT_ENABLE,  0x01u);  /* RAW_RDY_EN        */
}

void EXTI9_5_IRQHandler(void)
{
    if (EXTI_GetITStatus(EXTI_Line6) != RESET)
    {
        BaseType_t higher_prio_woken = pdFALSE;

        EXTI_ClearITPendingBit(EXTI_Line6);
        if (s_mpu_task != NULL)
        {
            vTaskNotifyGiveFromISR(s_mpu_task, &higher_prio_woken);
            portYIELD_FROM_ISR(higher_prio_woken);
        }
    }
}
#endif /* MPU_USE_INT */
