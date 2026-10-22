/*
 * 文件名称：app_waveform.c
 * 模块名称：16路ADS1278波形采集与TCP上送实现
 * 版    本：1.0
 * 说    明：数据通路：app_ads1278任务新帧 → app_waveform_on_frame无阻塞
 *           tap（分频后入通道环形缓冲）→ 波形任务取240样本 → 分段校准
 *           换算（仅上传副本）→ v3.0风格0x01帧 → app_net_send_bytes。
 *           试验忙时停止tap并清空缓冲，结束后自动恢复；0x08控制上送
 *           开关，默认完全静默。发送队列满时丢弃整包并计数（序号可检）。
 */

#include "app_waveform.h"

#include "app_net.h"
#include "app_relay_test.h"
#include "app_waveform_calib.h"
#include "app_waveform_net.h"

#include "FreeRTOS.h"
#include "task.h"

#include <string.h>

/* 每通道会话配置。 */
typedef struct {
    uint8_t upload_enable;   /* 0x08控制的上送开关。 */
    uint8_t width;           /* 样本宽度2或3字节。 */
    uint16_t divider;        /* 帧分频，1=全速(约6.59kSPS)。 */
    uint16_t divider_count;  /* 分频计数。 */
    uint32_t sequence;       /* 0x01帧包顺序号，从0递增。 */
    uint16_t head;           /* 环形缓冲写位置（tap任务）。 */
    uint16_t tail;           /* 环形缓冲读位置（波形任务）。 */
} app_waveform_channel_state_t;

static app_waveform_channel_state_t s_channel[APP_WAVEFORM_CHANNEL_COUNT];
/* 单生产者（ADS任务）单消费者（波形任务）环形缓冲；临界区只保护索引。 */
static int32_t s_ring[APP_WAVEFORM_CHANNEL_COUNT][APP_WAVEFORM_RING_CAPACITY];

static volatile uint8_t s_state = APP_WAVEFORM_STATE_IDLE;
static uint8_t s_initialized;
static uint32_t s_send_drop_total;
static uint8_t s_test_busy_last;

/* 组包静态缓冲：12B头 + 240×3B样本，避免任务栈大数组。 */
static uint8_t s_packet[12U + (APP_WAVEFORM_PACKET_SAMPLES * 3U)];
/* 0x04/0x03回读应答缓冲：12B头外最多16段×12B+CRC+版本+使能。 */
static uint8_t s_reply[12U + (APP_WAVEFORM_CALIB_SEGMENT_MAX * 12U) + 12U];

/** @brief 小端写入辅助。 */
static void app_waveform_write_le16(uint8_t *buffer, uint16_t value)
{
    buffer[0] = (uint8_t)(value & 0xFFU);
    buffer[1] = (uint8_t)((value >> 8) & 0xFFU);
}

static void app_waveform_write_le32(uint8_t *buffer, uint32_t value)
{
    buffer[0] = (uint8_t)(value & 0xFFU);
    buffer[1] = (uint8_t)((value >> 8) & 0xFFU);
    buffer[2] = (uint8_t)((value >> 16) & 0xFFU);
    buffer[3] = (uint8_t)((value >> 24) & 0xFFU);
}

static int32_t app_waveform_read_le32(const uint8_t *buffer)
{
    return (int32_t)(((uint32_t)buffer[0]) |
                     ((uint32_t)buffer[1] << 8) |
                     ((uint32_t)buffer[2] << 16) |
                     ((uint32_t)buffer[3] << 24));
}

/** @brief 返回任一通道使能了上送。 */
static uint8_t app_waveform_any_enabled(void)
{
    uint8_t channel;

    for(channel = 0U; channel < APP_WAVEFORM_CHANNEL_COUNT; channel++) {
        if(s_channel[channel].upload_enable != 0U) {
            return 1U;
        }
    }
    return 0U;
}

/** @brief 试验是否运行中（活动任务号非0）。 */
static uint8_t app_waveform_test_busy(void)
{
    app_relay_test_status_t status;

    app_relay_test_get_status(&status);
    return (status.task_id != 0U) ? 1U : 0U;
}

/** @brief 清空全部通道环形缓冲。 */
static void app_waveform_flush_rings(void)
{
    uint8_t channel;

    taskENTER_CRITICAL();
    for(channel = 0U; channel < APP_WAVEFORM_CHANNEL_COUNT; channel++) {
        s_channel[channel].head = 0U;
        s_channel[channel].tail = 0U;
        s_channel[channel].divider_count = 0U;
    }
    taskEXIT_CRITICAL();
}

