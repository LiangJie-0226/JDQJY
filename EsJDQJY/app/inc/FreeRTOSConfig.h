#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include <stdint.h>
#include "gd32h7xx.h"
#include "bsp_core_board.h"
#include "bsp_relay_control.h"

#define configUSE_PREEMPTION                    1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 1
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configCPU_CLOCK_HZ                      ((uint32_t)SystemCoreClock)
#define configTICK_RATE_HZ                      ((TickType_t)1000)
#define configMAX_PRIORITIES                    8
#define configMINIMAL_STACK_SIZE                ((uint16_t)128)
#define configTOTAL_HEAP_SIZE                   ((size_t)(128 * 1024))
#define configMAX_TASK_NAME_LEN                 16
#define configUSE_16_BIT_TICKS                  0
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_MUTEXES                       1
#define configQUEUE_REGISTRY_SIZE               8
#define configCHECK_FOR_STACK_OVERFLOW          2
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_MALLOC_FAILED_HOOK            0
#define configUSE_COUNTING_SEMAPHORES           1
#define configSUPPORT_STATIC_ALLOCATION         0
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               5
#define configTIMER_QUEUE_LENGTH                8
#define configTIMER_TASK_STACK_DEPTH            256

#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskGetSchedulerState          1

#define configPRIO_BITS                         4
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY 15
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY 5
#define configKERNEL_INTERRUPT_PRIORITY         (configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))

#define configCHECK_HANDLER_INSTALLATION        0

#define configASSERT(x)                                                                                                    \
    do {                                                                                                                   \
        if((x) == 0) {                                                                                                     \
            __disable_irq();                                                                                               \
            bsp_relay_control_safe_off();                                                                                  \
            rcu_periph_clock_enable(BSP_CORE_BOARD_ERROR_LED_CLOCK);                                                              \
            gpio_mode_set(BSP_CORE_BOARD_ERROR_LED_PORT, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE, BSP_CORE_BOARD_ERROR_LED_PIN);          \
            gpio_output_options_set(BSP_CORE_BOARD_ERROR_LED_PORT, GPIO_OTYPE_PP, GPIO_OSPEED_60MHZ, BSP_CORE_BOARD_ERROR_LED_PIN); \
            while(1) {                                                                                                     \
                gpio_bit_toggle(BSP_CORE_BOARD_ERROR_LED_PORT, BSP_CORE_BOARD_ERROR_LED_PIN);                                    \
                for(volatile uint32_t i = 0; i < 180000U; i++) { }                                                         \
            }                                                                                                              \
        }                                                                                                                  \
    } while(0)

#endif
