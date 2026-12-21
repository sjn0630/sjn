#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include <stdint.h>

/* Defined in system_stm32f10x.c, equals 72 000 000 after SystemInit() */
extern uint32_t SystemCoreClock;

/* -------------------------------------------------------------------------
 * Scheduler
 * ------------------------------------------------------------------------- */
#define configUSE_PREEMPTION                         1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION      1
#define configUSE_TICKLESS_IDLE                      0
#define configCPU_CLOCK_HZ                           (SystemCoreClock)
#define configTICK_RATE_HZ                           ((TickType_t)1000)
#define configMAX_PRIORITIES                         (7)
#define configMINIMAL_STACK_SIZE                     ((uint16_t)128)
#define configMAX_TASK_NAME_LEN                      (16)
#define configTICK_TYPE_WIDTH_IN_BITS                TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD                      1
#define configUSE_TIME_SLICING                       1

/* -------------------------------------------------------------------------
 * Objects
 * ------------------------------------------------------------------------- */
#define configUSE_TASK_NOTIFICATIONS                 1
#define configUSE_MUTEXES                            1
#define configUSE_RECURSIVE_MUTEXES                  0
#define configUSE_COUNTING_SEMAPHORES                0
#define configQUEUE_REGISTRY_SIZE                    0
#define configUSE_QUEUE_SETS                         0
#define configUSE_TIMERS                             0
#define configUSE_EVENT_GROUPS                       0
#define configUSE_STREAM_BUFFERS                     0
#define configUSE_CO_ROUTINES                        0

/* -------------------------------------------------------------------------
 * Memory (heap_4.c).  STM32F103VET6 has 64 KB SRAM; the tasks use ~7 KB. */
#define configSUPPORT_STATIC_ALLOCATION              0
#define configSUPPORT_DYNAMIC_ALLOCATION             1
#define configTOTAL_HEAP_SIZE                        ((size_t)(12 * 1024))
#define configUSE_NEWLIB_REENTRANT                   0
#define configENABLE_BACKWARD_COMPATIBILITY          0

/* -------------------------------------------------------------------------
 * Hooks
 * ------------------------------------------------------------------------- */
#define configUSE_IDLE_HOOK                          0
#define configUSE_TICK_HOOK                          0
#define configCHECK_FOR_STACK_OVERFLOW               0
#define configUSE_MALLOC_FAILED_HOOK                 0
#define configUSE_TRACE_FACILITY                     0
#define configUSE_STATS_FORMATTING_FUNCTIONS         0

/* -------------------------------------------------------------------------
 * Cortex-M3 interrupt priorities (4 priority bits implemented)
 * ISRs that call FromISR APIs must use a numerical priority >= 5.
 * USART1 / EXTI0 / EXTI15_10 use priority 6 (see bsp_usart.c / bsp_key.c).
 * ------------------------------------------------------------------------- */
#define configPRIO_BITS                              4
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY      15
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY 5

#define configKERNEL_INTERRUPT_PRIORITY \
    (configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))
#define configMAX_SYSCALL_INTERRUPT_PRIORITY \
    (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))

/* -------------------------------------------------------------------------
 * API inclusion
 * ------------------------------------------------------------------------- */
#define INCLUDE_vTaskPrioritySet                     1
#define INCLUDE_uxTaskPriorityGet                    1
#define INCLUDE_vTaskDelete                          0
#define INCLUDE_vTaskSuspend                         1
#define INCLUDE_xTaskDelayUntil                      1
#define INCLUDE_vTaskDelay                           1
#define INCLUDE_xTaskGetSchedulerState               1

/* -------------------------------------------------------------------------
 * Handlers live in FreeRTOS/portable/GCC/ARM_CM3/port.c; map them onto the
 * CMSIS vector names.  stm32f10x_it.c therefore does NOT define SVC_Handler,
 * PendSV_Handler or SysTick_Handler.
 * ------------------------------------------------------------------------- */
#define vPortSVCHandler                              SVC_Handler
#define xPortPendSVHandler                           PendSV_Handler
#define xPortSysTickHandler                          SysTick_Handler

#endif /* FREERTOS_CONFIG_H */
