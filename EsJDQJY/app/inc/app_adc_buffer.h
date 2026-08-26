#ifndef APP_ADC_BUFFER_H
#define APP_ADC_BUFFER_H

/*
 * 模块功能：使用外置SDRAM保存ADS1278采样帧，并以覆盖最旧数据的方式形成
 * 固定容量环形缓冲。故障触发后可冻结最近一段数据的逻辑下标，再由
 * app_storage分块保存到Data Flash，避免在片内SRAM中复制大块波形。
 *
 * 并发约束：当前写入者是ADC采样任务，读取者是存储任务。模块使用FreeRTOS
 * 临界区保护下标和单帧复制；接口不能在调度器启动前的中断中调用。
 */

#include "bsp_ads1278.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ======================== SDRAM缓冲配置 ======================== */
/* 使用SDRAM起始8MB；其余24MB保留给其他波形、网络缓存和临时计算。 */
#define APP_ADC_BUFFER_SDRAM_OFFSET          0x00000000UL
#define APP_ADC_BUFFER_SDRAM_SIZE_BYTES      0x00800000UL
/* 当前轮询任务每1ms选取一帧保存，不等于ADS1278内部约52.734kSPS转换率。 */
#define APP_ADC_BUFFER_CAPTURE_PERIOD_MS      1U

/* 环形缓冲接口状态码。 */
typedef enum {
    APP_ADC_BUFFER_OK = 0,                  /* 操作成功。 */
    APP_ADC_BUFFER_ERROR_ARGUMENT = -1,     /* 输入或输出指针为空。 */
    APP_ADC_BUFFER_ERROR_SDRAM = -2,        /* SDRAM未就绪或缓冲尚未初始化。 */
    APP_ADC_BUFFER_ERROR_RANGE = -3         /* 分区越界或快照读取范围非法。 */
} app_adc_buffer_status_t;

/* SDRAM中保存的一帧ADS1278数据，同时记录采集时的FreeRTOS毫秒时间。 */
typedef struct {
    uint32_t tick_ms;                       /* 采集时系统运行时间，单位ms。 */
    bsp_ads1278_frame_t frame;              /* 16通道原始码及ADS1278帧序号。 */
} app_adc_buffer_sample_t;

/*
 * 故障发生时冻结的逻辑快照。快照只保存环形缓冲下标，不复制大块数据；
 * 保存到Data Flash期间若生产者绕环一整圈，最旧快照可能被覆盖，因此故障
 * 保存应在触发后尽快执行。
 */
typedef struct {
    uint32_t start_index;                   /* 快照第一帧在环形数组中的下标。 */
    uint32_t sample_count;                  /* 本快照包含的有效帧数。 */
    uint32_t capacity;                      /* 建立快照时的环形缓冲总容量。 */
    uint32_t write_sequence;                /* 建立快照时累计写入次数，供诊断。 */
} app_adc_buffer_snapshot_t;

/* 绑定SDRAM分区并复位软件下标；不会清零整个8MB数据区。 */
app_adc_buffer_status_t app_adc_buffer_init(void);
/* 返回1表示SDRAM分区已经可用。 */
uint8_t app_adc_buffer_ready(void);
/* 返回缓冲区可容纳的总帧数。 */
uint32_t app_adc_buffer_capacity(void);
/* 返回当前尚未被覆盖的有效帧数。 */
uint32_t app_adc_buffer_count(void);
/** 返回累计写入序号；调用者可据此等待测量起点之后的新帧。 */
uint32_t app_adc_buffer_write_sequence(void);
/* 向环形缓冲追加一帧；缓冲满后自动覆盖最旧帧。 */
app_adc_buffer_status_t app_adc_buffer_push(const bsp_ads1278_frame_t *frame,
                                            uint32_t tick_ms);
/* 冻结最近requested_count帧的逻辑位置；传0表示选择全部有效帧。 */
app_adc_buffer_status_t app_adc_buffer_snapshot_recent(uint32_t requested_count,
                                                       app_adc_buffer_snapshot_t *snapshot);
/* 从已冻结快照的offset位置复制count帧到调用者缓冲。 */
app_adc_buffer_status_t app_adc_buffer_snapshot_read(const app_adc_buffer_snapshot_t *snapshot,
                                                     uint32_t offset,
                                                     app_adc_buffer_sample_t *samples,
                                                     uint32_t count);

#ifdef __cplusplus
}
#endif

#endif /* APP_ADC_BUFFER_H */
