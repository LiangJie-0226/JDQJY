#ifndef APP_WAVEFORM_CALIB_H
#define APP_WAVEFORM_CALIB_H

/*
 * 文件名称：app_waveform_calib.h
 * 模块名称：16路ADS1278波形通道分段校准模块
 * 版    本：1.0
 * 说    明：每通道最多16段折线校准表，定点格式Q12.20（Y=((int64)X*K+B)>>20，
 *           K=1.0对应0x100000）。校准只作用于波形上传副本，不改变继电器
 *           试验指标使用的原始采样值。系数经app_storage固化到Data Flash
 *           元数据分区（双提交标志+CRC32，掉电安全）。
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 存储记录魔数"ADCC"，用于区分空白扇区与有效校准表。 */
#define APP_WAVEFORM_CALIB_MAGIC                0x41444343UL
/** @brief 存储记录格式版本；字段布局变化时递增。 */
#define APP_WAVEFORM_CALIB_FORMAT_VERSION       1U
/** @brief 校准通道总数，对应双片ADS1278共16路。 */
#define APP_WAVEFORM_CALIB_CHANNEL_COUNT        16U
/** @brief 单通道最大分段数。 */
#define APP_WAVEFORM_CALIB_SEGMENT_MAX          16U

/** @brief 单通道分段校准表；段i覆盖区间(x[i-1], x[i]]，末段上界固定0x7FFFFF。 */
typedef struct {
    uint8_t enable;    /* 1=按表换算上传，0=旁路（原始码直传）。 */
    uint8_t segments;  /* 有效段数，0表示恒等表（等价旁路）。 */
    uint16_t reserved; /* 保持全1，供格式扩展。 */
    int32_t x[APP_WAVEFORM_CALIB_SEGMENT_MAX]; /* 各段上边界断点，原始码，严格递增。 */
    int32_t k[APP_WAVEFORM_CALIB_SEGMENT_MAX]; /* 各段斜率，Q12.20定点。 */
    int32_t b[APP_WAVEFORM_CALIB_SEGMENT_MAX]; /* 各段偏置，Q12.20定点。 */
} app_waveform_calib_channel_t;

/** @brief Data Flash固化记录；magic最后写入表示整表提交完成。 */
typedef struct {
    uint32_t magic;           /* APP_WAVEFORM_CALIB_MAGIC。 */
    uint16_t version;         /* APP_WAVEFORM_CALIB_FORMAT_VERSION。 */
    uint16_t channel_count;   /* 固定APP_WAVEFORM_CALIB_CHANNEL_COUNT。 */
    uint32_t revision;        /* 表修订号，每次成功固化自增，随0x0A状态上报。 */
    uint32_t payload_crc32;   /* 覆盖channels数组的IEEE CRC32。 */
    app_waveform_calib_channel_t channels[APP_WAVEFORM_CALIB_CHANNEL_COUNT];
} app_waveform_calib_store_t;

/**
 * @brief 装载校准表；Flash无有效记录时初始化为恒等表（全旁路，revision=0）。
 * @return 固化记录装载成功返回1；使用默认表返回0。
 */
uint8_t app_waveform_calib_init(void);

/**
 * @brief 对单样本执行分段换算。
 * @param channel 0~15通道号。
 * @param raw ADS1278 24位符号扩展原始码。
 * @return 通道旁路或无有效段时原样返回raw；否则返回Q12.20换算结果。
 */
int32_t app_waveform_calib_apply(uint8_t channel, int32_t raw);

/**
 * @brief 写入单通道分段表并整体固化到Data Flash。
 * @param channel 0~15通道号。
 * @param segments 段数，1~16。
 * @param x 断点数组（原始码，必须严格递增）。
 * @param k Q12.20斜率数组。
 * @param b Q12.20偏置数组。
 * @return 0成功；-1参数非法（段数/断点非递增）；-2 Flash固化失败。
 */
int32_t app_waveform_calib_write(uint8_t channel,
                                 uint8_t segments,
                                 const int32_t *x,
                                 const int32_t *k,
                                 const int32_t *b);

/**
 * @brief 读回单通道分段表（RAM当前生效副本）。
 * @param channel 0~15通道号。
 * @param out 拷贝目标，允许为NULL（仅取标量）。
 * @param segments 输出段数，可为NULL。
 * @param enable 输出使能标志，可为NULL。
 */
void app_waveform_calib_read(uint8_t channel,
                             app_waveform_calib_channel_t *out,
                             uint8_t *segments,
                             uint8_t *enable);

/**
 * @brief 切换单通道校准使能/旁路并固化。
 * @param channel 0~15通道号。
 * @param enable 1按表换算，0旁路原始码。
 * @return 0成功；-2固化失败（RAM已生效）。
 */
int32_t app_waveform_calib_set_enable(uint8_t channel, uint8_t enable);

/**
 * @brief 恢复单通道默认恒等表并固化。
 * @param channel 0~15通道号。
 * @return 0成功；-2固化失败（RAM已生效）。
 */
int32_t app_waveform_calib_reset_default(uint8_t channel);

/** @brief 返回当前表修订号（上电无有效记录时为0）。 */
uint32_t app_waveform_calib_revision(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_WAVEFORM_CALIB_H */
