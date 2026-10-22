#ifndef APP_WAVEFORM_NET_H
#define APP_WAVEFORM_NET_H

/*
 * 文件名称：app_waveform_net.h
 * 模块名称：波形协议TCP分流与命令接收模块
 * 版    本：1.0
 * 说    明：在app_net_raw_cb中与BACP解析器并联喂入原始字节流，流式
 *           匹配帧头FE FE FE 68并按命令字收齐整帧后投递命令队列；
 *           BACP解析输入保持逐字节不变。网络回调内不做延时与Flash操作。
 */

#include "app_waveform_config.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 波形命令帧（收齐后的完整原始帧）。 */
typedef struct {
    uint16_t length;                              /* 帧总字节数。 */
    uint8_t data[APP_WAVEFORM_CMD_FRAME_MAX];     /* 完整帧内容。 */
} app_waveform_cmd_t;

/**
 * @brief 创建命令队列；应在调度器启动前调用一次。
 * @return 创建成功返回1；失败返回0。
 */
uint8_t app_waveform_net_init(void);

/**
 * @brief 喂入TCP原始字节；与BACP解析器输入完全相同的数据。
 * @param data 接收缓冲。
 * @param length 字节数。
 */
void app_waveform_net_feed(const uint8_t *data, uint16_t length);

/**
 * @brief 波形任务阻塞取出一条已收齐的命令帧。
 * @param cmd 输出命令帧。
 * @param wait_ticks 阻塞等待节拍数。
 * @return 取到命令返回1；超时返回0。
 */
uint8_t app_waveform_net_take(app_waveform_cmd_t *cmd,
                              uint32_t wait_ticks);

#ifdef __cplusplus
}
#endif

#endif /* APP_WAVEFORM_NET_H */
