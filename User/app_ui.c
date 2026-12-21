#include "app_ui.h"
#include "app_ctrl.h"
#include "app_step.h"
#include "bsp_lcd.h"
#include "bsp_tpad.h"
#include "bsp_rtc.h"
#include "bsp_usart.h"
#include "FreeRTOS.h"
#include "task.h"

/* -------------------------------------------------------------------------
 * Palette (RGB565)
 * ------------------------------------------------------------------------- */
#define C_BG          RGB565(10, 14, 22)
#define C_PANEL       RGB565(22, 32, 48)
#define C_HEADER      RGB565(14, 58, 110)
#define C_LINE        RGB565(40, 56, 78)
#define C_TEXT        RGB565(235, 240, 245)
#define C_MUTED       RGB565(135, 152, 172)
#define C_ACCENT      RGB565(0, 190, 230)
#define C_AMBER       RGB565(255, 190, 40)
#define C_GREEN       RGB565(60, 220, 120)
#define C_RED         RGB565(255, 90, 90)
#define C_BTN_BG      RGB565(18, 38, 62)
#define C_SW_OFF      RGB565(70, 76, 86)

/* -------------------------------------------------------------------------
 * Layout (240 x 320, y grows downwards)
 * ------------------------------------------------------------------------- */
#define HEADER_H      30u
#define FOOTER_Y      286u
#define FOOTER_H      28u

#define PAGE_COUNT    4u

/* UI task timing: 20 ms loop -> TPAD scan every 20 ms, refresh every 100 ms */
#define UI_LOOP_MS      20u
#define UI_REFRESH_TICKS (100u / UI_LOOP_MS)       /* 5 * 20 ms = 100 ms */

static uint8_t s_page       = 0u;                  /* 0, 1, 2                 */
static uint8_t s_last_bl    = 1u;                  /* backlight state on screen */
static uint8_t s_need_full  = 1u;                  /* full repaint requested  */
static uint8_t s_tick20     = 0u;

/* Shadows of what is currently on the panel; a field is redrawn only when
 * its value changes, which keeps the 100 ms refresh flicker free. */
static uint32_t s_sh_time;
static uint32_t s_sh_date;
static uint32_t s_sh_dht_val;
static uint8_t  s_sh_dht_status;
static uint32_t s_sh_led;
static uint8_t  s_sh_beep;
static uint8_t  s_sh_cmd;
static uint8_t  s_sh_key;
static uint32_t s_sh_steps;
static uint32_t s_sh_cad_act;
static uint8_t  s_sh_mpu;

static void ui_shadow_reset(void)
{
    s_sh_time       = 0xFFFFFFFFu;
    s_sh_date       = 0xFFFFFFFFu;
    s_sh_dht_val    = 0xFFFFFFFFu;
    s_sh_dht_status = 0xFFu;
    s_sh_led        = 0xFFFFFFFFu;
    s_sh_beep       = 0xFFu;
    s_sh_cmd        = 0xFFu;
    s_sh_key        = 0xFFu;
    s_sh_steps      = 0xFFFFFFFFu;
    s_sh_cad_act    = 0xFFFFFFFFu;
    s_sh_mpu        = 0xFFu;
}

/* =========================================================================
 * Common parts: header + footer
 * ========================================================================= */
static void ui_draw_header(void)
{
    char buf[9];

    /* "PAGE n/3" */
    buf[0] = 'P'; buf[1] = 'A'; buf[2] = 'G'; buf[3] = 'E'; buf[4] = ' ';
    buf[5] = (char)('1' + s_page);
    buf[6] = '/'; buf[7] = '4'; buf[8] = '\0';

    LCD_FillRect(0, 0, LCD_WIDTH, HEADER_H, C_HEADER);
    LCD_DrawString(8, 6, "STM32 MONITOR", &font_8x16, C_TEXT, C_HEADER);
    LCD_DrawString((uint16_t)(LCD_WIDTH - 8u - LCD_TextWidth(&font_8x16, buf)), 6,
                   buf, &font_8x16, C_AMBER, C_HEADER);
    /* bottom border + small accent under the title */
    LCD_FillRect(0, HEADER_H, LCD_WIDTH, 2, C_LINE);
    LCD_FillRect(8, HEADER_H - 2, 40, 2, C_ACCENT);
}

