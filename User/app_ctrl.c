#include "app_ctrl.h"
#include "bsp_led.h"
#include "bsp_beep.h"
#include "bsp_key.h"
#include "bsp_usart.h"
#include "bsp_dht11.h"
#include "bsp_lcd.h"
#include "bsp_mpu6050.h"
#include "app_step.h"
#include <stdio.h>

app_state_t g_sys;

/* =========================================================================
 * LED task: 7 colours, change every 500 ms while g_sys.led_on == 1
 * ========================================================================= */
#define LED_STEP_MS        20u
#define LED_STEPS_PER_COLOR (500u / LED_STEP_MS)   /* 25 * 20 ms = 500 ms */

void vTaskLed(void *pvParameters)
{
    TickType_t last = xTaskGetTickCount();
    uint8_t    applied = 0u;                       /* pins currently show a colour */
    uint8_t    steps = 0u;

    (void)pvParameters;

    for (;;)
    {
        vTaskDelayUntil(&last, pdMS_TO_TICKS(LED_STEP_MS));

        if (g_sys.led_on == 0u)
        {
            if (applied != 0u)
            {
                LED_AllOff();                      /* react to cmd 2 / 0 within 20 ms */
                applied = 0u;
            }
            steps = 0u;
            continue;
        }

        if (applied == 0u)
        {
            applied = 1u;
            steps = 0u;
            LED_ShowColor(g_sys.led_color);        /* switch on with current colour */
        }
        else
        {
            steps++;
            if (steps >= LED_STEPS_PER_COLOR)
            {
                steps = 0u;
                g_sys.led_color = (uint8_t)((g_sys.led_color + 1u) % LED_COLOR_COUNT);
                LED_ShowColor(g_sys.led_color);
            }
        }
    }
}

/* =========================================================================
 * Buzzer task: Morse SOS state machine
 *   one unit = 150 ms, dot = 1 unit ON, dash = 3 units ON,
 *   gap between symbols = 1 unit OFF, gap between letters = 3 units OFF.
 *   S = . . .   O = - - -   S = . . .
 * ========================================================================= */
#define SOS_UNIT_MS 150u

static const uint16_t s_sos_pattern[] =
{
    /* ON, OFF (ms) */
    150u, 150u,  150u, 150u,  150u, 450u,         /* S : . . .        */
    450u, 150u,  450u, 150u,  450u, 450u,         /* O : - - -        */
    150u, 150u,  150u, 150u,  150u, 1500u         /* S : . . . + pause */
};
#define SOS_PATTERN_LEN (sizeof(s_sos_pattern) / sizeof(s_sos_pattern[0]))

/* Delay in 10 ms pieces so switching SOS off stops the beep almost at once */
static void beep_delay_chunk(uint16_t ms)
{
    while (ms > 0u)
    {
        uint16_t step = (ms > 10u) ? 10u : ms;
        vTaskDelay(pdMS_TO_TICKS(step));
        ms = (uint16_t)(ms - step);
        if (g_sys.beep_on == 0u)
        {
            break;
        }
    }
}

