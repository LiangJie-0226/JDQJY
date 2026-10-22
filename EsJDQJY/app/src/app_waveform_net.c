/*
 * 文件名称：app_waveform_net.c
 * 模块名称：波形协议TCP分流与命令接收实现
 * 版    本：1.0
 * 说    明：字节流状态机：连续匹配FE FE FE 68后按命令字/长度字段收齐
 *           整帧。BACP帧首字节0xBA与0xFE无歧义；BACP载荷中偶然出现
 *           帧头序列时，后续命令字/长度校验会拒绝假帧并重新同步，
 *           不影响BACP链路本身。
 */

#include "app_waveform_net.h"
#include "app_waveform_calib.h"

#include "FreeRTOS.h"
#include "queue.h"

#include <string.h>

/* 帧头固定4字节：FE FE FE 68。 */
#define APP_WAVEFORM_HEAD_SIZE          4U
#define APP_WAVEFORM_SYNC_BYTE          0xFEU
#define APP_WAVEFRAME_HEAD_TAIL         0x68U

static QueueHandle_t s_cmd_queue;
static uint32_t s_drop_count;

/*
 * 分流状态机上下文。只在网络任务上下文（app_net_raw_cb）被调用，
 * 无需加锁。length<4为帧头匹配阶段，>=4为收帧阶段。
 */
static struct {
    uint8_t buffer[APP_WAVEFORM_CMD_FRAME_MAX];
    uint16_t length;      /* 已收齐字节数。 */
    uint16_t expected;    /* 整帧期望长度；仅在收帧阶段有效。 */
} s_rx;

/** @brief 计算整帧期望长度；非法命令返回0。body从命令字后第1字节开始。 */
static uint16_t app_waveform_frame_expected(uint8_t cmd, const uint8_t *body)
{
    uint8_t segments;

    switch(cmd) {
    case APP_WAVEFORM_CMD_CONFIG:
        /* FE FE FE 68 03 ch type range mode model rate(2) = 12B。 */
        return 12U;
    case APP_WAVEFORM_CMD_STARTSTOP:
        /* FE FE FE 68 08 ch on/off = 7B。 */
        return 7U;
    case APP_WAVEFORM_CMD_CALIB:
        if(body[0] == 0x02U) {
            /* 04 sub(1) ch(1) M(1) 段表(M*12) CRC32 → 12+M*12。 */
            segments = body[2];
            if((segments == 0U) ||
               (segments > APP_WAVEFORM_CALIB_SEGMENT_MAX)) {
                return 0U;
            }
            return (uint16_t)(12U + ((uint16_t)segments * 12U));
        }
        if((body[0] == 0x03U) || (body[0] == 0x05U)) {
            return 7U;
        }
        if(body[0] == 0x04U) {
            return 8U;
        }
        return 0U;
    default:
        return 0U;
    }
}

/** @brief 复位状态机到帧头匹配阶段。 */
static void app_waveform_rx_reset(void)
{
    s_rx.length = 0U;
    s_rx.expected = 0U;
}

void app_waveform_net_feed(const uint8_t *data, uint16_t length)
{
    uint16_t index;

    if((data == NULL) || (length == 0U) || (s_cmd_queue == NULL)) {
        return;
    }

    for(index = 0U; index < length; index++) {
        const uint8_t byte = data[index];

        if(s_rx.length < APP_WAVEFORM_HEAD_SIZE) {
            /* 帧头匹配：前3字节必须FE，第4字节必须0x68。 */
            if((s_rx.length < 3U) && (byte == APP_WAVEFORM_SYNC_BYTE)) {
                s_rx.buffer[s_rx.length++] = byte;
            } else if((s_rx.length == 3U) && (byte == APP_WAVEFRAME_HEAD_TAIL)) {
                s_rx.buffer[s_rx.length++] = byte;
            } else {
                app_waveform_rx_reset();
            }
            continue;
        }

        /* 收帧阶段：第5字节（命令字）到达后确定整帧长度。 */
        s_rx.buffer[s_rx.length++] = byte;
        if(s_rx.length == 5U) {
            s_rx.expected = app_waveform_frame_expected(
                s_rx.buffer[4], &s_rx.buffer[5]);
            if((s_rx.expected == 0U) ||
               (s_rx.expected > APP_WAVEFORM_CMD_FRAME_MAX)) {
                /* 非法命令或超长：丢弃半帧重新找帧头。 */
                app_waveform_rx_reset();
                continue;
            }
        }
        if((s_rx.expected != 0U) && (s_rx.length >= s_rx.expected)) {
            app_waveform_cmd_t cmd;

            cmd.length = s_rx.expected;
            memcpy(cmd.data, s_rx.buffer, s_rx.expected);
            if(xQueueSend(s_cmd_queue, &cmd, 0U) != pdPASS) {
                s_drop_count++;
            }
            app_waveform_rx_reset();
        }
    }
}

uint8_t app_waveform_net_init(void)
{
    if(s_cmd_queue != NULL) {
        return 1U;
    }
    s_cmd_queue = xQueueCreate(APP_WAVEFORM_CMD_QUEUE_LENGTH,
                               sizeof(app_waveform_cmd_t));
    return (s_cmd_queue != NULL) ? 1U : 0U;
}

uint8_t app_waveform_net_take(app_waveform_cmd_t *cmd, uint32_t wait_ticks)
{
    if((cmd == NULL) || (s_cmd_queue == NULL)) {
        return 0U;
    }
    return (xQueueReceive(s_cmd_queue, cmd,
                          (TickType_t)wait_ticks) == pdPASS) ? 1U : 0U;
}
