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