/** @brief 发送0x0A状态通知帧。 */
static void app_waveform_send_status(void)
{
    uint8_t frame[12U];

    frame[0] = 0xFEU;
    frame[1] = 0xFEU;
    frame[2] = 0xFEU;
    frame[3] = 0x68U;
    frame[4] = APP_WAVEFORM_CMD_STATUS;
    frame[5] = s_state;
    app_waveform_write_le32(&frame[6], app_waveform_calib_revision());
    app_waveform_write_le16(&frame[10], (uint16_t)(s_send_drop_total & 0xFFFFU));
    (void)app_net_send_bytes(APP_NET_PORT_ACTIVE, frame, sizeof(frame));
}

/** @brief 发送0x09返回码帧。 */
static void app_waveform_send_reply(uint8_t command, uint8_t error_code)
{
    uint8_t frame[7U];

    frame[0] = 0xFEU;
    frame[1] = 0xFEU;
    frame[2] = 0xFEU;
    frame[3] = 0x68U;
    frame[4] = APP_WAVEFORM_CMD_REPLY;
    frame[5] = command;
    frame[6] = error_code;
    (void)app_net_send_bytes(APP_NET_PORT_ACTIVE, frame, sizeof(frame));
}

void app_waveform_on_frame(const bsp_ads1278_frame_t *frame)
{
    uint8_t channel;

    if((frame == NULL) || (s_initialized == 0U) ||
       (s_state != APP_WAVEFORM_STATE_UPLOADING)) {
        return;
    }

    taskENTER_CRITICAL();
    for(channel = 0U; channel < APP_WAVEFORM_CHANNEL_COUNT; channel++) {
        app_waveform_channel_state_t *state = &s_channel[channel];

        if(state->upload_enable == 0U) {
            continue;
        }
        if(state->divider > 1U) {
            state->divider_count++;
            if(state->divider_count < state->divider) {
                continue;
            }
            state->divider_count = 0U;
        }
        {
            const uint16_t next_head =
                (uint16_t)((state->head + 1U) % APP_WAVEFORM_RING_CAPACITY);
            if(next_head != state->tail) {
                s_ring[channel][state->head] = frame->channel[channel];
                state->head = next_head;
            }
            /* 缓冲满时丢弃新样本；组包侧按240样本节奏消费，溢出仅出现在
             * 波形任务被长时间阻塞的异常场景。 */
        }
    }
    taskEXIT_CRITICAL();
}

/** @brief 环形缓冲内可读样本数。 */
static uint16_t app_waveform_ring_count(const app_waveform_channel_state_t *state)
{
    uint16_t count;

    if(state->head >= state->tail) {
        count = (uint16_t)(state->head - state->tail);
    } else {
        count = (uint16_t)(APP_WAVEFORM_RING_CAPACITY -
                           state->tail + state->head);
    }
    return count;
}

/**
 * @brief 组包并发送单通道240样本；序号无论成败都递增（跳号=丢包可检）。
 * @return 发送成功返回1；样本不足或发送失败返回0。
 */
