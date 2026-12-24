/* Minimal FreeRTOS V11.2.0 configuration for STM32G4. Reasons for the choices: rtos-patterns skill. */
#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include <stdint.h>
extern uint32_t SystemCoreClock;
extern void     fatal_error(const char *file, int line);

#define configCPU_CLOCK_HZ                   SystemCoreClock
#define configTICK_RATE_HZ                   1000U /* Must be 1000: SysTick also drives the HAL tick */
#define configTICK_TYPE_WIDTH_IN_BITS        TICK_TYPE_WIDTH_32_BITS
#define configUSE_PREEMPTION                 1
#define configMAX_PRIORITIES                 8
#define configMINIMAL_STACK_SIZE             128U  /* Words */
#define configMAX_TASK_NAME_LEN              12
#define configTOTAL_HEAP_SIZE                (32U * 1024U)
#define configSUPPORT_DYNAMIC_ALLOCATION     1
#define configSUPPORT_STATIC_ALLOCATION      0
#define configUSE_IDLE_HOOK                  0
#define configUSE_TICK_HOOK                  0
#define configUSE_MUTEXES                    1
#define configUSE_TASK_NOTIFICATIONS         1
#define configCHECK_FOR_STACK_OVERFLOW       2
#define configUSE_MALLOC_FAILED_HOOK         1
#define configASSERT(x)                      do { if (!(x)) { fatal_error(__FILE__, __LINE__); } } while (0)

/* 4 priority bits. Interrupts that call FreeRTOS use 5 to 15. Priorities 0 to 4 must not call it. */
#define configPRIO_BITS                      4
#define configKERNEL_INTERRUPT_PRIORITY      (15U << 4)
#define configMAX_SYSCALL_INTERRUPT_PRIORITY (5U << 4)

#define INCLUDE_vTaskDelay                   1
#define INCLUDE_xTaskDelayUntil              1
#define INCLUDE_vTaskDelete                  1
#define INCLUDE_vTaskSuspend                 1
#define INCLUDE_xTaskGetSchedulerState       1
#define INCLUDE_xTaskGetCurrentTaskHandle    1

#define vPortSVCHandler                      SVC_Handler
#define xPortPendSVHandler                   PendSV_Handler
/* SysTick_Handler is in main.c: it feeds the HAL and FreeRTOS */

#endif
