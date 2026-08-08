/*!
    \file    app_contact.h
    \brief   触点压降和接触电阻应用层换算接口

    本模块接收ADS1278引脚处的差分电压，反算INA818与THS4551之前的
    触点实际压降，再结合恒流值计算接触电阻。所有接口使用整数物理量，
    避免嵌入式目标上的浮点格式和精度差异。
*/

#ifndef APP_CONTACT_H
#define APP_CONTACT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * ADS1278-1的CH1~CH8连接4组NO/NC触点压降，共8个触点测量通道。
 * 通道顺序沿用bsp_ads1278_channel_t中的前8个枚举值。
 */
#define APP_CONTACT_CHANNEL_COUNT                       8U

/*
 * INA818理论增益：
 *
 *     G_INA = 1 + 50kΩ / RG
 *           = (50000 + 499) / 499
 *           = 50499 / 499
 *           ≈ 101.2004
 */
#define APP_CONTACT_INA_GAIN_CONSTANT_OHM               50000U
#define APP_CONTACT_INA_GAIN_RESISTOR_OHM               499U

/*
 * THS4551差分驱动级的输入与反馈电阻均为1kΩ，差分增益为1。
 * 保留为独立配置，后续硬件改版调整阻值时无需修改换算代码。
 */
#define APP_CONTACT_THS_INPUT_RESISTOR_OHM              1000U
#define APP_CONTACT_THS_FEEDBACK_RESISTOR_OHM           1000U

/*
 * 当前接触电阻测试使用的标称恒流值为100mA。
 * 在恒流监测通道完成标定后，应优先把实测电流传给换算接口。
 */
#define APP_CONTACT_DEFAULT_CURRENT_UA                  100000U

/*
 * ADS1278差分满量程为±2.5V。达到满量程的99%即标记为接近饱和，
 * 避免把已经削顶或即将削顶的数据作为有效接触电阻。
 */
#define APP_CONTACT_ADC_NEAR_FULL_SCALE_UV              2475000U

/*! \brief app_contact接口返回状态。 */
typedef enum
{
    APP_CONTACT_OK = 0,                    /* 换算成功。 */
    APP_CONTACT_ERROR_ARGUMENT = -1,       /* 输出指针为空。 */
    APP_CONTACT_ERROR_CHANNEL = -2,        /* 通道不属于ADS1278-1的CH1~CH8。 */
    APP_CONTACT_ERROR_CURRENT_ZERO = -3    /* 恒流值为0，无法计算电阻。 */
} app_contact_status_t;

/*! \brief 触点测量质量标志，可按位组合。 */
typedef enum
{
    APP_CONTACT_FLAG_NONE = 0U,            /* 当前换算值未发现量程问题。 */
    APP_CONTACT_FLAG_ADC_NEAR_FULL_SCALE = 1U << 0
                                             /* ADS1278输入达到±满量程的99%。 */
} app_contact_flag_t;

/*! \brief 单个触点通道的完整换算结果。 */
typedef struct
{
    uint32_t channel;                       /* ADS1278帧中的零基通道号，范围0~7。 */
    int32_t adc_voltage_uv;                 /* ADS1278引脚AINP-AINN电压，单位uV。 */
    int32_t contact_voltage_uv;             /* 除去模拟前端增益后的触点压降，单位uV。 */
    uint32_t current_ua;                    /* 本次电阻换算使用的恒流值，单位uA。 */
    int32_t resistance_uohm;                /* 有符号接触电阻，单位uΩ。 */
    uint32_t flags;                         /* app_contact_flag_t按位组合。 */
} app_contact_measurement_t;

/*!
    \brief      将ADS1278引脚电压换算为触点压降和接触电阻
    \param[in]  channel  ADS1278帧中的零基通道号，仅允许0~7
    \param[in]  adc_voltage_uv  bsp_ads1278_code_to_uv()得到的电压，单位uV
    \param[in]  current_ua  本次测量的恒流值，单位uA
    \param[out] measurement  完整换算结果
    \retval     APP_CONTACT_OK 换算成功
    \retval     APP_CONTACT_ERROR_ARGUMENT measurement为空
    \retval     APP_CONTACT_ERROR_CHANNEL 通道超出触点通道范围
    \retval     APP_CONTACT_ERROR_CURRENT_ZERO current_ua为0

    换算关系：

        contact_voltage = adc_voltage / (G_INA × G_THS)
        resistance_uohm = contact_voltage_uv × 1000000 / current_ua

    结果保留符号，负值可用于发现测量极性接反。接近ADC满量程时仍返回
    计算结果，同时设置APP_CONTACT_FLAG_ADC_NEAR_FULL_SCALE，调用者不得
    将该结果直接作为有效校验数据。
*/
app_contact_status_t app_contact_calculate(uint32_t channel,
                                           int32_t adc_voltage_uv,
                                           uint32_t current_ua,
                                           app_contact_measurement_t *measurement);

/*!
    \brief      获取当前配置的标称触点测试电流
    \retval     标称电流，单位uA
*/
uint32_t app_contact_default_current_ua(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_CONTACT_H */