static uint8_t app_waveform_flush_channel(uint8_t channel)
{
    app_waveform_channel_state_t *state = &s_channel[channel];
    const uint8_t width = state->width;
    uint16_t offset = 12U;
    int32_t samples[APP_WAVEFORM_PACKET_SAMPLES];
    uint16_t index;
    uint16_t length;

    if(app_waveform_ring_count(state) < APP_WAVEFORM_PACKET_SAMPLES) {
        return 0U;
    }

    taskENTER_CRITICAL();
    for(index = 0U; index < APP_WAVEFORM_PACKET_SAMPLES; index++) {
        samples[index] = s_ring[channel][state->tail];
        state->tail = (uint16_t)((state->tail + 1U) %
                                 APP_WAVEFORM_RING_CAPACITY);
    }
    taskEXIT_CRITICAL();

    s_packet[0] = 0xFEU;
    s_packet[1] = 0xFEU;
    s_packet[2] = 0xFEU;
    s_packet[3] = 0x68U;
    s_packet[4] = APP_WAVEFORM_CMD_REALTIME;
    s_packet[5] = channel;
    app_waveform_write_le32(&s_packet[6], state->sequence);
    state->sequence++;

    for(index = 0U; index < APP_WAVEFORM_PACKET_SAMPLES; index++) {
        /* 校准只作用于上传副本；旁路时返回原始码。 */
        const int32_t value =
            app_waveform_calib_apply(channel, samples[index]);
        if(width == APP_WAVEFORM_WIDTH_INT24) {
            /* 24位原始码/换算值直接小端3字节，超范围饱和截断。 */
            int32_t clipped = value;
            if(clipped > 0x7FFFFF) {
                clipped = 0x7FFFFF;
            } else if(clipped < -(0x800000)) {
                clipped = -(0x800000);
            }
            s_packet[offset++] = (uint8_t)((uint32_t)clipped & 0xFFU);
            s_packet[offset++] =
                (uint8_t)(((uint32_t)clipped >> 8) & 0xFFU);
            s_packet[offset++] =
                (uint8_t)(((uint32_t)clipped >> 16) & 0xFFU);
        } else {
            /* int16工程量（单位mV，v3.0电压通道语义），饱和截断。 */
            int32_t clipped = value / 1000;
            if(clipped > 32767) {
                clipped = 32767;
            } else if(clipped < -32768) {
                clipped = -32768;
            }
            app_waveform_write_le16(&s_packet[offset],
                                    (uint16_t)((int16_t)clipped));
            offset += 2U;
        }
    }

    length = offset;
    app_waveform_write_le16(&s_packet[10], (uint16_t)(length - 12U));
    if(app_net_send_bytes(APP_NET_PORT_ACTIVE, s_packet, length) == 0) {
        return 1U;
    }
    /* BACP队列占满或链路异常：丢弃整包并计数，不重试不阻塞。 */
    s_send_drop_total++;
    return 0U;
}

/** @brief 处理0x03配置帧。 */
static void app_waveform_handle_config(const uint8_t *frame)
{
    const uint8_t channel = frame[5];
    const uint8_t type = frame[6];
    const uint8_t mode = frame[8];
    const uint16_t rate = (uint16_t)frame[10] |
                          ((uint16_t)frame[11] << 8);
    uint16_t divider;
    uint8_t first = channel;
    uint8_t last = channel;
    uint8_t index;

    if((type != 0x05U) ||
       (rate < APP_WAVEFORM_RATE_MIN_HZ) ||
       (rate > APP_WAVEFORM_RATE_MAX_HZ) ||
       ((channel != APP_WAVEFORM_CHANNEL_ALL) &&
        (channel > APP_WAVEFORM_CHANNEL_MAX))) {
        app_waveform_send_reply(APP_WAVEFORM_CMD_CONFIG, 0x05U);
        return;
    }
    if(channel == APP_WAVEFORM_CHANNEL_ALL) {
        first = 0U;
        last = APP_WAVEFORM_CHANNEL_MAX;
    }

    /* 分频=帧率/目标频率（四舍五入，最小1）。 */
    divider = (uint16_t)(((APP_WAVEFORM_FRAME_RATE_HZ + (rate / 2U)) /
                          rate) + 0U);
    if(divider < 1U) {
        divider = 1U;
    }

    taskENTER_CRITICAL();
    for(index = first; index <= last; index++) {
        s_channel[index].width =
            ((mode & 0x01U) != 0U) ? APP_WAVEFORM_WIDTH_INT24
                                   : APP_WAVEFORM_WIDTH_INT16;
        s_channel[index].divider = divider;
        s_channel[index].divider_count = 0U;
    }
    taskEXIT_CRITICAL();

    app_waveform_send_reply(APP_WAVEFORM_CMD_CONFIG, 0x00U);
    app_waveform_send_status();
}

/** @brief 处理0x08开始/停止帧。 */
static void app_waveform_handle_startstop(const uint8_t *frame)
{
    const uint8_t channel = frame[5];
    const uint8_t enable = frame[6];
    uint8_t first = channel;
    uint8_t last = channel;
    uint8_t index;

    if((enable > 1U) ||
       ((channel != APP_WAVEFORM_CHANNEL_ALL) &&
        (channel > APP_WAVEFORM_CHANNEL_MAX))) {
        app_waveform_send_reply(APP_WAVEFORM_CMD_STARTSTOP, 0x05U);
        return;
    }
    if(channel == APP_WAVEFORM_CHANNEL_ALL) {
        first = 0U;
        last = APP_WAVEFORM_CHANNEL_MAX;
    }

    taskENTER_CRITICAL();
    for(index = first; index <= last; index++) {
        s_channel[index].upload_enable = enable;
        s_channel[index].divider_count = 0U;
        s_channel[index].head = 0U;
        s_channel[index].tail = 0U;
    }
    taskEXIT_CRITICAL();

    if((enable != 0U) && (app_waveform_any_enabled() != 0U)) {
        if(app_waveform_test_busy() != 0U) {
            s_state = APP_WAVEFORM_STATE_TEST_BUSY_PAUSED;
        } else {
            s_state = APP_WAVEFORM_STATE_UPLOADING;
        }
    } else if(app_waveform_any_enabled() == 0U) {
        s_state = APP_WAVEFORM_STATE_IDLE;
    }

    app_waveform_send_reply(APP_WAVEFORM_CMD_STARTSTOP, 0x00U);
    app_waveform_send_status();
}

