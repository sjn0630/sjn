#ifndef __APP_CTRL_H
#define __APP_CTRL_H

#include "stm32f10x.h"
#include "FreeRTOS.h"
#include "task.h"

/* Stack sizes in FreeRTOS words (1 word = 4 bytes) */
#define APP_TASK_STACK_LED    128u
#define APP_TASK_STACK_BEEP   128u
#define APP_TASK_STACK_KEY    320u
#define APP_TASK_STACK_CMD    320u
#define APP_TASK_STACK_DHT    320u
#define APP_TASK_STACK_UI     448u
#define APP_TASK_STACK_STEP   384u

/* Task priorities (higher number = higher priority) */
#define APP_PRIO_LED          1u
#define APP_PRIO_BEEP         2u
#define APP_PRIO_DHT          2u
#define APP_PRIO_KEY          3u
#define APP_PRIO_CMD          3u
#define APP_PRIO_UI           3u
#define APP_PRIO_STEP         3u

typedef enum
{
    DHT_STATUS_WAIT = 0,       /* no sample yet            */
    DHT_STATUS_OK   = 1,       /* last sample was valid    */
    DHT_STATUS_ERR  = 2        /* last sample failed       */
} dht_status_t;

typedef enum
{
    KEY_EVT_NONE = 0,
    KEY_EVT_K1_SHORT,          /* KEY1 short : SOS beep on/off */
    KEY_EVT_K1_LONG,           /* KEY1 1 s   : LCD backlight   */
    KEY_EVT_K2_SHORT,          /* KEY2 short : 7-colour LED    */
    KEY_EVT_TPAD_TAP           /* TPAD1 tap  : next page       */
} key_event_t;

/* Shared state.  Each field has a single writer task, and aligned 8/16/32-bit
 * loads/stores are atomic on Cortex-M3, so no lock is needed. */
typedef struct
{
    volatile uint8_t  led_on;         /* 1 = 7-colour cycle running            */
    volatile uint8_t  led_color;      /* 0..6, colour currently shown          */
    volatile uint8_t  beep_on;        /* 1 = SOS pattern playing               */
    volatile uint8_t  backlight_on;   /* 1 = LCD backlight on                  */
    volatile uint8_t  dht_status;     /* dht_status_t                          */
    volatile uint8_t  dht_has_value;  /* 1 after the first successful read     */
    volatile uint8_t  dht_temp;       /* temperature, integer part (C)         */
    volatile uint8_t  dht_temp_dec;   /* temperature, decimal digit            */
    volatile uint8_t  dht_humi;       /* humidity, integer part (%RH)          */
    volatile uint8_t  dht_humi_dec;   /* humidity, decimal digit               */
    volatile uint8_t  last_key;       /* key_event_t                           */
    volatile char     last_cmd;       /* last valid UART command, 0 = none     */
    volatile uint8_t  mpu_online;     /* 1 = MPU6050 answered on the I2C bus   */
    volatile uint8_t  activity;       /* step_activity_t: STILL/WALKING/RUNNING */
    volatile uint16_t cadence;        /* steps per minute (SPM), 10 s window   */
    volatile uint32_t steps;          /* total steps since power-on            */
} app_state_t;

extern app_state_t g_sys;

void APP_StateInit(void);

void vTaskLed(void *pvParameters);
void vTaskBeep(void *pvParameters);
void vTaskKey(void *pvParameters);
void vTaskCmd(void *pvParameters);
void vTaskDht(void *pvParameters);
void vTaskStep(void *pvParameters);

#endif /* __APP_CTRL_H */
