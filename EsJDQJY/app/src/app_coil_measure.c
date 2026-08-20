#include "app_coil_measure.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stddef.h>
#include <string.h>

static int32_t s_voltage_window[APP_COIL_MEASURE_WINDOW_SIZE];
static int32_t s_current_window[APP_COIL_MEASURE_WINDOW_SIZE];
static uint32_t s_window_count;
static uint32_t s_window_index;
static app_coil_measurement_t s_latest;
/** @brief 试验任务请求的新窗口代次，仅在短临界区内修改。 */
static volatile uint32_t s_requested_generation;
/** @brief AMC采样任务最近已经应用的窗口代次。 */
static uint32_t s_applied_generation;

/** @brief 将32位有符号数安全转换为绝对值，兼容INT32_MIN。 */
static uint32_t app_coil_measure_abs_i32(int32_t value)
{
    return (value < 0) ? (uint32_t)(-(int64_t)value) : (uint32_t)value;
}

/** @brief 对不超过窗口长度的一组整数排序并返回中位数。 */
static int32_t app_coil_measure_median(const int32_t *values, uint32_t count)
{
    int32_t sorted[APP_COIL_MEASURE_WINDOW_SIZE];
    int32_t value;
    uint32_t index;
    uint32_t position;

    memcpy(sorted, values, count * sizeof(values[0]));
    for(index = 1U; index < count; index++) {
        value = sorted[index];
        position = index;
        while((position > 0U) && (sorted[position - 1U] > value)) {
            sorted[position] = sorted[position - 1U];
            position--;
        }
        sorted[position] = value;
    }
    return sorted[count / 2U];
}

void app_coil_measure_init(void)
{
    memset(s_voltage_window, 0, sizeof(s_voltage_window));
    memset(s_current_window, 0, sizeof(s_current_window));
    memset(&s_latest, 0, sizeof(s_latest));
    s_window_count = 0U;
    s_window_index = 0U;
    s_requested_generation = 0U;
    s_applied_generation = 0U;
}

void app_coil_measure_restart_window(void)
{
    /*
     * Note 1: 本接口不直接清理滤波数组，数组始终只由AMC采样任务写入。
     * 代次变化会让下一帧先清空旧窗口，再建立当前NMOS阶段的新快照。
     */
    taskENTER_CRITICAL();
    s_requested_generation++;
    s_latest.valid = 0U;
    taskEXIT_CRITICAL();
}

