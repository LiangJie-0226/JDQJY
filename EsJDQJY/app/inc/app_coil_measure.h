#ifndef APP_COIL_MEASURE_H
#define APP_COIL_MEASURE_H

/**
 * @file app_coil_measure.h
 * @brief AMC131M02线圈电压、电流及派生指标计算接口。
 *
 * AMC131M02线圈测量应用层。
 * BSP只负责输出CH0分流电压和CH1线圈电压，本模块负责滤波、物理量计算
 * 与业务故障判断。所有公开量均使用整数单位，避免实时任务使用浮点库。
 */

#include "bsp_amc131m02.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 可按最终线圈规格调整的应用配置。 */
#define APP_COIL_MEASURE_WINDOW_SIZE             9U
#define APP_COIL_MEASURE_SHUNT_MILLIOHM          1000U
#define APP_COIL_MEASURE_MIN_CALC_CURRENT_UA     1000U
#define APP_COIL_MEASURE_STABLE_SPAN_UV          50000U
#define APP_COIL_MEASURE_OPEN_VOLTAGE_UV         5000000U
#define APP_COIL_MEASURE_OPEN_CURRENT_UA         1000U
#define APP_COIL_MEASURE_SHORT_RESISTANCE_MOHM   1000U
#define APP_COIL_MEASURE_SHORT_CURRENT_UA        10000U
#define APP_COIL_MEASURE_OVERCURRENT_UA          2000000U

typedef enum
{
    APP_COIL_MEASURE_FAULT_NONE = 0U,
    APP_COIL_MEASURE_FAULT_OPEN = (1U << 0U),
    APP_COIL_MEASURE_FAULT_SHORT = (1U << 1U),
    APP_COIL_MEASURE_FAULT_OVERCURRENT = (1U << 2U),
    APP_COIL_MEASURE_FAULT_ADC_SATURATION = (1U << 3U)
} app_coil_measure_fault_t;

typedef struct
{
    int32_t coil_voltage_uv;          /* 中值滤波后的线圈电压。 */
    int32_t current_ua;               /* 中值滤波后的线圈电流。 */
    int32_t average_voltage_uv;       /* 窗口算术平均电压。 */
    int32_t average_current_ua;       /* 窗口算术平均电流。 */
    int32_t minimum_voltage_uv;
    int32_t maximum_voltage_uv;
    uint32_t resistance_milliohm;     /* |U/I|，电流过小时为0。 */
    uint32_t power_mw;                /* |U*I|，单位mW。 */
    uint32_t fault_flags;
    uint32_t sequence;
    uint8_t stable;
    uint8_t valid;
} app_coil_measurement_t;

/** @brief 清空滤波窗口和最新测量快照。 */
void app_coil_measure_init(void);

/**
 * @brief 请求从下一帧AMC样本开始重新建立线圈测量窗口。
 *
 * 该接口用于NMOS状态切换后的阶段测量。调用后立即使旧快照失效，实际的
 * 窗口清理由唯一写入者AMC采样任务在下一帧到达时完成，避免试验任务与
 * 采样任务并发修改滤波数组。
 */
void app_coil_measure_restart_window(void);

/**
 * @brief 根据一帧AMC131M02样本更新线圈测量快照。
 * @param sample 驱动层已换算为微伏的双通道样本，不允许为NULL。
 */
void app_coil_measure_update(const bsp_amc131m02_sample_t *sample);

/**
 * @brief 线程安全地读取最新有效线圈测量快照。
 * @param measurement 接收快照的输出地址。
 * @return 已有有效数据返回1；参数错误或尚无数据返回0。
 */
uint8_t app_coil_measure_get_latest(app_coil_measurement_t *measurement);

#ifdef __cplusplus
}
#endif

#endif
