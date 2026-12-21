#include "stm32f10x.h"
#include "FreeRTOS.h"
#include "task.h"
#include "bsp_lcd.h"
#include "bsp_led.h"
#include "bsp_beep.h"
#include "bsp_key.h"
#include "bsp_usart.h"
#include "bsp_dht11.h"
#include "bsp_tpad.h"
#include "bsp_xpt2046.h"
#include "bsp_mpu6050.h"
#include "bsp_rtc.h"
#include "app_ctrl.h"
#include "app_ui.h"

/* Create a task and stop with a UART message if the heap is too small */
static void app_task_create(TaskFunction_t func, const char *name,
                            uint16_t stack_words, UBaseType_t prio,
                            TaskHandle_t *handle)
{
    if (xTaskCreate(func, name, (configSTACK_DEPTH_TYPE)stack_words, NULL, prio, handle) != pdPASS)
    {
        USART_Printf("[FATAL] task %s not created (heap too small)\r\n", name);
        for (;;)
        {
        }
    }
}

int main(void)
{
    uint8_t      lse_ok;
    uint8_t      mpu_id;
    TaskHandle_t key_task_handle = NULL;

    /* 4 bits pre-emption priority, 0 bits sub-priority (required by FreeRTOS) */
    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_4);

    /* ---- drivers ------------------------------------------------------- */
    USART_Config();                    /* queue + mutex first, then USART1   */
    USART_Printf("\r\n[BOOT] usart ok\r\n");
    LCD_Init();                        /* FSMC, ILI9341, backlight on        */
    USART_Printf("[BOOT] LCD ID = 0x%06X\r\n", (unsigned int)LCD_GetID());
    LED_Init();                        /* 7-colour LED off                   */
    USART_Printf("[INIT] LED ok\r\n");
    BEEP_Init();                       /* buzzer silent                      */
    USART_Printf("[INIT] BEEP ok\r\n");
    lse_ok = RTC_Init();               /* LSE or LSI, releases PC13 (KEY2)   */
    USART_Printf("[INIT] RTC ok (%s)\r\n", (lse_ok != 0u) ? "LSE 32.768kHz" : "LSI fallback");
    DHT11_Init();                      /* PE6 idle high, TIM2 = 1 MHz        */
    USART_Printf("[INIT] DHT11 ok\r\n");
    XPT2046_Init();                    /* keeps its pins defined, never polled */
    USART_Printf("[INIT] XPT2046 ok\r\n");
    TPAD_Init();                       /* calibrates the TPAD baseline       */
    USART_Printf("[INIT] TPAD ok, baseline=%u\r\n", (unsigned int)TPAD_GetBaseline());

    /* MPU6050 on PB8(SCL)/PB9(SDA): wake up, +/-2 g, DLPF, 50 Hz output */
    mpu_id = MPU6050_Init();
    if (mpu_id == 0x68u)
    {
        USART_Printf("[INIT] MPU6050 WHO_AM_I = 0x68, online (50Hz +/-2g)\r\n");
    }
    else if (mpu_id == 0xFFu)
    {
        USART_Printf("[INIT] MPU6050 WHO_AM_I = 0xFF, NO ANSWER - check SCL/SDA/power\r\n");
    }
    else
    {
        USART_Printf("[INIT] MPU6050 WHO_AM_I = 0x%02X, unexpected chip\r\n",
                     (unsigned int)mpu_id);
    }

    APP_StateInit();                   /* power-on state of g_sys            */
    g_sys.mpu_online = (mpu_id == 0x68u) ? 1u : 0u;
    USART_Printf("[INIT] state ok, commands: 1 2 3 4 0\r\n");

    /* ---- tasks --------------------------------------------------------- */
    app_task_create(vTaskLed,  "LED",  APP_TASK_STACK_LED,  APP_PRIO_LED,  NULL);
    app_task_create(vTaskBeep, "BEEP", APP_TASK_STACK_BEEP, APP_PRIO_BEEP, NULL);
    app_task_create(vTaskCmd,  "CMD",  APP_TASK_STACK_CMD,  APP_PRIO_CMD,  NULL);
    app_task_create(vTaskDht,  "DHT",  APP_TASK_STACK_DHT,  APP_PRIO_DHT,  NULL);
    app_task_create(vTaskStep, "STEP", APP_TASK_STACK_STEP, APP_PRIO_STEP, NULL);
    app_task_create(vTaskUi,   "UI",   APP_TASK_STACK_UI,   APP_PRIO_UI,   NULL);
    app_task_create(vTaskKey,  "KEY",  APP_TASK_STACK_KEY,  APP_PRIO_KEY,  &key_task_handle);

    USART_Printf("[INIT] tasks created\r\n");

    /* EXTI interrupts need the key task handle, so they are enabled last */
    KEY_Init(key_task_handle);
    USART_Printf("[INIT] key irq ok, start scheduler\r\n");

    vTaskStartScheduler();

    USART_Printf("[ERR] scheduler returned!\r\n");
    /* Only reached when the heap could not hold the idle task */
    for (;;)
    {
    }
}
