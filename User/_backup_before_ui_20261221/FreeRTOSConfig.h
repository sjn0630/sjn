/**
  ******************************************************************************
  * @file    FreeRTOSConfig.h
  * @brief   FreeRTOS 内核配置文件
  *          平台：STM32F103VET6 @ 72MHz / Keil MDK / 标准外设库
  *          内核：FreeRTOS Kernel V10.5.1 (LTS)
  ******************************************************************************
  */
#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

/* ==================== 调度与节拍 ==================== */
#define configUSE_PREEMPTION                     1
#define configUSE_TIME_SLICING                   1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION  0
#define configUSE_TICKLESS_IDLE                  0
#define configCPU_CLOCK_HZ                       ( ( uint32_t ) 72000000 )
#define configTICK_RATE_HZ                       ( ( TickType_t ) 1000 )  /* SysTick = 1ms 内核节拍 */
#define configMAX_PRIORITIES                     7
#define configMINIMAL_STACK_SIZE                 ( ( uint16_t ) 128 )
#define configMAX_TASK_NAME_LEN                  16
#define configUSE_16_BIT_TICKS                   0
#define configIDLE_SHOULD_YIELD                  1

/* ==================== 同步与通信对象 ==================== */
#define configUSE_MUTEXES                        1
#define configUSE_RECURSIVE_MUTEXES              0
#define configUSE_COUNTING_SEMAPHORES            1
#define configUSE_TASK_NOTIFICATIONS             1
#define configQUEUE_REGISTRY_SIZE                8
#define configUSE_QUEUE_SETS                     0

/* ==================== 内存管理 ==================== */
#define configSUPPORT_STATIC_ALLOCATION          0
#define configSUPPORT_DYNAMIC_ALLOCATION         1
#define configTOTAL_HEAP_SIZE                    ( ( size_t ) ( 15 * 1024 ) )
#define configAPPLICATION_ALLOCATED_HEAP         0
#define configSTACK_ALLOCATION_FROM_SEPARATE_HEAP 0

/* ==================== 钩子与检查 ==================== */
#define configUSE_IDLE_HOOK                      0
#define configUSE_TICK_HOOK                      0
#define configCHECK_FOR_STACK_OVERFLOW           0
#define configUSE_MALLOC_FAILED_HOOK             0
#define configUSE_DAEMON_TASK_STARTUP_HOOK       0
#define configUSE_SB_COMPLETED_CALLBACK          0

/* ==================== 软件定时器 / 协程（本工程未使用） ==================== */
#define configUSE_TIMERS                         0
#define configTIMER_TASK_PRIORITY                ( configMAX_PRIORITIES - 1 )
#define configTIMER_QUEUE_LENGTH                 5
#define configTIMER_TASK_STACK_DEPTH             ( configMINIMAL_STACK_SIZE * 2 )
#define configUSE_CO_ROUTINES                    0
#define configMAX_CO_ROUTINE_PRIORITIES          2

/* ==================== 其他 ==================== */
#define configUSE_NEWLIB_REENTRANT               0
#define configENABLE_BACKWARD_COMPATIBILITY      0
#define configNUM_THREAD_LOCAL_STORAGE_POINTERS  0
#define configSTACK_DEPTH_TYPE                   uint16_t
#define configMESSAGE_BUFFER_LENGTH_TYPE         size_t

/* ==================== 中断优先级配置（Cortex-M3，4 位优先级） ====================
   PendSV / SysTick（内核用）= 最低优先级 15；
   只有优先级数值 >= configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY(5) 的中断
   才能安全调用 xxxFromISR()。本工程分配：
     USART1_IRQn    -> 6（RXNE 收字节 -> 队列）
     EXTI0_IRQn     -> 7（K1 = 蜂鸣器 SOS 开关）
     EXTI15_10_IRQn -> 7（K2 = 七彩灯开关） */
#define configKERNEL_INTERRUPT_PRIORITY               255
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY       15
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY  5
#define configMAX_SYSCALL_INTERRUPT_PRIORITY          ( configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << 4 )
#define configMAX_API_CALL_INTERRUPT_PRIORITY         ( configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << 4 )

/* ==================== 异常向量映射 ====================
   启动文件 startup_stm32f10x_hd.s 中的向量名 -> FreeRTOS port 函数；
   stm32f10x_it.c 中对应的三个空 Handler 已注释掉，避免重复定义。 */
#define vPortSVCHandler                            SVC_Handler
#define xPortPendSVHandler                         PendSV_Handler
#define xPortSysTickHandler                        SysTick_Handler

/* ==================== 可选 API 包含 ==================== */
#define INCLUDE_vTaskPrioritySet                   1
#define INCLUDE_uxTaskPriorityGet                  1
#define INCLUDE_vTaskDelete                        1
#define INCLUDE_vTaskSuspend                       1
#define INCLUDE_xResumeFromISR                     1
#define INCLUDE_vTaskDelayUntil                    1
#define INCLUDE_vTaskDelay                         1
#define INCLUDE_xTaskGetSchedulerState             1
#define INCLUDE_xTaskGetCurrentTaskHandle          1
#define INCLUDE_xTaskGetIdleTaskHandle             0
#define INCLUDE_uxTaskGetStackHighWaterMark        0
#define INCLUDE_eTaskGetState                      0
#define INCLUDE_xEventGroupSetBitFromISR           0
#define INCLUDE_xTimerPendFunctionCall             0
#define INCLUDE_xTaskAbortDelay                    0
#define INCLUDE_xTaskGetHandle                     0
#define INCLUDE_xTaskResumeFromISR                 1

#endif /* FREERTOS_CONFIG_H */
