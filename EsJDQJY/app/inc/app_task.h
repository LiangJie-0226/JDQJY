#ifndef APP_TASK_H
#define APP_TASK_H

/*
 * 模块功能：集中定义FreeRTOS任务参数并创建LED、USB、网络和ADC采样任务。
 * 栈大小单位是StackType_t字数，在本工程Cortex-M7上1字为4字节。
 */

#include "app_adc_buffer.h"

/* 各任务栈深度。 */
#define APP_TASK_LED_STACK_SIZE                 256U
#define APP_TASK_USB_STACK_SIZE                 512U
#define APP_TASK_NET_STACK_SIZE                 3072U
#define APP_TASK_TEST_STACK_SIZE                512U
#define APP_TASK_ADS1278_STACK_SIZE             1024U
/*
 * AMC任务包含CRC、64位定点计算、中值滤波及较长snprintf调用。512个
 * StackType_t在实板出现过HardFault，预留1024个单元（GD32H7上约4KB）。
 */
#define APP_TASK_AMC131M02_STACK_SIZE           1024U

/* 各任务优先级，数值越大优先级越高。 */
#define APP_TASK_LED_PRIORITY                   2U
#define APP_TASK_USB_PRIORITY                   3U
#define APP_TASK_NET_PRIORITY                   2U
#define APP_TASK_TEST_PRIORITY                  2U
#define APP_TASK_ADS1278_PRIORITY               2U
#define APP_TASK_AMC131M02_PRIORITY             2U

/* 周期参数，单位ms。 */
#define APP_TASK_LED_BLINK_PERIOD_MS            500U
#define APP_TASK_USB_POLL_PERIOD_MS             10U
#define APP_TASK_NET_POLL_PERIOD_MS             10U
/* 最小网络验证：USB枚举并输出启动信息后，再单独启动ENET/lwIP。 */
#define APP_TASK_NET_START_DELAY_MS             1500U

/* ADS1278轮询采集与限速日志配置。 */
#define APP_TASK_ADC_CAPTURE_PERIOD_MS          APP_ADC_BUFFER_CAPTURE_PERIOD_MS
#define APP_TASK_ADS1278_REPORT_PERIOD_MS       200U

/* AMC131M02线圈电源监测ADC上板验证参数。 */
#define APP_TASK_AMC131M02_START_DELAY_MS       8500U
#define APP_TASK_AMC131M02_REPORT_PERIOD_MS     200U
/* 新增功能按阶段上板；确认基础采样稳定后依次改为1。 */
#define APP_TASK_AMC131M02_CALIBRATION_STORAGE_ENABLE 0U
#define APP_TASK_AMC131M02_MEASUREMENT_ENABLE   1U

/* 应用日志等级。 */
#define APP_LOG_LEVEL_NONE                      0U
#define APP_LOG_LEVEL_ERROR                     1U
#define APP_LOG_LEVEL_WARN                      2U
#define APP_LOG_LEVEL_INFO                      3U
#define APP_LOG_LEVEL_DEBUG                     4U
#define APP_LOG_LEVEL                           APP_LOG_LEVEL_INFO
/* 最小网络验证阶段开启RMII/PHY/DMA初始化日志。 */
#define APP_LOG_NET_ENABLE                      0U

/* 创建所有系统任务；应在板级外设初始化完成后、启动调度器前调用一次。 */
void app_tasks_create(void);

#endif