static void ui_draw_footer(void)
{
    const char *txt = (s_page == (PAGE_COUNT - 1u)) ? "TPAD: BACK TO PAGE 1" : "TPAD: NEXT PAGE";
    uint16_t    w   = LCD_TextWidth(&font_8x16, txt);

    LCD_FillRect(8, FOOTER_Y, 224, FOOTER_H, C_BTN_BG);
    LCD_DrawRect(8, FOOTER_Y, 224, FOOTER_H, C_ACCENT);
    LCD_DrawString((uint16_t)((LCD_WIDTH - w) / 2u), (uint16_t)(FOOTER_Y + 6u),
                   txt, &font_8x16, C_TEXT, C_BTN_BG);
}

/* =========================================================================
 * PAGE 1 : time + environment (DHT11)
 * ========================================================================= */
static void ui_page1_static(void)
{
    /* content background (between header and footer) */
    LCD_FillRect(0, 32, LCD_WIDTH, FOOTER_Y - 32u, C_BG);

    LCD_FillRect(10, 106, 220, 2, C_LINE);         /* separator below date */
    LCD_FillRect(10, 190, 220, 2, C_LINE);         /* separator above status */

    LCD_DrawString(14, 120, "TEMP", &font_8x16, C_ACCENT, C_BG);
    LCD_DrawString(14, 160, "HUMI", &font_8x16, C_ACCENT, C_BG);
}

static void ui_page1_values(void)
{
    char buf[8];

    LCD_FillRect(100, 110, 136, 36, C_BG);         /* temperature field */
    LCD_FillRect(100, 150, 136, 36, C_BG);         /* humidity field    */

    if (g_sys.dht_has_value != 0u)
    {
        /* temperature: "25.3 C" (6 chars, 16 px each) */
        buf[0] = (char)('0' + (g_sys.dht_temp / 10u) % 10u);
        buf[1] = (char)('0' + (g_sys.dht_temp % 10u));
        buf[2] = '.';
        buf[3] = (char)('0' + (g_sys.dht_temp_dec % 10u));
        buf[4] = ' ';
        buf[5] = 'C';
        buf[6] = '\0';
        LCD_DrawString(104, 112, buf, &font_16x32, C_TEXT, C_BG);

        /* humidity: "48 %RH" */
        buf[0] = (char)('0' + (g_sys.dht_humi / 10u) % 10u);
        buf[1] = (char)('0' + (g_sys.dht_humi % 10u));
        buf[2] = ' ';
        buf[3] = '%';
        buf[4] = 'R';
        buf[5] = 'H';
        buf[6] = '\0';
        LCD_DrawString(104, 152, buf, &font_16x32, C_TEXT, C_BG);
    }
    else
    {
        LCD_DrawString(104, 112, "--.- C", &font_16x32, C_MUTED, C_BG);
        LCD_DrawString(104, 152, "-- %RH", &font_16x32, C_MUTED, C_BG);
    }
}

static void ui_page1_status(void)
{
    const char *st;
    const char *d1;
    const char *d2;
    uint16_t    col;

    switch (g_sys.dht_status)
    {
    case DHT_STATUS_OK:
        st = "OK";  col = C_GREEN;
        d1 = "DHT11 READ OK";
        d2 = "SAMPLED EVERY 1000MS";
        break;
    case DHT_STATUS_ERR:
        st = "ERR"; col = C_RED;
        d1 = "DHT11 NO RESPONSE";
        d2 = "CHECK PE6 / MODULE";
        break;
    default:
        st = "WAIT"; col = C_AMBER;
        d1 = "DHT11 STARTING";
        d2 = "FIRST READ WITHIN 1S";
        break;
    }

    LCD_FillRect(10, 196, 220, 36, C_BG);          /* status word */
    LCD_FillRect(10, 234, 220, 36, C_BG);          /* two text lines */
    LCD_DrawString(14, 198, st, &font_16x32, col, C_BG);
    LCD_DrawString(14, 236, d1, &font_8x16, C_TEXT, C_BG);
    LCD_DrawString(14, 254, d2, &font_8x16, C_MUTED, C_BG);
}

