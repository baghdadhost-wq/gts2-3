/*
 * FreeRTOS configuration for GTS 2 OS (STM32L4R9, Cortex-M4F, 120 MHz).
 *
 * Power: tickless idle on LPTIM1 (src/lptim_tick.c). While no task is ready
 * the tick stops and the CPU sleeps in WFI until the next timeout (up to
 * ~14.6 s per sleep) or an interrupt (docs/OS.md, "Power"). Stop modes are a
 * later step: they need the real wake-up sources checked on the watch.
 */
#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include <stdint.h>

extern uint32_t time_ticks(void);           /* LPTIM2, 32768 Hz (timebase.c) */
extern void gts2_rtos_assert(const char *file, int line);

#define configCPU_CLOCK_HZ                      120000000u
/* RTOS tick from LPTIM1 at 32.768 kHz / 8: 4 counts per tick (src/lptim_tick.c). */
#define configTICK_RATE_HZ                      1024u
#define configUSE_PREEMPTION                    1
#define configUSE_TIME_SLICING                  1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 1
#define configUSE_TICKLESS_IDLE                 2      /* our own, on LPTIM1 */
#define configEXPECTED_IDLE_TIME_BEFORE_SLEEP   2
/* Count every tickless sleep, for the "wake-ups per second" power metric. */
extern void gts2_sleep_count(void);
#define configPOST_SLEEP_PROCESSING(x)          gts2_sleep_count()
#define configMAX_PRIORITIES                    6
#define configMINIMAL_STACK_SIZE                256          /* words */
#define configMAX_TASK_NAME_LEN                 12
#define configTICK_TYPE_WIDTH_IN_BITS           TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD                 1
#define configTASK_NOTIFICATION_ARRAY_ENTRIES   2

/* Memory: kernel objects and task stacks in internal SRAM (heap_4). */
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configSUPPORT_STATIC_ALLOCATION         0
#define configTOTAL_HEAP_SIZE                   (96u * 1024u)
#define configAPPLICATION_ALLOCATED_HEAP        0

/* Synchronisation */
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define configQUEUE_REGISTRY_SIZE               0
#define configUSE_QUEUE_SETS                    0

/* Software timers */
#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               (configMAX_PRIORITIES - 1)
#define configTIMER_QUEUE_LENGTH                8
#define configTIMER_TASK_STACK_DEPTH            512

/* Hooks and checks (os/rtos_hooks.c) */
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configUSE_MALLOC_FAILED_HOOK            1
#define configCHECK_FOR_STACK_OVERFLOW          2
#define configASSERT(x)                         do { if (!(x)) gts2_rtos_assert(__FILE__, __LINE__); } while (0)

/* Statistics for the developer mode (CPU load per task, stack high water). */
#define configUSE_TRACE_FACILITY                1
#define configUSE_STATS_FORMATTING_FUNCTIONS    0
#define configGENERATE_RUN_TIME_STATS           1
#define configRUN_TIME_COUNTER_TYPE             uint32_t
#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS() do { } while (0)
#define portGET_RUN_TIME_COUNTER_VALUE()        time_ticks()
#define configRECORD_STACK_HIGH_ADDRESS         1

/* Cortex-M4 NVIC: 4 priority bits. Interrupts that call FreeRTOS API must
 * have a priority value >= 5 (numerically). */
#define configPRIO_BITS                         4
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY 15
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY 5
#define configKERNEL_INTERRUPT_PRIORITY         (configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))
#define configENABLE_FPU                        1
#define configENABLE_MPU                        0

/* Map the port's handlers onto the vector table names in startup.c. */
#define vPortSVCHandler     SVC_Handler
#define xPortPendSVHandler  PendSV_Handler
#define xPortSysTickHandler SysTick_Handler
#define configCHECK_HANDLER_INSTALLATION        0

#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1
#define INCLUDE_uxTaskGetStackHighWaterMark     1
#define INCLUDE_xTaskGetIdleTaskHandle          1
#define INCLUDE_eTaskGetState                   1
#define INCLUDE_xTimerPendFunctionCall          1

#endif