/** @brief 处理0x04/0x02写分段表帧。 */
static void app_waveform_handle_calib_write(const uint8_t *frame)
{
    const uint8_t channel = frame[6];
    const uint8_t segments = frame[7];
    /* 段表从帧偏移8开始，CRC32覆盖M×12字节段表。 */
    const uint8_t *table = &frame[8];
    const uint8_t *crc_bytes =
        &frame[8U + ((uint16_t)segments * 12U)];
    int32_t x[APP_WAVEFORM_CALIB_SEGMENT_MAX];
    int32_t k[APP_WAVEFORM_CALIB_SEGMENT_MAX];
    int32_t b[APP_WAVEFORM_CALIB_SEGMENT_MAX];
    uint8_t index;
    int32_t result;

    if(channel > APP_WAVEFORM_CHANNEL_MAX) {
        app_waveform_send_reply(APP_WAVEFORM_CMD_CALIB, 0x05U);
        return;
    }
    for(index = 0U; index < segments; index++) {
        x[index] = app_waveform_read_le32(&table[index * 12U]);
        k[index] = app_waveform_read_le32(&table[(index * 12U) + 4U]);
        b[index] = app_waveform_read_le32(&table[(index * 12U) + 8U]);
    }

    if(app_waveform_test_busy() != 0U) {
        /* 固化含Flash擦写，试验运行期间拒绝，避免影响试验时序。 */
        app_waveform_send_reply(APP_WAVEFORM_CMD_CALIB,
                                APP_WAVEFORM_ERROR_BUSY);
        return;
    }
    result = app_waveform_calib_write(channel, segments, x, k, b);
    if(result == -1) {
        app_waveform_send_reply(APP_WAVEFORM_CMD_CALIB,
                                APP_WAVEFORM_ERROR_TABLE_FORMAT);
        return;
    }
    if(result != 0) {
        app_waveform_send_reply(APP_WAVEFORM_CMD_CALIB,
                                APP_WAVEFORM_ERROR_FLASH);
        return;
    }
    app_waveform_send_reply(APP_WAVEFORM_CMD_CALIB, 0x00U);
    app_waveform_send_status();
}

/** @brief 处理0x04/0x03读分段表帧并回读应答。 */
static void app_waveform_handle_calib_read(const uint8_t *frame)
{
    const uint8_t channel = frame[6];
    app_waveform_calib_channel_t table;
    uint8_t segments;
    uint8_t enable;
    uint16_t offset = 7U;
    uint8_t index;

    if(channel > APP_WAVEFORM_CHANNEL_MAX) {
        app_waveform_send_reply(APP_WAVEFORM_CMD_CALIB, 0x05U);
        return;
    }
    app_waveform_calib_read(channel, &table, &segments, &enable);

    s_reply[0] = 0xFEU;
    s_reply[1] = 0xFEU;
    s_reply[2] = 0xFEU;
    s_reply[3] = 0x68U;
    s_reply[4] = APP_WAVEFORM_CMD_CALIB;
    s_reply[5] = 0x03U;
    s_reply[6] = channel;
    s_reply[7] = segments;
    for(index = 0U; index < segments; index++) {
        app_waveform_write_le32(&s_reply[offset], (uint32_t)table.x[index]);
        app_waveform_write_le32(&s_reply[offset + 4U], (uint32_t)table.k[index]);
        app_waveform_write_le32(&s_reply[offset + 8U], (uint32_t)table.b[index]);
        offset = (uint16_t)(offset + 12U);
    }
    app_waveform_write_le32(&s_reply[offset], app_waveform_calib_revision());
    offset = (uint16_t)(offset + 4U);
    s_reply[offset++] = enable;
    (void)app_net_send_bytes(APP_NET_PORT_ACTIVE, s_reply, offset);
}

