/**
  ******************************************************************************
  * @file    dht11.c
  * @brief   DHT11 温湿度传感器单总线驱动（STM32F103 标准库）
  *
  * 单总线时序要点：
  *   1. 主机把 DATA 拉低 >=18ms 作为起始信号，再拉高 20~40us；
  *   2. DHT11 应答：先拉低 80us，再拉高 80us；
  *   3. 随后 40 位数据，每一位都是 50us 低电平 + 高电平，
  *      高电平 26~28us 表示 0，70us 表示 1；
  *   4. 第 5 字节 = 前 4 字节之和的低 8 位（校验）。
  *
  * 时序测量：用 Cortex-M3 内核的 DWT 周期计数器（72MHz），1 微秒 = 72 个
  *           时钟周期，不占用任何定时器，也不受 SysTick 配置影响。
  *           读 40 位数据时短暂关闭全局中断（约 4ms），读完后按 DWT 实测
  *           耗时补偿 ms_ticks，保证系统毫秒节拍不丢失。
  ******************************************************************************
  */
#include "dht11.h"

/* 本工程 core_cm3.h 为 CMSIS 1.x，没有 DWT 定义，这里直接按 Cortex-M3 地址映射声明 */
#define DWT_CTRL        (*(volatile uint32_t *)0xE0001000UL)   /* DWT 控制寄存器 */
#define DWT_CYCCNT      (*(volatile uint32_t *)0xE0001004UL)   /* DWT 周期计数器 */
#define DWT_CYCCNTENA   (1UL << 0)                             /* CYCCNT 使能位 */

/* main.c 里的 SysTick 毫秒计数，读完一帧后按实测耗时补偿 */
extern volatile uint32_t ms_ticks;

/* DHT11 时序参数（单位：us 或 ms） */
#define DHT11_START_LOW_MS   20U    /* 起始信号拉低时间，>=18ms */
#define DHT11_START_HIGH_US  30U    /* 起始信号拉高时间，20~40us */
#define DHT11_RESP_US        100U   /* 等待应答的超时时间 */
#define DHT11_BIT_US         80U    /* 等待位开始的超时时间 */
#define DHT11_HIGH_US        100U   /* 等待高电平结束的超时时间 */
#define DHT11_TH_US          40U    /* 0/1 判定阈值：>40us 判 1 */

/* 1 微秒对应的 DWT 周期数（72MHz 下为 72） */
#define US_CYCLES            (SystemCoreClock / 1000000U)

/* ==================== GPIO 动态输入 / 输出切换 ==================== */
/* 单总线协议要求同一根引脚既能推挽输出又能读取电平 */
static void dht11_io_out(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    GPIO_InitStructure.GPIO_Pin   = DHT11_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;   /* 主机驱动总线：推挽输出 */
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(DHT11_PORT, &GPIO_InitStructure);
}

static void dht11_io_in(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    GPIO_InitStructure.GPIO_Pin  = DHT11_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;       /* 上拉输入，配合外部 4.7K */
    GPIO_Init(DHT11_PORT, &GPIO_InitStructure);
}

/* ==================== 微秒延时（DWT 周期计数器） ==================== */
static void dwt_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;     /* 使能 DWT */
    DWT_CYCCNT      = 0U;
    DWT_CTRL       |= DWT_CYCCNTENA;          /* 启动周期计数 */
}

void DHT11_DelayUs(uint32_t us)
{
    uint32_t start = DWT_CYCCNT;
    uint32_t ticks = us * US_CYCLES;

    while ((DWT_CYCCNT - start) < ticks)
    {
    }
}

/* ==================== 初始化 ==================== */
void DHT11_Init(void)
{
    dwt_init();

    RCC_APB2PeriphClockCmd(DHT11_RCC, ENABLE);

    dht11_io_out();
    DHT11_HIGH();                       /* 单总线空闲保持高电平 */
}