static void ui_refresh_page1(void)
{
    rtc_datetime_t dt;
    char           buf[20];
    uint32_t       key;

    RTC_GetDateTime(&dt);

    /* --- big clock HH:MM:SS, redrawn only when a second changed --- */
    key = ((uint32_t)dt.hour << 16) | ((uint32_t)dt.minute << 8) | (uint32_t)dt.second;
    if (key != s_sh_time)
    {
        s_sh_time = key;
        buf[0] = (char)('0' + (dt.hour / 10u));
        buf[1] = (char)('0' + (dt.hour % 10u));
        buf[2] = ':';
        buf[3] = (char)('0' + (dt.minute / 10u));
        buf[4] = (char)('0' + (dt.minute % 10u));
        buf[5] = ':';
        buf[6] = (char)('0' + (dt.second / 10u));
        buf[7] = (char)('0' + (dt.second % 10u));
        buf[8] = '\0';
        LCD_FillRect(20, 34, 200, 44, C_BG);
        LCD_DrawString(24, 36, buf, &font_24x40, C_TEXT, C_BG);
    }

    /* --- date and weekday, e.g. "2026-12-21 MON" --- */
    key = ((uint32_t)dt.year * 10000u) + ((uint32_t)dt.month * 100u) + (uint32_t)dt.day;
    if (key != s_sh_date)
    {
        static const char wd[7][4] = { "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT" };
        uint8_t w = (dt.weekday < 7u) ? dt.weekday : 0u;

        s_sh_date = key;
        buf[0]  = (char)('0' + (dt.year / 1000u) % 10u);
        buf[1]  = (char)('0' + (dt.year / 100u) % 10u);
        buf[2]  = (char)('0' + (dt.year / 10u) % 10u);
        buf[3]  = (char)('0' + (dt.year % 10u));
        buf[4]  = '-';
        buf[5]  = (char)('0' + (dt.month / 10u));
        buf[6]  = (char)('0' + (dt.month % 10u));
        buf[7]  = '-';
        buf[8]  = (char)('0' + (dt.day / 10u));
        buf[9]  = (char)('0' + (dt.day % 10u));
        buf[10] = ' ';
        buf[11] = wd[w][0];
        buf[12] = wd[w][1];
        buf[13] = wd[w][2];
        buf[14] = '\0';
        LCD_FillRect(24, 82, 192, 20, C_BG);
        LCD_DrawString((uint16_t)((LCD_WIDTH - LCD_TextWidth(&font_8x16, buf)) / 2u), 84,
                       buf, &font_8x16, C_TEXT, C_BG);
    }

    /* --- DHT11 values --- */
    key = ((uint32_t)g_sys.dht_has_value << 31) |
          ((uint32_t)g_sys.dht_temp << 23) |
          ((uint32_t)g_sys.dht_temp_dec << 19) |
          ((uint32_t)g_sys.dht_humi << 12) |
          ((uint32_t)g_sys.dht_humi_dec << 8);
    if (key != s_sh_dht_val)
    {
        s_sh_dht_val = key;
        ui_page1_values();
    }

    /* --- DHT11 status word + explanation --- */
    if (g_sys.dht_status != s_sh_dht_status)
    {
        s_sh_dht_status = g_sys.dht_status;
        ui_page1_status();
    }
}

/* =========================================================================
 * PAGE 2 : system status + board information
 * ========================================================================= */
static void ui_page2_static(void)
{
    static const char labels[7] = { 'R', 'Y', 'G', 'C', 'B', 'P', 'W' };
    uint8_t i;

    LCD_FillRect(0, 32, LCD_WIDTH, FOOTER_Y - 32u, C_BG);

    for (i = 0u; i < 7u; i++)
    {
        char ch[2];
        ch[0] = labels[i];
        ch[1] = '\0';
        LCD_DrawString((uint16_t)(18u + (i * 30u) + 8u), 84, ch, &font_8x16, C_MUTED, C_BG);
    }

    LCD_FillRect(10, 174, 220, 2, C_LINE);
    LCD_DrawString(14, 182, "BOARD INFO", &font_8x16, C_ACCENT, C_BG);

    LCD_DrawString(14, 204, "MCU: STM32F103VET6", &font_8x16, C_TEXT, C_BG);
    LCD_DrawString(14, 222, "LCD: ILI9341 240x320", &font_8x16, C_TEXT, C_BG);
    LCD_DrawString(14, 240, "TOUCH: XPT2046", &font_8x16, C_TEXT, C_BG);
    LCD_DrawString(14, 258, "RTOS: FreeRTOS V11", &font_8x16, C_TEXT, C_BG);
}

