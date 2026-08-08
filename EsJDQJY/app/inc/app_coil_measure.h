#ifndef APP_COIL_MEASURE_H
#define APP_COIL_MEASURE_H

/*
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

void app_coil_measure_init(void);
void app_coil_measure_update(const bsp_amc131m02_sample_t *sample);
uint8_t app_coil_measure_get_latest(app_coil_measurement_t *measurement);

#ifdef __cplusplus
}
#endif

#endif
