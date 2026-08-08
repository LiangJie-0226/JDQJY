/*!
    \file    app_contact.c
    \brief   触点压降和接触电阻整数换算实现
*/

#include "app_contact.h"
#include <stddef.h>

/* 微欧换算比例：1Ω等于1,000,000uΩ。 */
#define APP_CONTACT_UOHM_PER_OHM                 1000000LL

/*!
    \brief      对有符号64位整数执行最接近整数的对称除法
    \param[in]  numerator  有符号分子
    \param[in]  denominator  正整数分母
    \retval     四舍五入后的商

    C语言整数除法会向零截断。正数加半个分母、负数减半个分母后再除，
    可使零点两侧采用相同的四舍五入规则。
*/
static int64_t app_contact_divide_round_nearest(int64_t numerator,
                                                 int64_t denominator)
{
    if(numerator >= 0LL) {
        numerator += denominator / 2LL;
    } else {
        numerator -= denominator / 2LL;
    }
    return numerator / denominator;
}

app_contact_status_t app_contact_calculate(uint32_t channel,
                                           int32_t adc_voltage_uv,
                                           uint32_t current_ua,
                                           app_contact_measurement_t *measurement)
{
    int64_t frontend_numerator;
    int64_t frontend_denominator;
    int64_t contact_voltage_uv;
    int64_t resistance_uohm;
    int64_t adc_magnitude_uv;

    if(NULL == measurement) {
        return APP_CONTACT_ERROR_ARGUMENT;
    }
    if(channel >= APP_CONTACT_CHANNEL_COUNT) {
        return APP_CONTACT_ERROR_CHANNEL;
    }
    if(0U == current_ua) {
        return APP_CONTACT_ERROR_CURRENT_ZERO;
    }

    /*
     * ADC端电压与触点压降的关系：
     *
     *   Vadc = Vcontact
     *          × (50000 + RG) / RG
     *          × Rfeedback / Rinput
     *
     * 因此反算时：
     *
     *   Vcontact = Vadc
     *              × RG × Rinput
     *              / ((50000 + RG) × Rfeedback)
     */
    frontend_numerator =
        (int64_t)APP_CONTACT_INA_GAIN_RESISTOR_OHM *
        (int64_t)APP_CONTACT_THS_INPUT_RESISTOR_OHM;
    frontend_denominator =
        ((int64_t)APP_CONTACT_INA_GAIN_CONSTANT_OHM +
         (int64_t)APP_CONTACT_INA_GAIN_RESISTOR_OHM) *
        (int64_t)APP_CONTACT_THS_FEEDBACK_RESISTOR_OHM;

    contact_voltage_uv = app_contact_divide_round_nearest(
        (int64_t)adc_voltage_uv * frontend_numerator,
        frontend_denominator);

    /*
     * uV/uA的量纲为Ω，再乘1,000,000得到uΩ。中间乘法使用int64_t，
     * 防止满量程电压乘单位比例时超过32位范围。
     */
    resistance_uohm = app_contact_divide_round_nearest(
        contact_voltage_uv * APP_CONTACT_UOHM_PER_OHM,
        (int64_t)current_ua);

    measurement->channel = channel;
    measurement->adc_voltage_uv = adc_voltage_uv;
    measurement->contact_voltage_uv = (int32_t)contact_voltage_uv;
    measurement->current_ua = current_ua;
    measurement->resistance_uohm = (int32_t)resistance_uohm;
    measurement->flags = APP_CONTACT_FLAG_NONE;

    /* 使用64位绝对值，避免对INT32_MIN直接取负造成溢出。 */
    adc_magnitude_uv = (adc_voltage_uv < 0) ?
                       -(int64_t)adc_voltage_uv :
                       (int64_t)adc_voltage_uv;
    if(adc_magnitude_uv >= (int64_t)APP_CONTACT_ADC_NEAR_FULL_SCALE_UV) {
        measurement->flags |= APP_CONTACT_FLAG_ADC_NEAR_FULL_SCALE;
    }

    return APP_CONTACT_OK;
}

uint32_t app_contact_default_current_ua(void)
{
    return APP_CONTACT_DEFAULT_CURRENT_UA;
}