static void ui_page2_led(void)
{
    /* R, Y, G, C, B, P, W */
    static const uint16_t swatch[7] =
    {
        RGB565(230, 40, 40),  RGB565(240, 210, 40), RGB565(40, 200, 80),
        RGB565(40, 200, 210), RGB565(40, 90, 230),  RGB565(150, 70, 220),
        RGB565(240, 240, 240)
    };
    uint8_t  on = (g_sys.led_on != 0u) ? 1u : 0u;
    uint8_t  i;

    LCD_FillRect(10, 36, 220, 20, C_BG);
    if (on != 0u)
    {
        LCD_DrawString(14, 38, "LED: ON", &font_8x16, C_GREEN, C_BG);
    }
    else
    {
        LCD_DrawString(14, 38, "LED: OFF", &font_8x16, C_MUTED, C_BG);
    }

    /* colour blocks: 24 x 24 each, 30 px pitch, white frame = current colour */
    LCD_FillRect(14, 56, 212, 28, C_BG);
    for (i = 0u; i < 7u; i++)
    {
        uint16_t x = (uint16_t)(18u + (i * 30u));
        uint16_t fill = (on != 0u) ? swatch[i] : C_SW_OFF;

        if ((on != 0u) && (i == g_sys.led_color))
        {
            LCD_FillRect(x, 58, 24, 24, C_TEXT);       /* white highlight frame */
            LCD_FillRect((uint16_t)(x + 2u), 60, 20, 20, fill);
        }
        else
        {
            LCD_FillRect(x, 58, 24, 24, C_LINE);       /* dim frame */
            LCD_FillRect((uint16_t)(x + 2u), 60, 20, 20, fill);
        }
    }
}

static void ui_page2_beep(void)
{
    LCD_FillRect(10, 110, 220, 20, C_BG);
    if (g_sys.beep_on != 0u)
    {
        LCD_DrawString(14, 112, "BEEP: SOS PLAYING", &font_8x16, C_AMBER, C_BG);
    }
    else
    {
        LCD_DrawString(14, 112, "BEEP: IDLE", &font_8x16, C_MUTED, C_BG);
    }
}

static void ui_page2_cmd(void)
{
    char buf[14];
    uint8_t i = 0u;
    char    c = g_sys.last_cmd;

    /* "CMD : 1" or "CMD : NONE" */
    buf[i++] = 'C'; buf[i++] = 'M'; buf[i++] = 'D'; buf[i++] = ' ';
    buf[i++] = ':'; buf[i++] = ' ';
    if (c == 0)
    {
        buf[i++] = 'N'; buf[i++] = 'O'; buf[i++] = 'N'; buf[i++] = 'E';
    }
    else
    {
        buf[i++] = c;
    }
    buf[i] = '\0';

    LCD_FillRect(10, 130, 220, 20, C_BG);
    LCD_DrawString(14, 132, buf, &font_8x16, C_TEXT, C_BG);
}

static void ui_page2_key(void)
{
    const char *txt;

    switch (g_sys.last_key)
    {
    case KEY_EVT_K1_SHORT: txt = "KEY : K1 SHORT";    break;
    case KEY_EVT_K1_LONG:  txt = "KEY : K1 LONG 1S";  break;
    case KEY_EVT_K2_SHORT: txt = "KEY : K2 SHORT";    break;
    case KEY_EVT_TPAD_TAP: txt = "KEY : TPAD TAP";    break;
    default:               txt = "KEY : NONE";        break;
    }

    LCD_FillRect(10, 150, 220, 20, C_BG);
    LCD_DrawString(14, 152, txt, &font_8x16, C_TEXT, C_BG);
}

static void ui_refresh_page2(void)
{
    uint32_t key;

    key = ((uint32_t)((g_sys.led_on != 0u) ? 1u : 0u) << 8) | (uint32_t)g_sys.led_color;
    if (key != s_sh_led)
    {
        s_sh_led = key;
        ui_page2_led();
    }
    if (g_sys.beep_on != s_sh_beep)
    {
        s_sh_beep = g_sys.beep_on;
        ui_page2_beep();
    }
    if ((uint8_t)g_sys.last_cmd != s_sh_cmd)
    {
        s_sh_cmd = (uint8_t)g_sys.last_cmd;
        ui_page2_cmd();
    }
    if (g_sys.last_key != s_sh_key)
    {
        s_sh_key = g_sys.last_key;
        ui_page2_key();
    }
}

