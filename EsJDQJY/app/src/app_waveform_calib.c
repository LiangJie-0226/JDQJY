/*
 * 文件名称：app_waveform_calib.c
 * 模块名称：16路ADS1278波形通道分段校准实现
 * 版    本：1.0
 * 说    明：RAM生效表 + Data Flash整体固化（经app_storage统一互斥/CRC/
 *           提交标志）。写表流程参考RLB_WXCJQ系数处理（改表→擦扇区→
 *           重写→回读校验），并升级为掉电安全提交与修订号管理。
 */

#include "app_waveform_calib.h"

#include "app_storage.h"

#include <string.h>

/* RAM生效副本；固化成功后与Data Flash内容一致。 */
static app_waveform_calib_store_t s_store;

/** @brief 校验段表参数：段数1~16且断点严格递增。 */
static uint8_t app_waveform_calib_validate(uint8_t segments,
                                           const int32_t *x)
{
    uint8_t index;

    if((segments == 0U) || (segments > APP_WAVEFORM_CALIB_SEGMENT_MAX) ||
       (x == NULL)) {
        return 0U;
    }
    for(index = 1U; index < segments; index++) {
        if(x[index] <= x[index - 1U]) {
            return 0U;
        }
    }
    return 1U;
}

/** @brief 把单通道恢复为恒等表（旁路、无段）。 */
static void app_waveform_calib_identity(uint8_t channel)
{
    memset(&s_store.channels[channel], 0xFF,
           sizeof(s_store.channels[channel]));
    s_store.channels[channel].enable = 0U;
    s_store.channels[channel].segments = 0U;
}

uint8_t app_waveform_calib_init(void)
{
    app_storage_status_t status;

    memset(&s_store, 0, sizeof(s_store));
    s_store.version = APP_WAVEFORM_CALIB_FORMAT_VERSION;
    s_store.channel_count = APP_WAVEFORM_CALIB_CHANNEL_COUNT;
    s_store.revision = 0U;
    for(uint8_t channel = 0U;
        channel < APP_WAVEFORM_CALIB_CHANNEL_COUNT;
        channel++) {
        app_waveform_calib_identity(channel);
    }

    status = app_storage_waveform_calibration_load(&s_store);
    if(status != APP_STORAGE_OK) {
        /* 无有效记录（首件、格式升级或掉电残留）一律退回恒等表。 */
        s_store.revision = 0U;
        return 0U;
    }
    return 1U;
}

int32_t app_waveform_calib_apply(uint8_t channel, int32_t raw)
{
    const app_waveform_calib_channel_t *table;
    uint8_t segment;

    if(channel >= APP_WAVEFORM_CALIB_CHANNEL_COUNT) {
        return raw;
    }
    table = &s_store.channels[channel];
    if((table->enable == 0U) || (table->segments == 0U)) {
        return raw;
    }
    /* 段i覆盖(x[i-1], x[i]]；负值区由首段覆盖，线性扫描段数最多16。 */
    segment = table->segments;
    for(uint8_t index = 0U; index < table->segments; index++) {
        if(raw <= table->x[index]) {
            segment = index;
            break;
        }
    }
    return (int32_t)((((int64_t)raw * (int64_t)table->k[segment]) +
                     (int64_t)table->b[segment]) >> 20);
}

/** @brief 固化当前整表；成功后修订号自增。 */
static int32_t app_waveform_calib_persist(void)
{
    s_store.magic = APP_WAVEFORM_CALIB_MAGIC;
    s_store.version = APP_WAVEFORM_CALIB_FORMAT_VERSION;
    s_store.channel_count = APP_WAVEFORM_CALIB_CHANNEL_COUNT;
    s_store.payload_crc32 = app_storage_crc32(
        s_store.channels, sizeof(s_store.channels));

    if(app_storage_waveform_calibration_save(&s_store) != APP_STORAGE_OK) {
        return -2;
    }
    s_store.revision++;
    return 0;
}

int32_t app_waveform_calib_write(uint8_t channel,
                                 uint8_t segments,
                                 const int32_t *x,
                                 const int32_t *k,
                                 const int32_t *b)
{
    app_waveform_calib_channel_t *table;

    if((channel >= APP_WAVEFORM_CALIB_CHANNEL_COUNT) ||
       (app_waveform_calib_validate(segments, x) == 0U) ||
       (k == NULL) || (b == NULL)) {
        return -1;
    }
    table = &s_store.channels[channel];
    memset(table, 0, sizeof(*table));
    table->enable = 1U;
    table->segments = segments;
    memcpy(table->x, x, (size_t)segments * sizeof(int32_t));
    memcpy(table->k, k, (size_t)segments * sizeof(int32_t));
    memcpy(table->b, b, (size_t)segments * sizeof(int32_t));

    return app_waveform_calib_persist();
}

void app_waveform_calib_read(uint8_t channel,
                             app_waveform_calib_channel_t *out,
                             uint8_t *segments,
                             uint8_t *enable)
{
    if(channel >= APP_WAVEFORM_CALIB_CHANNEL_COUNT) {
        return;
    }
    if(out != NULL) {
        *out = s_store.channels[channel];
    }
    if(segments != NULL) {
        *segments = s_store.channels[channel].segments;
    }
    if(enable != NULL) {
        *enable = s_store.channels[channel].enable;
    }
}

int32_t app_waveform_calib_set_enable(uint8_t channel, uint8_t enable)
{
    if(channel >= APP_WAVEFORM_CALIB_CHANNEL_COUNT) {
        return -1;
    }
    s_store.channels[channel].enable = (enable != 0U) ? 1U : 0U;
    return app_waveform_calib_persist();
}

int32_t app_waveform_calib_reset_default(uint8_t channel)
{
    if(channel >= APP_WAVEFORM_CALIB_CHANNEL_COUNT) {
        return -1;
    }
    app_waveform_calib_identity(channel);
    return app_waveform_calib_persist();
}

uint32_t app_waveform_calib_revision(void)
{
    return s_store.revision;
}
