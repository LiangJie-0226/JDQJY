#ifndef APP_WAVEFORM_CONFIG_H
#define APP_WAVEFORM_CONFIG_H

/*
 * 文件名称：app_waveform_config.h
 * 模块名称：16路ADS1278波形上传功能集中配置
 * 版    本：1.0
 * 说    明：协议帧格式参照《中核无线采集系统通讯协议v3.0》
 *           （docs2/参考/参考-中核无线采集系统通讯协议v3.0文本版.txt）：
 *           实时数据帧 FE FE FE 68 01 [通道] [包顺序号u32] [长度u16] [样本...]。
 *           波形帧与BACP帧(首字节0xBA)在同一条TCP链路上按帧头分流，
 *           默认完全静默，仅0x08命令开启后才开始上送。
 */

/** @brief 波形通道总数，对应双片ADS1278。 */
#define APP_WAVEFORM_CHANNEL_COUNT             16U
/** @brief 协议通道号上限（0x00~0x0F）。 */
#define APP_WAVEFORM_CHANNEL_MAX               0x0FU
/** @brief 0x03/0x08命令的全体通道通配符。 */
#define APP_WAVEFORM_CHANNEL_ALL               0xFFU
/** @brief 每包固定样本数；int16包492B、int24包732B，均小于MTU。 */
#define APP_WAVEFORM_PACKET_SAMPLES            240U
/** @brief 单通道环形缓冲容量（样本数），约2包余量。 */
#define APP_WAVEFORM_RING_CAPACITY             512U
/**
 * @brief ADS1278有效帧率（Hz）：52734sps / BSP_ADS1278_CONFIG_FRAME_SKIP_INTERVAL(8)。
 *        采样率换算：分频 = 本值 / 目标频率（四舍五入，最小1）。
 */
#define APP_WAVEFORM_FRAME_RATE_HZ             6592U
/** @brief 0x03配置的采样频率范围，与v3.0协议一致。 */
#define APP_WAVEFORM_RATE_MIN_HZ               1U
#define APP_WAVEFORM_RATE_MAX_HZ               10000U
/** @brief 波形任务主循环周期（ms）：处理命令、忙闲切换与组包。 */
#define APP_WAVEFORM_TASK_PERIOD_MS            20U
/** @brief 命令帧最大长度：0x04/0x02写表 = 12 + 16段×12B = 204B，取整256。 */
#define APP_WAVEFORM_CMD_FRAME_MAX             256U
/** @brief 命令队列深度；网络回调只入队不处理，业务在波形任务执行。 */
#define APP_WAVEFORM_CMD_QUEUE_LENGTH          4U

/* 采样宽度（0x03命令模式位bit0）。 */
#define APP_WAVEFORM_WIDTH_INT16               2U
#define APP_WAVEFORM_WIDTH_INT24               3U

/* 波形会话状态（0x0A状态通知）。 */
#define APP_WAVEFORM_STATE_IDLE                0x00U
#define APP_WAVEFORM_STATE_UPLOADING           0x01U
#define APP_WAVEFORM_STATE_TEST_BUSY_PAUSED    0x02U

/* 波形协议错误码扩展（v3.0原有0x00~0x0A之外）。 */
#define APP_WAVEFORM_ERROR_FLASH               0x0BU
#define APP_WAVEFORM_ERROR_TABLE_FORMAT        0x0CU
#define APP_WAVEFORM_ERROR_BUSY                0x0DU

/* 波形协议命令字。 */
#define APP_WAVEFORM_CMD_REALTIME              0x01U
#define APP_WAVEFORM_CMD_CONFIG                0x03U
#define APP_WAVEFORM_CMD_CALIB                 0x04U
#define APP_WAVEFORM_CMD_STARTSTOP             0x08U
#define APP_WAVEFORM_CMD_REPLY                 0x09U
#define APP_WAVEFORM_CMD_STATUS                0x0AU

#endif /* APP_WAVEFORM_CONFIG_H */
