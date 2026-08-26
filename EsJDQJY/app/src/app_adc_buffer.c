#include "app_adc_buffer.h"
#include "bsp_sdram.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stddef.h>

/*
 * 环形缓冲状态全部由本模块持有：
 * - s_samples指向SDRAM固定分区，不从FreeRTOS堆动态申请；
 * - s_write_index指向下一次写入位置；
 * - s_valid_count在缓冲未满时递增，满后保持为总容量；
 * - s_write_sequence记录启动以来累计写入次数，允许自然32位回卷。
 */
static app_adc_buffer_sample_t *s_samples;
static uint32_t s_capacity;
static volatile uint32_t s_write_index;
static volatile uint32_t s_valid_count;
static volatile uint32_t s_write_sequence;
static uint8_t s_ready;

/*
 * 初始化SDRAM环形缓冲。
 * 这里只绑定地址并清零软件元数据，不清除8MB物理内存，避免上电时间过长。
 */
app_adc_buffer_status_t app_adc_buffer_init(void)
{
    s_ready = 0U;
    s_samples = NULL;
    s_capacity = 0U;
    s_write_index = 0U;
    s_valid_count = 0U;
    s_write_sequence = 0U;

    /* 必须先由board_basic_init完成EXMC初始化和SDRAM读写自检。 */
    if(0U == bsp_sdram_ready()) {
        return APP_ADC_BUFFER_ERROR_SDRAM;
    }
    if((APP_ADC_BUFFER_SDRAM_SIZE_BYTES > BSP_SDRAM_SIZE_BYTES) ||
       (APP_ADC_BUFFER_SDRAM_OFFSET >
        (BSP_SDRAM_SIZE_BYTES - APP_ADC_BUFFER_SDRAM_SIZE_BYTES))) {
        return APP_ADC_BUFFER_ERROR_RANGE;
    }

    s_samples = (app_adc_buffer_sample_t *)
        bsp_sdram_address(APP_ADC_BUFFER_SDRAM_OFFSET);
    if(NULL == s_samples) {
        return APP_ADC_BUFFER_ERROR_SDRAM;
    }
    /* 只使用能够完整容纳结构体的空间，尾部不足一个元素的字节自动舍弃。 */
    s_capacity = APP_ADC_BUFFER_SDRAM_SIZE_BYTES /
                 (uint32_t)sizeof(app_adc_buffer_sample_t);
    if(0U == s_capacity) {
        return APP_ADC_BUFFER_ERROR_RANGE;
    }

    /* 不清空8MB数据区，只复位环形缓冲元数据，缩短启动时间。 */
    s_ready = 1U;
    return APP_ADC_BUFFER_OK;
}

uint8_t app_adc_buffer_ready(void)
{
    return s_ready;
}

uint32_t app_adc_buffer_capacity(void)
{
    return s_capacity;
}

uint32_t app_adc_buffer_count(void)
{
    uint32_t count;

    /* 计数由采样任务异步更新，短临界区保证读取到一致值。 */
    taskENTER_CRITICAL();
    count = s_valid_count;
    taskEXIT_CRITICAL();
    return count;
}

uint32_t app_adc_buffer_write_sequence(void)
{
    uint32_t sequence;

    taskENTER_CRITICAL();
    sequence = s_write_sequence;
    taskEXIT_CRITICAL();
    return sequence;
}

app_adc_buffer_status_t app_adc_buffer_push(const bsp_ads1278_frame_t *frame,
                                            uint32_t tick_ms)
{
    uint32_t index;

    if(NULL == frame) {
        return APP_ADC_BUFFER_ERROR_ARGUMENT;
    }
    if(0U == s_ready) {
        return APP_ADC_BUFFER_ERROR_SDRAM;
    }

    /* 单帧仅72字节，在临界区内完整复制，避免快照读取到半帧更新状态。 */
    taskENTER_CRITICAL();
    index = s_write_index;
    s_samples[index].tick_ms = tick_ms;
    s_samples[index].frame = *frame;
    index++;
    if(index >= s_capacity) {
        index = 0U;
    }
    s_write_index = index;
    /* 未满时增加有效数；已满后新帧覆盖最旧帧，有效数不再变化。 */
    if(s_valid_count < s_capacity) {
        s_valid_count++;
    }
    s_write_sequence++;
    taskEXIT_CRITICAL();
    return APP_ADC_BUFFER_OK;
}

app_adc_buffer_status_t app_adc_buffer_snapshot_recent(uint32_t requested_count,
                                                       app_adc_buffer_snapshot_t *snapshot)
{
    uint32_t count;
    uint32_t write_index;

    if(NULL == snapshot) {
        return APP_ADC_BUFFER_ERROR_ARGUMENT;
    }
    if(0U == s_ready) {
        return APP_ADC_BUFFER_ERROR_SDRAM;
    }

    /*
     * 快照仅冻结下标，不复制SDRAM内容。start_index通过“下一写位置-帧数”计算，
     * 加capacity后再取模可避免无符号下溢。
     */
    taskENTER_CRITICAL();
    count = s_valid_count;
    if((requested_count > 0U) && (count > requested_count)) {
        count = requested_count;
    }
    write_index = s_write_index;
    snapshot->capacity = s_capacity;
    snapshot->sample_count = count;
    snapshot->write_sequence = s_write_sequence;
    snapshot->start_index = (write_index + s_capacity - count) % s_capacity;
    taskEXIT_CRITICAL();
    return APP_ADC_BUFFER_OK;
}

app_adc_buffer_status_t app_adc_buffer_snapshot_read(const app_adc_buffer_snapshot_t *snapshot,
                                                     uint32_t offset,
                                                     app_adc_buffer_sample_t *samples,
                                                     uint32_t count)
{
    uint32_t source_index;
    uint32_t index;

    if((NULL == snapshot) || (NULL == samples)) {
        return APP_ADC_BUFFER_ERROR_ARGUMENT;
    }
    if((0U == s_ready) || (snapshot->capacity != s_capacity)) {
        return APP_ADC_BUFFER_ERROR_SDRAM;
    }
    if((offset > snapshot->sample_count) ||
       (count > (snapshot->sample_count - offset))) {
        return APP_ADC_BUFFER_ERROR_RANGE;
    }

    /* 一次只复制调用者要求的小块数据，跨越数组尾部时回绕到下标0。 */
    taskENTER_CRITICAL();
    source_index = (snapshot->start_index + offset) % s_capacity;
    for(index = 0U; index < count; index++) {
        samples[index] = s_samples[source_index];
        source_index++;
        if(source_index >= s_capacity) {
            source_index = 0U;
        }
    }
    taskEXIT_CRITICAL();
    return APP_ADC_BUFFER_OK;
}