void vTaskBeep(void *pvParameters)
{
    uint8_t idx = 0u;

    (void)pvParameters;
    BEEP_Off();

    for (;;)
    {
        if (g_sys.beep_on == 0u)
        {
            BEEP_Off();
            idx = 0u;
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        /* ON phase: dot or dash */
        BEEP_On();
        beep_delay_chunk(s_sos_pattern[idx]);
        BEEP_Off();
        if (g_sys.beep_on == 0u)
        {
            idx = 0u;
            continue;
        }

        /* OFF phase: gap between symbols / letters */
        beep_delay_chunk(s_sos_pattern[idx + 1u]);

        idx = (uint8_t)(idx + 2u);
        if (idx >= SOS_PATTERN_LEN)
        {
            idx = 0u;
        }
    }
}

/* =========================================================================
 * Key handling: KEY1 (PA0) / KEY2 (PC13), active high, EXTI rising edge
 *   KEY1 short (release < 1 s) : toggle SOS
 *   KEY1 long  (held >= 1 s)   : toggle LCD backlight (short action is then
 *                                suppressed: the two never fire together)
 *   KEY2 short                 : toggle 7-colour LED
 * ========================================================================= */
#define KEY_SCAN_MS      10u
#define KEY_DEBOUNCE     2u       /* two identical 10 ms samples = 20 ms */
#define KEY_LONG_MS      1000u

typedef struct
{
    uint8_t    raw_last;          /* last raw sample                  */
    uint8_t    debounce;          /* consecutive identical samples    */
    uint8_t    stable_down;       /* debounced key is down            */
    uint8_t    long_fired;        /* long action already executed     */
    TickType_t press_tick;        /* tick when the key went down      */
} key_fsm_t;

static void key_action_short(key_id_t id)
{
    if (id == KEY_ID_K1)
    {
        g_sys.beep_on  = (uint8_t)((g_sys.beep_on != 0u) ? 0u : 1u);
        g_sys.last_key = (uint8_t)KEY_EVT_K1_SHORT;
        USART_Printf("[KEY] K1 SHORT -> SOS BEEP %s\r\n", (g_sys.beep_on != 0u) ? "ON" : "OFF");
    }
    else
    {
        uint8_t on = (uint8_t)((g_sys.led_on != 0u) ? 0u : 1u);
        if (on != 0u)
        {
            g_sys.led_color = 0u;                  /* restart the cycle from red */
        }
        g_sys.led_on   = on;
        g_sys.last_key = (uint8_t)KEY_EVT_K2_SHORT;
        USART_Printf("[KEY] K2 SHORT -> LED %s\r\n", (on != 0u) ? "ON" : "OFF");
    }
}

static void key_action_long(key_id_t id)
{
    if (id == KEY_ID_K1)
    {
        uint8_t on = (uint8_t)((g_sys.backlight_on != 0u) ? 0u : 1u);
        g_sys.backlight_on = on;
        LCD_Backlight(on);
        g_sys.last_key = (uint8_t)KEY_EVT_K1_LONG;
        USART_Printf("[KEY] K1 LONG 1S -> LCD BACKLIGHT %s\r\n", (on != 0u) ? "ON" : "OFF");
    }
    /* KEY2 has no long-press action */
}

static void key_fsm_step(key_fsm_t *k, key_id_t id)
{
    uint8_t raw = KEY_ReadRaw(id);

    if (raw != k->raw_last)
    {
        k->raw_last = raw;
        k->debounce = 0u;
        return;                                    /* wait for a stable level */
    }
    if (k->debounce < 3u)
    {
        k->debounce++;
    }
    if (k->debounce < KEY_DEBOUNCE)
    {
        return;
    }

    if ((raw != 0u) && (k->stable_down == 0u))
    {
        /* debounced press */
        k->stable_down = 1u;
        k->long_fired  = 0u;
        k->press_tick  = xTaskGetTickCount();
    }
    else if ((raw == 0u) && (k->stable_down != 0u))
    {
        /* debounced release: short only if the long action did not fire */
        k->stable_down = 0u;
        if (k->long_fired == 0u)
        {
            key_action_short(id);
        }
    }
    else if ((raw != 0u) && (k->stable_down != 0u) && (k->long_fired == 0u))
    {
        if ((TickType_t)(xTaskGetTickCount() - k->press_tick) >= pdMS_TO_TICKS(KEY_LONG_MS))
        {
            k->long_fired = 1u;
            key_action_long(id);
        }
    }
    else
    {
        /* idle */
    }
}

void vTaskKey(void *pvParameters)
{
    key_fsm_t k1 = {0u, 0u, 0u, 0u, 0u};
    key_fsm_t k2 = {0u, 0u, 0u, 0u, 0u};

    (void)pvParameters;

    KEY_EnableIrq();                               /* RTOS is running now: EXTI is safe */

    for (;;)
    {
        /* Woken early by the EXTI handler; the 10 ms timeout keeps sampling */
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(KEY_SCAN_MS));
        key_fsm_step(&k1, KEY_ID_K1);
        key_fsm_step(&k2, KEY_ID_K2);
    }
}

/* =========================================================================
 * UART command task: 1 LED on, 2 LED off, 3 SOS on, 4 beep off, 0 all off
 * ========================================================================= */
void vTaskCmd(void *pvParameters)
{
    char c;

    (void)pvParameters;

    for (;;)
    {
        if (USART_ReceiveChar(&c, portMAX_DELAY) != pdTRUE)
        {
            continue;
        }

        switch (c)
        {
        case '1':
            if (g_sys.led_on == 0u)
            {
                g_sys.led_color = 0u;              /* start from red */
            }
            g_sys.led_on  = 1u;
            g_sys.last_cmd = '1';
            USART_Printf("[CMD] 1 -> LED ON (7 COLORS)\r\n");
            break;

        case '2':
            g_sys.led_on  = 0u;
            g_sys.last_cmd = '2';
            USART_Printf("[CMD] 2 -> LED OFF\r\n");
            break;

        case '3':
            g_sys.beep_on  = 1u;
            g_sys.last_cmd = '3';
            USART_Printf("[CMD] 3 -> SOS BEEP ON\r\n");
            break;

        case '4':
            g_sys.beep_on  = 0u;
            g_sys.last_cmd = '4';
            USART_Printf("[CMD] 4 -> BEEP OFF\r\n");
            break;

        case '0':
            g_sys.led_on  = 0u;
            g_sys.beep_on = 0u;
            g_sys.last_cmd = '0';
            USART_Printf("[CMD] 0 -> ALL OFF\r\n");
            break;

        case '\r':
        case '\n':
            break;                                 /* ignore line endings */

        default:
            USART_Printf("[CMD] unknown command '%c' (use 1 2 3 4 0)\r\n", c);
            break;
        }
    }
}

/* =========================================================================
 * DHT11 task: sample every 1000 ms, print to UART, UI reads g_sys
 * ========================================================================= */
