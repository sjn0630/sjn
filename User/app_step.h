#ifndef __APP_STEP_H
#define __APP_STEP_H

#include <stdint.h>

/* =========================================================================
 * 计步算法调参区 —— 步数不准、步频偏高、走路误判跑步，都改这里
 * =========================================================================
 * 1) 步数虚高（坐着不动也计步 / 步频容易过高）：
 *      把 STEP_TH_HYST_MG 调大（40 -> 60/80），峰值要更"突出"才算一步；
 *      把 STEP_TH_MIN_SWING_MG 调大（100 -> 150），小动作直接忽略；
 *      把 STEP_MIN_INTERVAL_MS 调大（350 -> 400~500），两步间隔太短不算。
 * 2) 走路被误判成跑步：
 *      把 CADENCE_RUN_SPM 调大（150 -> 160/170），跑步门槛变高。
 * 3) 计步太迟钝、漏步：
 *      反向调小 STEP_TH_HYST_MG / STEP_TH_MIN_SWING_MG。
 * ========================================================================= */
#define STEP_SAMPLE_MS         20u    /* 采样周期，必须和步进任务周期一致(50Hz) */
#define STEP_TH_MIN_SWING_MG   100u   /* 动态阈值最小峰峰值(mg)，低于视为静止   */
#define STEP_TH_HYST_MG        40u    /* 越过动态阈值的迟滞余量(mg)             */
#define STEP_MIN_INTERVAL_MS   350u   /* 两步最小间隔(ms)，限制最高可计步频     */
#define STEP_DYN_DECAY_MG      1u     /* 动态阈值每个采样向均值靠拢的步进(mg)   */
#define CADENCE_WINDOW_MS      10000u /* 步频统计滑窗(ms)：10秒窗 x6 = SPM      */
#define CADENCE_RUN_SPM        150u   /* 步频 >= 此值判定为 RUNNING            */
#define STEP_TS_LEN            40u    /* 步数时间戳环形缓冲长度                 */

typedef enum
{
    ACT_STILL   = 0,                  /* 静止（步频为 0）                       */
    ACT_WALKING = 1,                  /* 走路                                   */
    ACT_RUNNING = 2                   /* 跑步                                   */
} step_activity_t;

void     StepAlgo_Init(uint32_t now_ms);
void     StepAlgo_Feed(int16_t ax_mg, int16_t ay_mg, int16_t az_mg, uint32_t now_ms);
uint32_t StepAlgo_GetSteps(void);
uint16_t StepAlgo_GetCadence(uint32_t now_ms);
uint8_t  StepAlgo_GetActivity(uint16_t cadence_spm);

#endif /* __APP_STEP_H */