void app_coil_measure_update(const bsp_amc131m02_sample_t *sample)
{
    int64_t voltage_sum = 0LL;
    int64_t current_sum = 0LL;
    int64_t current_ua;
    int64_t product;
    int32_t minimum_voltage;
    int32_t maximum_voltage;
    uint32_t current_abs;
    uint32_t index;
    uint32_t sample_generation;
    app_coil_measurement_t next;

    if(NULL == sample) {
        return;
    }

    /*
     * Note 2: 仅AMC采样任务清空和写入滤波数组。试验任务只递增请求代次，
     * 因此NMOS切换不会与本函数的数组排序、累加过程发生并发写冲突。
     */
    taskENTER_CRITICAL();
    sample_generation = s_requested_generation;
    taskEXIT_CRITICAL();
    if(sample_generation != s_applied_generation) {
        memset(s_voltage_window, 0, sizeof(s_voltage_window));
        memset(s_current_window, 0, sizeof(s_current_window));
        s_window_count = 0U;
        s_window_index = 0U;
    }

    /* I(uA)=Ushunt(uV)*1000/Rshunt(mOhm)。 */
    current_ua = (int64_t)sample->channel0_adc_uv * 1000LL /
                 APP_COIL_MEASURE_SHUNT_MILLIOHM;
    s_voltage_window[s_window_index] = sample->channel1_coil_uv;
    s_current_window[s_window_index] = (int32_t)current_ua;
    s_window_index = (s_window_index + 1U) % APP_COIL_MEASURE_WINDOW_SIZE;
    if(s_window_count < APP_COIL_MEASURE_WINDOW_SIZE) {
        s_window_count++;
    }

    minimum_voltage = s_voltage_window[0];
    maximum_voltage = s_voltage_window[0];
    for(index = 0U; index < s_window_count; index++) {
        voltage_sum += s_voltage_window[index];
        current_sum += s_current_window[index];
        if(s_voltage_window[index] < minimum_voltage) {
            minimum_voltage = s_voltage_window[index];
        }
        if(s_voltage_window[index] > maximum_voltage) {
            maximum_voltage = s_voltage_window[index];
        }
    }

    next = s_latest;
    next.coil_voltage_uv = app_coil_measure_median(s_voltage_window, s_window_count);
    next.current_ua = app_coil_measure_median(s_current_window, s_window_count);
    next.average_voltage_uv = (int32_t)(voltage_sum / s_window_count);
    next.average_current_ua = (int32_t)(current_sum / s_window_count);
    next.minimum_voltage_uv = minimum_voltage;
    next.maximum_voltage_uv = maximum_voltage;
    next.sequence++;
    next.valid = 1U;
    next.stable = ((s_window_count == APP_COIL_MEASURE_WINDOW_SIZE) &&
        ((uint32_t)((int64_t)maximum_voltage - minimum_voltage) <=
         APP_COIL_MEASURE_STABLE_SPAN_UV)) ? 1U : 0U;

    current_abs = app_coil_measure_abs_i32(next.current_ua);
    next.resistance_milliohm = 0U;
    next.power_mw = 0U;
    if(current_abs >= APP_COIL_MEASURE_MIN_CALC_CURRENT_UA) {
        next.resistance_milliohm = (uint32_t)(
            (uint64_t)app_coil_measure_abs_i32(next.coil_voltage_uv) * 1000ULL /
            current_abs);
        product = (int64_t)next.coil_voltage_uv * next.current_ua;
        if(product < 0LL) {
            product = -product;
        }
        next.power_mw = (uint32_t)(product / 1000000000LL);
    }

    next.fault_flags = APP_COIL_MEASURE_FAULT_NONE;
    if((app_coil_measure_abs_i32(next.coil_voltage_uv) >=
        APP_COIL_MEASURE_OPEN_VOLTAGE_UV) &&
       (current_abs <= APP_COIL_MEASURE_OPEN_CURRENT_UA)) {
        next.fault_flags |= APP_COIL_MEASURE_FAULT_OPEN;
    }
    if((current_abs >= APP_COIL_MEASURE_SHORT_CURRENT_UA) &&
       (next.resistance_milliohm > 0U) &&
       (next.resistance_milliohm <=
        APP_COIL_MEASURE_SHORT_RESISTANCE_MOHM)) {
        next.fault_flags |= APP_COIL_MEASURE_FAULT_SHORT;
    }
    if(current_abs >= APP_COIL_MEASURE_OVERCURRENT_UA) {
        next.fault_flags |= APP_COIL_MEASURE_FAULT_OVERCURRENT;
    }

    /* AMC任务一次性提交完整快照，避免试验任务读到一半新、一半旧的字段。 */
    taskENTER_CRITICAL();
    /*
     * Note 3: 若计算期间又发生一次阶段切换，本帧属于旧阶段，禁止提交；
     * 下一帧会看到新代次并重新清空窗口。
     */
    if(s_requested_generation == sample_generation) {
        s_latest = next;
        s_applied_generation = sample_generation;
    }
    taskEXIT_CRITICAL();
}

uint8_t app_coil_measure_get_latest(app_coil_measurement_t *measurement)
{
    if(NULL == measurement) {
        return 0U;
    }
    taskENTER_CRITICAL();
    if(0U == s_latest.valid) {
        taskEXIT_CRITICAL();
        return 0U;
    }
    *measurement = s_latest;
    taskEXIT_CRITICAL();
    return 1U;
}