/* =========================================================================
 * PAGE 3 : operation guide (static, drawn only when the page is entered)
 * ========================================================================= */
static void ui_page3_static(void)
{
    static const char *const cmd_key[5]  = { "1", "2", "3", "4", "0" };
    static const char *const cmd_desc[5] = { "LED ON (7 COLORS)", "LED OFF", "SOS BEEP ON",
                                             "BEEP OFF", "ALL OFF" };
    static const char *const key_pre[4]  = { "K1 SHORT", "K1 LONG1S", "K2 SHORT", "TPAD TAP" };
    static const char *const key_suf[4]  = { ": SOS ON/OFF", ": LCD BACKLIGHT",
                                             ": LED 7-COLOR", ": SWITCH PAGE" };
    uint8_t i;

    LCD_FillRect(0, 32, LCD_WIDTH, FOOTER_Y - 32u, C_BG);

    /* --- UART command table --- */
    LCD_FillRect(12, 38, 216, 20, C_PANEL);
    LCD_DrawString(18, 40, "UART CMD  115200 8N1", &font_8x16, C_ACCENT, C_PANEL);

    for (i = 0u; i < 5u; i++)
    {
        uint16_t y = (uint16_t)(66u + (i * 20u));
        LCD_DrawString(20, y, cmd_key[i], &font_8x16, C_AMBER, C_BG);
        LCD_DrawString(44, y, cmd_desc[i], &font_8x16, C_TEXT, C_BG);
    }

    /* --- key / TPAD table --- */
    LCD_FillRect(12, 170, 216, 20, C_PANEL);
    LCD_DrawString(18, 172, "KEYS & TPAD", &font_8x16, C_ACCENT, C_PANEL);

    for (i = 0u; i < 4u; i++)
    {
        uint16_t y = (uint16_t)(194u + (i * 20u));
        LCD_DrawString(18, y, key_pre[i], &font_8x16, C_AMBER, C_BG);
        LCD_DrawString(90, y, key_suf[i], &font_8x16, C_TEXT, C_BG);
    }
}

/* =========================================================================
 * PAGE 4 : pedometer / motion (MPU6050)
 * ========================================================================= */
static void ui_page4_static(void)
{
    LCD_FillRect(0, 32, LCD_WIDTH, FOOTER_Y - 32u, C_BG);

    LCD_DrawString(14, 40, "STEPS", &font_8x16, C_ACCENT, C_BG);
    LCD_FillRect(10, 112, 220, 2, C_LINE);

    LCD_DrawString(14, 122, "CADENCE", &font_8x16, C_ACCENT, C_BG);
    LCD_DrawString(14, 186, "ACTIVITY", &font_8x16, C_ACCENT, C_BG);

    LCD_FillRect(10, 246, 220, 2, C_LINE);
    LCD_DrawString(14, 270, "WALK/RUN TO COUNT STEPS", &font_8x16, C_MUTED, C_BG);
}