/** @brief 处理0x04/0x04使能/旁路与0x04/0x05恢复默认。 */
static void app_waveform_handle_calib_control(const uint8_t *frame)
{
    const uint8_t sub = frame[5];
    const uint8_t channel = frame[6];
    int32_t result;

    if(channel > APP_WAVEFORM_CHANNEL_MAX) {
        app_waveform_send_reply(APP_WAVEFORM_CMD_CALIB, 0x05U);
        return;
    }
    if(app_waveform_test_busy() != 0U) {
        app_waveform_send_reply(APP_WAVEFORM_CMD_CALIB,
                                APP_WAVEFORM_ERROR_BUSY);
        return;
    }
    if(sub == 0x04U) {
        result = app_waveform_calib_set_enable(channel, frame[7]);
    } else {
        result = app_waveform_calib_reset_default(channel);
    }
    app_waveform_send_reply(
        APP_WAVEFORM_CMD_CALIB,
        (result == 0) ? 0x00U : APP_WAVEFORM_ERROR_FLASH);
    app_waveform_send_status();
}

/** @brief 分发已收齐的波形命令帧。 */
static void app_waveform_process_command(const app_waveform_cmd_t *cmd)
{
    switch(cmd->data[4]) {
    case APP_WAVEFORM_CMD_CONFIG:
        app_waveform_handle_config(cmd->data);
        break;
    case APP_WAVEFORM_CMD_STARTSTOP:
        app_waveform_handle_startstop(cmd->data);
        break;
    case APP_WAVEFORM_CMD_CALIB:
        switch(cmd->data[5]) {
        case 0x02U:
            app_waveform_handle_calib_write(cmd->data);
            break;
        case 0x03U:
            app_waveform_handle_calib_read(cmd->data);
            break;
        case 0x04U:
        case 0x05U:
            app_waveform_handle_calib_control(cmd->data);
            break;
        default:
            app_waveform_send_reply(APP_WAVEFORM_CMD_CALIB, 0x02U);
            break;
        }
        break;
    default:
        /* 收帧阶段已过滤非法命令字，此处为防御。 */
        app_waveform_send_reply(cmd->data[4], 0x02U);
        break;
    }
}

void app_waveform_task(void *argument)
{
    app_waveform_cmd_t cmd;
    uint8_t channel;

    (void)argument;

    (void)app_waveform_calib_init();
    memset(s_channel, 0, sizeof(s_channel));
    for(channel = 0U; channel < APP_WAVEFORM_CHANNEL_COUNT; channel++) {
        s_channel[channel].width = APP_WAVEFORM_WIDTH_INT16;
        s_channel[channel].divider = 6U; /* 默认约1.1kSPS。 */
    }
    s_state = APP_WAVEFORM_STATE_IDLE;
    s_initialized = 1U;
    s_test_busy_last = app_waveform_test_busy();

    while(1) {
        /* 1. 命令处理（阻塞等待替代固定轮询，降低空转功耗）。 */
        if(app_waveform_net_take(&cmd,
                                 pdMS_TO_TICKS(APP_WAVEFORM_TASK_PERIOD_MS))) {
            do {
                app_waveform_process_command(&cmd);
            } while(app_waveform_net_take(&cmd, 0U));
        }

        /* 2. 试验忙闲切换：忙→暂停tap清缓冲；闲→恢复。 */
        {
            const uint8_t busy = app_waveform_test_busy();
            if(busy != s_test_busy_last) {
                s_test_busy_last = busy;
                if(busy != 0U) {
                    s_state = (app_waveform_any_enabled() != 0U)
                                  ? APP_WAVEFORM_STATE_TEST_BUSY_PAUSED
                                  : APP_WAVEFORM_STATE_IDLE;
                } else if(app_waveform_any_enabled() != 0U) {
                    s_state = APP_WAVEFORM_STATE_UPLOADING;
                } else {
                    s_state = APP_WAVEFORM_STATE_IDLE;
                }
                app_waveform_flush_rings();
                app_waveform_send_status();
            }
        }

        /* 3. 组包上送（仅上传态）。 */
        if(s_state == APP_WAVEFORM_STATE_UPLOADING) {
            for(channel = 0U; channel < APP_WAVEFORM_CHANNEL_COUNT;
                channel++) {
                if(s_channel[channel].upload_enable != 0U) {
                    (void)app_waveform_flush_channel(channel);
                }
            }
        }
    }
}
