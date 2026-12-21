#ifndef __BSP_DHT11_H
#define __BSP_DHT11_H

#include "stm32f10x.h"

/* DHT11 temperature / humidity sensor on PE6 (single-wire, 20 ms start pulse) */
#define DHT11_OK            0u
#define DHT11_ERR_TIMEOUT   1u
#define DHT11_ERR_CHECKSUM  2u

typedef struct
{
    uint8_t humi_int;      /* humidity integer part, %RH   */
    uint8_t humi_dec;      /* humidity decimal digit (0-9) */
    uint8_t temp_int;      /* temperature integer, Celsius */
    uint8_t temp_dec;      /* temperature decimal digit    */
} dht11_data_t;

void    DHT11_Init(void);
uint8_t DHT11_Read(dht11_data_t *out);

#endif /* __BSP_DHT11_H */