static void ui_page4_steps(void)
{
    char     buf[7];
    uint32_t v = g_sys.steps % 1000000u;         /* display 6 digits max */
    uint8_t  i;

    for (i = 0u; i < 6u; i++)
    {
        buf[5u - i] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    buf[6] = '\0';

    LCD_FillRect(44, 58, 152, 44, C_BG);
    LCD_DrawString(48, 60, buf, &font_24x40, C_TEXT, C_BG);   /* 6*24 = 144 px */
}

static void ui_page4_cadence(void)
{
    char     buf[8];
    uint16_t spm = (g_sys.cadence > 999u) ? 999u : g_sys.cadence;

    buf[0] = (char)('0' + (spm / 100u) % 10u);
    buf[1] = (char)('0' + (spm / 10u) % 10u);
    buf[2] = (char)('0' + (spm % 10u));
    buf[3] = ' '; buf[4] = 'S'; buf[5] = 'P'; buf[6] = 'M'; buf[7] = '\0';

    LCD_FillRect(10, 140, 140, 36, C_BG);
    LCD_DrawString(14, 142, buf, &font_16x32, C_TEXT, C_BG);
}

static void ui_page4_activity(void)
{
    const char *txt;
    uint16_t    col;

    switch (g_sys.activity)
    {
    case ACT_WALKING: txt = "WALKING"; col = C_GREEN; break;
    case ACT_RUNNING: txt = "RUNNING"; col = C_RED;   break;
    default:          txt = "STILL";   col = C_MUTED; break;
    }

    LCD_FillRect(10, 204, 160, 36, C_BG);
    LCD_DrawString(14, 206, txt, &font_16x32, col, C_BG);
}

static void ui_page4_mpu(void)
{
    LCD_FillRect(10, 252, 220, 18, C_BG);
    if (g_sys.mpu_online != 0u)
    {
        LCD_DrawString(14, 254, "MPU6050: ONLINE", &font_8x16, C_GREEN, C_BG);
    }
    else
    {
        LCD_DrawString(14, 254, "MPU6050: OFFLINE CHECK PB8/PB9", &font_8x16, C_RED, C_BG);
    }
}

static void ui_refresh_page4(void)
{
    uint32_t key;

    if (g_sys.steps != s_sh_steps)
    {
        s_sh_steps = g_sys.steps;
        ui_page4_steps();
    }

    key = ((uint32_t)g_sys.cadence << 8) | (uint32_t)g_sys.activity;
    if (key != s_sh_cad_act)
    {
        s_sh_cad_act = key;
        ui_page4_cadence();
        ui_page4_activity();
    }

    if (g_sys.mpu_online != s_sh_mpu)
    {
        s_sh_mpu = g_sys.mpu_online;
        ui_page4_mpu();
    }
}

/* =========================================================================
 * Page dispatcher
 * ========================================================================= */
static void ui_refresh_dynamic(void)
{
    if (s_page == 0u)
    {
        ui_refresh_page1();
    }
    else if (s_page == 1u)
    {
        ui_refresh_page2();
    }
    else if (s_page == 3u)
    {
        ui_refresh_page4();
    }
    else
    {
        /* page 3 has no dynamic fields */
    }
}

static void ui_draw_full(void)
{
    LCD_Clear(C_BG);
    ui_draw_header();

    if (s_page == 0u)
    {
        ui_page1_static();
    }
    else if (s_page == 1u)
    {
        ui_page2_static();
    }
    else if (s_page == 3u)
    {
        ui_page4_static();
    }
    else
    {
        ui_page3_static();
    }

    ui_draw_footer();
    ui_shadow_reset();
    ui_refresh_dynamic();                          /* fills in the live values */
}

/* =========================================================================
 * UI task
 * ========================================================================= */
void vTaskUi(void *pvParameters)
{
    TickType_t last = xTaskGetTickCount();

    (void)pvParameters;
    USART_Printf("[UI] task alive\r\n");

    for (;;)
    {
        vTaskDelayUntil(&last, pdMS_TO_TICKS(UI_LOOP_MS));

        /* backlight switched on again -> repaint the current page */
        if (g_sys.backlight_on != s_last_bl)
        {
            s_last_bl = g_sys.backlight_on;
            if (s_last_bl != 0u)
            {
                s_need_full = 1u;
            }
        }

        /* TPAD1: exactly one page step per confirmed tap.  While the backlight
         * is off the key is ignored (the scan still runs so the baseline and
         * debounce state stay in sync). */
        if (TPAD_Scan() != 0u)
        {
            if (g_sys.backlight_on != 0u)
            {
                s_page = (uint8_t)((s_page + 1u) % PAGE_COUNT);
                s_need_full = 1u;
                g_sys.last_key = (uint8_t)KEY_EVT_TPAD_TAP;
                USART_Printf("[KEY] TPAD TAP -> PAGE %u\r\n", (unsigned int)(s_page + 1u));
            }
        }

        if (s_need_full != 0u)
        {
            s_need_full = 0u;
            s_tick20 = 0u;
            USART_Printf("[UI] draw full page %u ...\r\n", (unsigned int)(s_page + 1u));
            ui_draw_full();
            USART_Printf("[UI] draw full page %u done\r\n", (unsigned int)(s_page + 1u));
        }
        else if (g_sys.backlight_on != 0u)
        {
            s_tick20++;
            if (s_tick20 >= UI_REFRESH_TICKS)
            {
                s_tick20 = 0u;
                ui_refresh_dynamic();              /* every 100 ms, changed fields only */
            }
        }
        else
        {
            /* backlight off: no LCD traffic, wait for the light to return */
        }
    }
}
