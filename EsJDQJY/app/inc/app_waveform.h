#ifndef APP_WAVEFORM_H
#define APP_WAVEFORM_H

/*
 * 文件名称：app_waveform.h
 * 模块名称：16路ADS1278波形采集与TCP上送模块
 * 版    本：1.0
 * 说    明：在既有app_ads1278任务新帧路径上做无阻塞tap（默认静默时
 *           近乎零开销），试验忙时自动暂停；波形任务完成分段校准换算
 *           （仅上传副本）、v3.0风格0x01组包与上送、0x0A状态通知。
 */

#include "app_waveform_config.h"
#include "bsp_ads1278.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief ADS1278新帧tap；由app_ads1278任务在每个新sequence帧调用。
 *
 * 默认（无通道使能/试验忙/暂停）时立即返回，不影响既有采样与试验。
 * @param frame 双片16通道同步采样帧（24位符号扩展原始码）。
 */
void app_waveform_on_frame(const bsp_ads1278_frame_t *frame);

/** @brief 波形任务主函数；由app_tasks_create创建。 */
void app_waveform_task(void *argument);

#ifdef __cplusplus
}
#endif

#endif /* APP_WAVEFORM_H */