/* ==================== 等待总线出现指定电平 ==================== */
/* level: 0/1；timeout_us: 超时时间；返回 0=等到，1=超时 */
static uint8_t dht11_wait_level(uint8_t level, uint32_t timeout_us)
{
    uint32_t start = DWT_CYCCNT;
    uint32_t limit = timeout_us * US_CYCLES;
    BitAction want = (level != 0U) ? Bit_SET : Bit_RESET;

    while (DHT11_READ() != want)
    {
        if ((DWT_CYCCNT - start) > limit)
        {
            return 1U;
        }
    }

    return 0U;
}

/* ==================== 读取一帧 5 字节 ==================== */
uint8_t DHT11_ReadFrame(uint8_t data[5])
{
    uint8_t  i;
    uint8_t  j;
    uint32_t width;
    uint32_t irq_off_start;
    uint32_t irq_off_cycles;
    uint8_t  ret = DHT11_FAIL;

    /* ---- 1. 起始信号：拉低 20ms，再拉高 30us ---- */
    dht11_io_out();
    DHT11_LOW();
    DHT11_DelayUs(DHT11_START_LOW_MS * 1000U);
    DHT11_HIGH();
    DHT11_DelayUs(DHT11_START_HIGH_US);

    /* ---- 2. 切输入，等待 DHT11 应答 ---- */
    dht11_io_in();

    /* 进入时序敏感区：关全局中断，防止 SysTick/USART 打断边沿测量 */
    irq_off_start = DWT_CYCCNT;
    __disable_irq();

    /* 应答：80us 低 -> 80us 高 -> 拉高结束进入数据 */
    if (dht11_wait_level(0U, DHT11_RESP_US) != 0U) goto out;
    if (dht11_wait_level(1U, DHT11_RESP_US) != 0U) goto out;
    if (dht11_wait_level(0U, DHT11_RESP_US) != 0U) goto out;

    /* ---- 3. 逐位读取 40 位 ---- */
    for (i = 0U; i < 5U; i++)
    {
        data[i] = 0U;

        for (j = 0U; j < 8U; j++)
        {
            /* 每位以 50us 低电平开始，等它结束（总线变高） */
            if (dht11_wait_level(1U, DHT11_BIT_US) != 0U) goto out;

            /* 测高电平宽度：26~28us = 0，70us = 1 */
            width = DWT_CYCCNT;
            if (dht11_wait_level(0U, DHT11_HIGH_US) != 0U) goto out;
            width = (DWT_CYCCNT - width) / US_CYCLES;

            data[i] <<= 1;
            if (width >= DHT11_TH_US)
            {
                data[i] |= 1U;
            }
        }
    }

    ret = DHT11_OK;

out:
    __enable_irq();

    /* 按实测关中断时长补偿系统毫秒节拍，保证 SysTick 计时不丢 */
    irq_off_cycles = DWT_CYCCNT - irq_off_start;
    ms_ticks += irq_off_cycles / (US_CYCLES * 1000U);

    return ret;
}

/* ==================== 读取温湿度 ==================== */
/* 返回 DHT11_OK 成功 / DHT11_FAIL 失败；成功时 *temp=温度整数，*humi=湿度整数 */
uint8_t DHT11_ReadData(uint8_t *temp, uint8_t *humi)
{
    uint8_t d[5];

    if (DHT11_ReadFrame(d) != DHT11_OK)
    {
        return DHT11_FAIL;
    }

    /* ---- 4. 校验：第 5 字节 = 前 4 字节之和的低 8 位 ---- */
    if ((uint8_t)(d[0] + d[1] + d[2] + d[3]) != d[4])
    {
        return DHT11_FAIL;
    }

    *humi = d[0];       /* 湿度整数部分（d[1] 为小数，DHT11 固定为 0） */
    *temp = d[2];       /* 温度整数部分（d[3] 为小数，DHT11 固定为 0） */

    return DHT11_OK;
}
