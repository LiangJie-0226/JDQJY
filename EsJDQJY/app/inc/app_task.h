#ifndef APP_TASK_H
#define APP_TASK_H

/*
 * @file app_task.h
 * @brief 集中定义产品级FreeRTOS任务参数并创建系统任务。
 *
 * 本文件只保存任务栈、优先级、周期以及任务级诊断开关，不保存试验案例参数。
 * 栈大小单位是StackType_t字数，在本工程Cortex-M7上1字为4字节。
 */

#include "app_adc_buffer.h"

/* 各任务栈深度。 */
#define APP_TASK_LED_STACK_SIZE                 256U
#define APP_TASK_USB_STACK_SIZE                 512U
#define APP_TASK_NET_STACK_SIZE                 3072U
#define APP_TASK_ADS1278_STACK_SIZE             1024U
/*
 * AMC任务包含CRC、64位定点计算、中值滤波及较长snprintf调用。512个
 * StackType_t在实板出现过HardFault，预留1024个单元（GD32H7上约4KB）。
 */
#define APP_TASK_AMC131M02_STACK_SIZE           1024U
/* 试验任务包含多层指标计算及vsnprintf；预留6KB避免诊断/格式化峰值越界。 */
#define APP_TASK_RELAY_TEST_STACK_SIZE           1536U
/* 波形任务包含Q12.20换算、int24打包与命令处理；预留4KB。 */
#define APP_TASK_WAVEFORM_STACK_SIZE             1024U

/* 各任务优先级，数值越大优先级越高。 */
#define APP_TASK_LED_PRIORITY                   2U
#define APP_TASK_USB_PRIORITY                   3U
#define APP_TASK_NET_PRIORITY                   2U
#define APP_TASK_ADS1278_PRIORITY               2U
#define APP_TASK_AMC131M02_PRIORITY             2U
#define APP_TASK_RELAY_TEST_PRIORITY             2U
#define APP_TASK_WAVEFORM_PRIORITY             2U

/* 周期参数，单位ms。 */
#define APP_TASK_LED_BLINK_PERIOD_MS            500U
#define APP_TASK_USB_POLL_PERIOD_MS             10U
/* 临时上板诊断：每2.5秒报告调度tick、PD6翻转计数和AMC样本序号。 */
#define APP_TASK_SCHEDULER_DIAGNOSTIC_ENABLE    0U
#define APP_TASK_SCHEDULER_DIAGNOSTIC_PERIOD_MS 2500U
#define APP_TASK_NET_POLL_PERIOD_MS             10U
/* 最小网络验证：USB枚举并输出启动信息后，再单独启动ENET/lwIP。 */
#define APP_TASK_NET_START_DELAY_MS             1500U

/* ADS1278采样帧写入SDRAM环形缓冲的任务周期。 */
#define APP_TASK_ADC_CAPTURE_PERIOD_MS          APP_ADC_BUFFER_CAPTURE_PERIOD_MS
/*
 * [ADS1278]串口日志总开关：1打开全部[ADS1278]前缀日志（通道电压、跨帧汇总、
 * 等待帧现场、DMA恢复现场与初始化提示）；0全部关闭，采样、SDRAM缓存、
 * 跨帧计数、看门狗恢复与试验指标计算均不受影响。
 * 下方两个细分开关仅在总开关为1时生效，便于按需裁剪诊断组合。
 */
#define APP_TASK_ADS1278_LOG_ENABLE             1U
/*
 * ADS1278通道电压诊断日志开关与输出周期。
 * 采样任务仍按1ms周期处理新帧，串口只按下述周期抽取最新帧打印，避免日志阻塞采样。
 * 0=关闭16通道电压打印（采样与SDRAM缓冲、指标计算不受影响，试验指标日志仍输出）。
 */
#define APP_TASK_ADS1278_CHANNEL_LOG_ENABLE     0U    /* 时间指标调试期间临时关闭。 */
/* 上板联调时每1000ms输出一份最新的新帧；不得按52.7kSPS逐帧占满USB。 */
#define APP_TASK_ADS1278_CHANNEL_LOG_PERIOD_MS  1000U
/* 跨帧诊断日志：0关闭，1开启。关闭时驱动侧跨帧计数仍保留，只是不再输出串口汇总。 */
#define APP_TASK_ADS1278_OVERRUN_LOG_ENABLE     0U    /* 时间指标调试期间临时关闭。 */
/* 跨帧只每5秒汇总一次，避免诊断信息与16通道长日志交叉造成乱码。 */
#define APP_TASK_ADS1278_OVERRUN_LOG_PERIOD_MS  5000U

/*
 * AMC131M02启动延时与业务采样周期。
 * AMC是START_TEST综合校验的强制前置条件。项目基线及实板已验证的顺序为：
 * 等待网络与ADS1278完成各自初始化后，再配置AMC的SPI0和CLKIN。
 * 因此保持8.5秒启动窗口；不得为了缩短Qt校验等待而提前初始化外设。
 * 初始化失败后保留3秒恢复窗口，避免连续复位和SPI访问扰动器件。
 */
#define APP_TASK_AMC131M02_START_DELAY_MS       8500U
#define APP_TASK_AMC131M02_INIT_RETRY_MS        3000U
#define APP_TASK_AMC131M02_SAMPLE_PERIOD_MS     200U
/* AMC131M02双通道采样日志：0关闭，1按采样周期输出CH0和CH1。 */
#define APP_TASK_AMC131M02_CHANNEL_LOG_ENABLE   0U
/* 新增功能按阶段上板；确认基础采样稳定后依次改为1。 */
#define APP_TASK_AMC131M02_CALIBRATION_STORAGE_ENABLE 0U

/* 应用日志等级。 */
#define APP_LOG_LEVEL_NONE                      0U
#define APP_LOG_LEVEL_ERROR                     1U
#define APP_LOG_LEVEL_WARN                      2U
#define APP_LOG_LEVEL_INFO                      3U
#define APP_LOG_LEVEL_DEBUG                     4U
#define APP_LOG_LEVEL                           APP_LOG_LEVEL_INFO
/* RMII/PHY/DMA初始化与链路日志：0关闭，1开启（定位ping不通/连接失败时临时打开）。 */
#define APP_LOG_NET_ENABLE                      0U

/* 创建所有系统任务；应在板级外设初始化完成后、启动调度器前调用一次。 */
void app_tasks_create(void);

#endif