void vTaskDht(void *pvParameters)
{
    dht11_data_t data;
    TickType_t   last;
    uint8_t      ret;

    (void)pvParameters;

    vTaskDelay(pdMS_TO_TICKS(300));                /* sensor settles after power-up */
    last = xTaskGetTickCount();

    for (;;)
    {
        ret = DHT11_Read(&data);
        if (ret == DHT11_OK)
        {
            g_sys.dht_temp     = data.temp_int;
            g_sys.dht_temp_dec = (data.temp_dec > 9u) ? 0u : data.temp_dec;
            g_sys.dht_humi     = data.humi_int;
            g_sys.dht_humi_dec = (data.humi_dec > 9u) ? 0u : data.humi_dec;
            g_sys.dht_has_value = 1u;
            g_sys.dht_status   = (uint8_t)DHT_STATUS_OK;
            USART_Printf("[DHT11] T=%u.%u C  H=%u.%u %%RH  status=OK\r\n",
                         (unsigned int)g_sys.dht_temp, (unsigned int)g_sys.dht_temp_dec,
                         (unsigned int)g_sys.dht_humi, (unsigned int)g_sys.dht_humi_dec);
        }
        else
        {
            g_sys.dht_status = (uint8_t)DHT_STATUS_ERR;
            USART_Printf("[DHT11] read failed (code %u)  status=ERR\r\n", (unsigned int)ret);
        }

        vTaskDelayUntil(&last, pdMS_TO_TICKS(1000));
    }
}

/* =========================================================================
 * Step task: samples the MPU6050 at 50 Hz, runs the pedometer algorithm,
 * and prints the fixed [DATA] line once per second.
 * ========================================================================= */
static uint32_t app_now_ms(void)
{
    /* configTICK_RATE_HZ = 1000 -> 1 tick = 1 ms */
    return (uint32_t)xTaskGetTickCount() * (uint32_t)portTICK_PERIOD_MS;
}

static const char *app_activity_str(uint8_t activity)
{
    switch (activity)
    {
    case ACT_WALKING: return "WALKING";
    case ACT_RUNNING: return "RUNNING";
    default:          return "STILL";
    }
}

void vTaskStep(void *pvParameters)
{
    TickType_t last = xTaskGetTickCount();
    uint32_t   last_print;
    int16_t    ax;
    int16_t    ay;
    int16_t    az;
    uint16_t   spm;

    (void)pvParameters;

#if (MPU_USE_INT != 0)
    /* optional: MPU6050 INT pin (PB6) wakes this task on every new sample */
    MPU6050_ConfigDataReadyInt(xTaskGetCurrentTaskHandle());
#endif

    StepAlgo_Init(app_now_ms());
    last_print = app_now_ms();

    for (;;)
    {
#if (MPU_USE_INT != 0)
        /* woken by the INT pin; the 100 ms timeout is a polling fallback
         * in case the interrupt line gets disconnected */
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));
#else
        vTaskDelayUntil(&last, pdMS_TO_TICKS(STEP_SAMPLE_MS));   /* 50 Hz */
#endif

        if ((g_sys.mpu_online != 0u) &&
            (MPU6050_ReadAccelMg(&ax, &ay, &az) == 0u))
        {
            StepAlgo_Feed(ax, ay, az, app_now_ms());
        }

        /* fixed [DATA] report once per second */
        if ((app_now_ms() - last_print) >= 1000u)
        {
            last_print     = app_now_ms();
            g_sys.steps    = StepAlgo_GetSteps();
            spm            = StepAlgo_GetCadence(app_now_ms());
            g_sys.cadence  = spm;
            g_sys.activity = StepAlgo_GetActivity(spm);

            USART_Printf("[DATA] Temp=%u.%u C  Humi=%u.%u %%RH  Steps=%06lu  Cadence=%03uSPM  Activity=%s  MPU=%s\r\n",
                         (unsigned int)g_sys.dht_temp, (unsigned int)g_sys.dht_temp_dec,
                         (unsigned int)g_sys.dht_humi, (unsigned int)g_sys.dht_humi_dec,
                         (unsigned long)g_sys.steps,
                         (unsigned int)g_sys.cadence,
                         app_activity_str(g_sys.activity),
                         (g_sys.mpu_online != 0u) ? "ONLINE" : "OFFLINE");
        }
    }
}

/* =========================================================================
 * Power-on defaults
 * ========================================================================= */
void APP_StateInit(void)
{
    g_sys.led_on        = 0u;
    g_sys.led_color     = 0u;
    g_sys.beep_on       = 0u;
    g_sys.backlight_on  = 1u;                      /* LCD_Init() turned it on */
    g_sys.dht_status    = (uint8_t)DHT_STATUS_WAIT;
    g_sys.dht_has_value = 0u;
    g_sys.dht_temp      = 0u;
    g_sys.dht_temp_dec  = 0u;
    g_sys.dht_humi      = 0u;
    g_sys.dht_humi_dec  = 0u;
    g_sys.last_key      = (uint8_t)KEY_EVT_NONE;
    g_sys.last_cmd      = 0;
    g_sys.mpu_online    = 0u;                      /* set by main after init  */
    g_sys.activity      = (uint8_t)ACT_STILL;
    g_sys.cadence       = 0u;
    g_sys.steps         = 0u;
}
