#include "app_step.h"
#include <math.h>

/* =========================================================================
 * 动态阈值计步算法（只依赖 3 轴加速度幅值，不用陀螺仪）
 *
 * 思路（大白话）：
 *   1. 人走路/跑步时，合加速度 |a| 会围着 1g 上下周期波动，一步一个峰；
 *   2. 用"动态最大值/动态最小值"跟踪这个波动范围，阈值取两者中点，
 *      传感器戴正戴反、静止时偏置多少都不影响；
 *   3. 幅值从阈值下方重新上穿（阈值+迟滞）并且距上一步超过最小间隔，
 *      才记一步 —— 抖一下、坐车颠一下都不会误计；
 *   4. 步频 = 最近 10 秒滑窗内的步数 x 6 (SPM)。
 * ========================================================================= */

static uint32_t s_steps;                    /* 总步数                        */
static uint32_t s_last_step_ms;             /* 上一步发生的时刻              */
static uint32_t s_ts[STEP_TS_LEN];          /* 最近若干步的时间戳（环形）    */
static uint8_t  s_ts_head;                  /* 环形缓冲写指针                */

static float    s_avg;                      /* 幅值滑动平均（≈重力基线 1g）  */
static float    s_dyn_max;                  /* 动态最大值                    */
static float    s_dyn_min;                  /* 动态最小值                    */
static uint8_t  s_armed;                    /* 1 = 幅值已回落，允许记下一步  */

void StepAlgo_Init(uint32_t now_ms)
{
    uint8_t i;

    (void)now_ms;
    s_steps        = 0u;
    s_last_step_ms = 0u;
    s_ts_head      = 0u;
    s_avg          = 1000.0f;                 /* 静止时合加速度约等于 1g      */
    s_dyn_max      = 1000.0f;
    s_dyn_min      = 1000.0f;
    s_armed        = 1u;
    for (i = 0u; i < STEP_TS_LEN; i++)
    {
        s_ts[i] = 0u;
    }
}

void StepAlgo_Feed(int16_t ax_mg, int16_t ay_mg, int16_t az_mg, uint32_t now_ms)
{
    float mag;
    float th;

    /* 1) 三轴合加速度幅值 (mg) */
    mag = sqrtf((float)ax_mg * (float)ax_mg +
                (float)ay_mg * (float)ay_mg +
                (float)az_mg * (float)az_mg);

    /* 2) 滑动平均（约等于重力基线），系数 1/16，约 0.3 秒收敛 */
    s_avg += (mag - s_avg) * 0.0625f;

    /* 3) 动态最大/最小值：碰到新极值立即更新，否则缓慢向均值衰减 */
    if (mag > s_dyn_max)
    {
        s_dyn_max = mag;
    }
    else if (s_dyn_max > s_avg)
    {
        s_dyn_max -= (float)STEP_DYN_DECAY_MG;
    }

    if (mag < s_dyn_min)
    {
        s_dyn_min = mag;
    }
    else if (s_dyn_min < s_avg)
    {
        s_dyn_min += (float)STEP_DYN_DECAY_MG;
    }

    /* 4) 动态阈值 = 波动范围的中点 */
    th = (s_dyn_max + s_dyn_min) * 0.5f;

    /* 5) 幅值跌回阈值以下 -> 重新"上膛"，允许捕获下一个峰 */
    if (mag < th)
    {
        s_armed = 1u;
    }

    /* 6) 记一步的四个条件，缺一不可：
     *    - 已上膛（上一个峰已经走完）
     *    - 幅值超过 阈值+迟滞
     *    - 波动幅度足够大（过滤手抖、桌震）
     *    - 距上一步超过最小间隔（限制最高步频，防误触发） */
    if ((s_armed != 0u) &&
        (mag > th + (float)STEP_TH_HYST_MG) &&
        ((s_dyn_max - s_dyn_min) >= (float)STEP_TH_MIN_SWING_MG) &&
        ((now_ms - s_last_step_ms) >= STEP_MIN_INTERVAL_MS))
    {
        s_armed        = 0u;
        s_last_step_ms = now_ms;
        s_steps++;
        s_ts[s_ts_head] = now_ms;
        s_ts_head       = (uint8_t)((s_ts_head + 1u) % STEP_TS_LEN);
    }
}

uint32_t StepAlgo_GetSteps(void)
{
    return s_steps;
}

uint16_t StepAlgo_GetCadence(uint32_t now_ms)
{
    uint8_t  i;
    uint16_t count = 0u;

    for (i = 0u; i < STEP_TS_LEN; i++)
    {
        if ((s_ts[i] != 0u) && ((now_ms - s_ts[i]) <= CADENCE_WINDOW_MS))
        {
            count++;                          /* 最近 10 秒内的步数          */
        }
    }
    /* 10 秒窗 x 6 = 每分钟步数 (SPM) */
    return (uint16_t)(count * (uint16_t)(60000u / CADENCE_WINDOW_MS));
}

uint8_t StepAlgo_GetActivity(uint16_t cadence_spm)
{
    if (cadence_spm == 0u)
    {
        return (uint8_t)ACT_STILL;
    }
    if (cadence_spm >= CADENCE_RUN_SPM)
    {
        return (uint8_t)ACT_RUNNING;
    }
    return (uint8_t)ACT_WALKING;
}
