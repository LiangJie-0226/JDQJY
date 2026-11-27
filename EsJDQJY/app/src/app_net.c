/*
 * 文件名称：app_net.c
 *
 * 模块说明：
 *   app_net 是应用层网络服务模块，统一管理 RMII TCP client。
 *   该模块负责链路初始化、连接维护、数据接收分发以及发送队列管理。
 *
 * 当前设计原则：
 *   1. 所有底层 TCP/socket 操作都集中在 net_task 中执行。
 *   2. 业务模块不直接访问 tcp_client，而是通过 app_net_send()/app_net_send_bytes() 发送数据。
 *   3. 接收侧按原始字节流分发给业务层，不再在 app_net 内部做文本协议解析。
 *   4. 发送侧同时兼容文本消息发送和原始字节发送。
 */

#include "app_net.h"
#include "app_network_config.h"
#include "app_task.h"                       /* 网络日志和任务级公共配置。 */
#include "bus_protocol.h"                   /* BACP心跳帧封装、CRC和流式解析。 */
#include "bus_relay_test.h"                 /* 继电器测试业务命令和负载定义。 */
#include "app_relay_test.h"                 /* 三种试验START_TEST异步投递入口。 */
#include "app_waveform_net.h"               /* 波形协议FEFEFE68分流器。 */
#include "usb_debug.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/*
 * 板卡 ID（1 基，范围 1..8）。
 * 与 Qt 端 BacpHeartbeatCodec::parseSlot 约定的心跳帧 param[0] 一致：
 * 上位机按此值 - 1 得到 0 基槽位(0..7) 路由到对应工位卡片。
 * 实际部署中每块 GD32H7 物理板应填入各自拨码/配置对应的 1..8，
 * 建议在 app_net_config.h 中按板卡分别定义。
 */

#if (APP_NET_ENABLE_RMII != 0)
#include "netconf.h"
#include "lwip/netif.h"
#endif

/*
 * 发送队列中的单条消息结构。
 *
 * 字段说明：
 *   type    : 文本协议消息类型，仅在 is_raw=0 时有效。
 *   is_raw  : 1 表示原始字节发送，0 表示文本消息发送。
 *   raw_len : 原始字节长度。
 *   raw_data: 原始字节缓冲区。
 *   payload : 文本消息缓冲区。
 */
typedef struct
{
    tcp_client_msg_type_t type;
    uint8_t is_raw;
    uint16_t raw_len;
    uint8_t raw_data[APP_NET_TX_PAYLOAD_SIZE];
    char payload[APP_NET_TX_PAYLOAD_SIZE];
} app_net_tx_msg_t;

/*
 * 单个物理网口的运行时对象。
 *
 * 字段说明：
 *   port                : 底层网口类型。
 *   client              : 当前网口对应的 tcp_client 对象。
 *   tx_queue            : 当前网口独立发送队列。
 *   ready               : 当前链路是否初始化完成。
 *   last_reconnect_tick : 最近一次尝试重连的时间点。
 *   name                : 日志显示名称。
 */
typedef struct
{
    tcp_client_port_t port;
    tcp_client_t client;
    QueueHandle_t tx_queue;
    uint8_t ready;
    TickType_t last_reconnect_tick;
    tcp_client_state_t last_logged_state;
    uint8_t last_tcp_enable;
    uint8_t last_link_up;
    bus_parser_t bacp_parser;
    TickType_t last_heartbeat_tx_tick;
    TickType_t last_heartbeat_ack_tick;
    uint8_t heartbeat_seq;
    uint8_t heartbeat_waiting_ack;
    const char *name;
} app_net_link_t;

/* APP_NET_PORT_ACTIVE 默认映射到 RMII。 */
static app_net_port_t s_default_port = APP_NET_PORT_RMII;

/*
 * TCP客户端运行时开关，默认启动。
 * TCP连接建立后由app_net主动发送BACP心跳；继电器测试业务命令仍由独立业务层处理。
 */
volatile uint8_t g_app_net_tcp_client_enable = 1U;

/* RMII物理网口运行时对象。 */
static app_net_link_t s_rmii = {0};

/*
 * 当前正在执行接收回调的底层网口。
 * 由于 tcp_client_raw_poll() 的回调不带 user_arg，这里用静态变量传递来源网口。
 */
static tcp_client_port_t s_rx_port = TCP_CLIENT_PORT_LWIP;
/** @brief 业务异步上报帧序号；由网络发送端单调递增。 */
static uint8_t s_relay_event_sequence;
#if (APP_NET_RELAY_METRIC_UPLOAD_ENABLE != 0U)
/** @brief 试验任务到网络任务的紧凑结构化指标队列。 */
static QueueHandle_t s_relay_result_queue;
#endif
/** @brief 指标结果因队列满而丢弃的累计计数。 */
static uint32_t s_relay_result_drop_count;

/** @brief 计算配置快照使用的CRC-32/ISO-HDLC。 */
static uint32_t app_net_crc32_iso_hdlc(const uint8_t *data, uint16_t length)
{
    uint32_t crc = 0xFFFFFFFFUL;
    uint16_t index;
    uint8_t bit;

    for(index = 0U; index < length; index++) {
        crc ^= data[index];
        for(bit = 0U; bit < 8U; bit++) {
            crc = ((crc & 1U) != 0U) ?
                  ((crc >> 1U) ^ 0xEDB88320UL) : (crc >> 1U);
        }
    }
    return crc ^ 0xFFFFFFFFUL;
}

#if (APP_NET_RELAY_METRIC_UPLOAD_ENABLE != 0U)
/** @brief 将试验结果编码为BACP METRIC_RESULT并投递网络发送队列。 */
static void app_net_relay_result_handler(const app_relay_test_result_t *result,
                                         void *user_context)
{
    (void)user_context;
    if((result == NULL) || (s_relay_result_queue == NULL)) {
        return;
    }
    /*
     * 每轮每项指标都必须进入上报队列。预留20 ms仅用于吸收网络任务临时
     * 占用；正常情况下队列有空间会立即返回，不改变继电器动作时间戳。
     */
    if(xQueueSend(s_relay_result_queue, result, pdMS_TO_TICKS(20U)) != pdPASS) {
        s_relay_result_drop_count++;
    }
}

/** @brief 把结果队首的一项编码为BACP METRIC_RESULT并投递发送队列。
 *  @return 1表示已成功投递一帧；0表示结果队列为空或发送队列暂满。
 */
static uint8_t app_net_process_relay_result_queue(void)
{
    app_relay_test_result_t result;
    bus_frame_header_t header;
    uint8_t payload[BUS_RELAY_METRIC_RESULT_PAYLOAD_SIZE];
    uint8_t frame[BUS_PROTOCOL_OVERHEAD + BUS_RELAY_METRIC_RESULT_PAYLOAD_SIZE];
    int32_t frame_length;

    if((s_relay_result_queue == NULL) ||
       (xQueuePeek(s_relay_result_queue, &result, 0U) != pdPASS)) {
        return 0U;
    }
    (void)memset(payload, 0, sizeof(payload));
    bus_relay_write_le32(&payload[0], result.task_id);
    bus_relay_write_le16(&payload[4], result.cycle_index);
    payload[6] = 0U; /* 当前内置流程尚未携带XML步骤号。 */
    payload[7] = result.item_bit;
    payload[8] = result.channel;
    payload[9] = result.unit;
    payload[10] = result.valid;
    /* MCU只计算物理指标；result固定为0，由Qt按数据库规则判定。 */
    payload[11] = BUS_RELAY_METRIC_RESULT_UNKNOWN;
    bus_relay_write_le32(&payload[12], (uint32_t)result.value);
    bus_relay_write_le32(&payload[16],
        (uint32_t)(xTaskGetTickCount() * (TickType_t)portTICK_PERIOD_MS * 1000U));
    bus_relay_write_le32(&payload[20], result.fault_flags);

    (void)memset(&header, 0, sizeof(header));
    header.cmd = BUS_RELAY_CMD_METRIC_RESULT;
    header.channel_id = BUS_PROTOCOL_GLOBAL_CHANNEL;
    header.seq_no = ++s_relay_event_sequence;
    header.param[BUS_RELAY_PARAM_TEST_MODE_INDEX] = result.mode;
    header.payload_len = BUS_RELAY_METRIC_RESULT_PAYLOAD_SIZE;
    frame_length = bus_protocol_pack(&header, payload, frame,
                                     (uint16_t)sizeof(frame));
    if((frame_length <= 0) ||
       (app_net_send_bytes(APP_NET_PORT_ACTIVE, frame,
                           (uint16_t)frame_length) != 0)) {
        /*
         * Note 31: 发送队列暂满时保留结果队首，下一次网络轮询重试。
         * 禁止先出队再忽略发送失败，否则突发上报会形成不可恢复的指标缺口。
         */
        return 0U;
    }

    /* 仅当完整BACP帧已进入发送队列后，才从结果队列确认删除。 */
    (void)xQueueReceive(s_relay_result_queue, &result, 0U);
    return 1U;
}

/*
 * Note 30: TEST_FINISHED 必须晚于全部 METRIC_RESULT 发送。
 * 完成回调在继电器任务上下文直发会插队到结果队列之前，Qt 先判定
 * 任务结束并忽略随后到达的尾部指标（实测每次丢最后一轮释放指标
 * 尾部9条）。这里改为：回调仅缓存完成帧并挂起，由网络任务排空
 * 结果队列后补发。发送队列拥塞时保留结果与完成帧，等待链路恢复。
 */
static volatile uint8_t s_finished_pending;              /**< 跨任务共享的完成帧待发标志。 */
static uint8_t s_finished_frame[BUS_PROTOCOL_OVERHEAD + BUS_RELAY_TEST_FINISHED_PAYLOAD_SIZE];
static uint16_t s_finished_frame_length;                 /**< 缓存完成帧长度。 */

/** @brief 排空结果队列后补发挂起的TEST_FINISHED。 */
static void app_net_flush_pending_finished(void)
{
    uint8_t budget = 8U;

    /* 挂起期间加速搬运：每次轮询最多8条，尽快让位给完成帧。 */
    while((budget > 0U) && (app_net_process_relay_result_queue() != 0U)) {
        budget--;
    }
    if((s_relay_result_queue != NULL) &&
       (uxQueueMessagesWaiting(s_relay_result_queue) == 0U)) {
        /* 完成帧也必须确认进入发送队列；队列满则保留到下次轮询。 */
        if(app_net_send_bytes(APP_NET_PORT_ACTIVE, s_finished_frame,
                              s_finished_frame_length) == 0) {
            s_finished_pending = 0U;
        }
    }
}
#endif /* APP_NET_RELAY_METRIC_UPLOAD_ENABLE */

/** @brief 试验状态回调：编码 STATE_CHANGED(0x30) 上送。 */
static void app_net_relay_state_handler(uint32_t task_id,
                                        uint8_t mode,
                                        uint8_t state,
                                        uint8_t step_order,
                                        uint16_t cycle_index,
                                        uint16_t progress_permille,
                                        void *user_context)
{
    bus_frame_header_t header;
    uint8_t payload[BUS_RELAY_STATE_PAYLOAD_SIZE];
    uint8_t frame[BUS_PROTOCOL_OVERHEAD + BUS_RELAY_STATE_PAYLOAD_SIZE];
    int32_t frame_length;

    (void)user_context;
    (void)memset(payload, 0, sizeof(payload));
    bus_relay_write_le32(&payload[0], task_id);
    payload[4] = state;
    payload[5] = step_order;
    bus_relay_write_le16(&payload[6], cycle_index);
    bus_relay_write_le16(&payload[8], progress_permille);
    payload[10] = BUS_RELAY_METRIC_RESULT_UNKNOWN;
    bus_relay_write_le32(&payload[12],
        (uint32_t)(xTaskGetTickCount() * (TickType_t)portTICK_PERIOD_MS * 1000U));

    (void)memset(&header, 0, sizeof(header));
    header.cmd = BUS_RELAY_CMD_STATE_CHANGED;
    header.channel_id = BUS_PROTOCOL_GLOBAL_CHANNEL;
    header.seq_no = ++s_relay_event_sequence;
    header.param[BUS_RELAY_PARAM_TEST_MODE_INDEX] = mode;
    header.payload_len = BUS_RELAY_STATE_PAYLOAD_SIZE;
    frame_length = bus_protocol_pack(&header, payload, frame,
                                     (uint16_t)sizeof(frame));
    if(frame_length > 0) {
        (void)app_net_send_bytes(APP_NET_PORT_ACTIVE, frame,
                                 (uint16_t)frame_length);
    }
}

/** @brief 试验完成回调：编码 TEST_FINISHED(0x36) 上送。 */
static void app_net_relay_finished_handler(uint32_t task_id,
                                           uint8_t result,
                                           uint8_t final_state,
                                           uint16_t completed_cycles,
                                           uint16_t pass_metric_mask,
                                           uint16_t fail_metric_mask,
                                           uint16_t fault_code,
                                           void *user_context)
{
    bus_frame_header_t header;
    uint8_t payload[BUS_RELAY_TEST_FINISHED_PAYLOAD_SIZE];
    uint8_t frame[BUS_PROTOCOL_OVERHEAD + BUS_RELAY_TEST_FINISHED_PAYLOAD_SIZE];
    int32_t frame_length;

    (void)user_context;
    (void)memset(payload, 0, sizeof(payload));
    bus_relay_write_le32(&payload[0], task_id);
    payload[4] = result;
    payload[5] = final_state;
    bus_relay_write_le16(&payload[6], completed_cycles);
    bus_relay_write_le16(&payload[8], pass_metric_mask);
    bus_relay_write_le16(&payload[10], fail_metric_mask);
    bus_relay_write_le16(&payload[12], fault_code);

    (void)memset(&header, 0, sizeof(header));
    header.cmd = BUS_RELAY_CMD_TEST_FINISHED;
    header.channel_id = BUS_PROTOCOL_GLOBAL_CHANNEL;
    header.seq_no = ++s_relay_event_sequence;
    header.payload_len = BUS_RELAY_TEST_FINISHED_PAYLOAD_SIZE;
    frame_length = bus_protocol_pack(&header, payload, frame,
                                     (uint16_t)sizeof(frame));
#if (APP_NET_RELAY_METRIC_UPLOAD_ENABLE != 0U)
    /* Note 30: 不直发，缓存后等结果队列排空再发（见flush_pending_finished）。
     * 完成标志最后置位并加DMB，保证网络任务看到挂起时帧数据已完整。 */
    if((frame_length > 0) && (s_finished_pending == 0U)) {
        (void)memcpy(s_finished_frame, frame, (size_t)frame_length);
        s_finished_frame_length = (uint16_t)frame_length;
        __DMB();
        s_finished_pending = 1U;
    }
#else
    if(frame_length > 0) {
        (void)app_net_send_bytes(APP_NET_PORT_ACTIVE, frame,
                                 (uint16_t)frame_length);
    }
#endif
}

/** @brief 将统一故障事件编码为FAULT_EVENT；该回调不执行任何硬件动作。 */
static void app_net_relay_fault_handler(uint32_t task_id,
                                        uint16_t fault_code,
                                        uint8_t state,
                                        uint8_t step_order,
                                        uint32_t detail,
                                        uint16_t cycle_index,
                                        uint8_t severity,
                                        void *user_context)
{
    bus_frame_header_t header;
    uint8_t payload[BUS_RELAY_FAULT_EVENT_PAYLOAD_SIZE];
    uint8_t frame[BUS_PROTOCOL_OVERHEAD + BUS_RELAY_FAULT_EVENT_PAYLOAD_SIZE];
    int32_t frame_length;

    (void)user_context;
    (void)memset(payload, 0, sizeof(payload));
    bus_relay_write_le32(&payload[0], task_id);
    bus_relay_write_le16(&payload[4], fault_code);
    payload[6] = state;
    payload[7] = step_order;
    bus_relay_write_le32(&payload[8], detail);
    bus_relay_write_le16(&payload[12], cycle_index);
    payload[14] = severity;
    (void)memset(&header, 0, sizeof(header));
    header.cmd = BUS_RELAY_CMD_FAULT_EVENT;
    header.channel_id = BUS_PROTOCOL_GLOBAL_CHANNEL;
    header.seq_no = ++s_relay_event_sequence;
    header.payload_len = BUS_RELAY_FAULT_EVENT_PAYLOAD_SIZE;
    frame_length = bus_protocol_pack(&header, payload, frame,
                                     (uint16_t)sizeof(frame));
    if(frame_length > 0) {
        (void)app_net_send_bytes(APP_NET_PORT_ACTIVE, frame,
                                 (uint16_t)frame_length);
    }
}

/** @brief 解析并保存SET_TEST_CONFIG配置快照。 */
static uint8_t app_net_apply_test_config(const uint8_t *payload,
                                         uint16_t payload_length)
{
    app_relay_test_config_t config;
    uint8_t metric_count;
    uint16_t expected_length;
    uint32_t supplied_crc;
    uint32_t calculated_crc;
    uint32_t index;

    if((payload == NULL) ||
       (payload_length < (BUS_RELAY_CONFIG_HEADER_SIZE +
                          BUS_RELAY_CONFIG_CRC_SIZE))) {
        return 0U;
    }
    /* 当前固件只接受配置版本1，避免按错误字段布局解释后续阈值。 */
    if(bus_relay_read_le16(&payload[4]) != 1U) {
        return 0U;
    }
    metric_count = payload[62];
    if(metric_count > BUS_RELAY_METRIC_RULE_MAX_COUNT) {
        return 0U;
    }
    expected_length = (uint16_t)(BUS_RELAY_CONFIG_HEADER_SIZE +
                      ((uint16_t)metric_count * BUS_RELAY_METRIC_RULE_SIZE) +
                      BUS_RELAY_CONFIG_CRC_SIZE);
    if(payload_length != expected_length) {
        return 0U;
    }
    supplied_crc = bus_relay_read_le32(&payload[expected_length - 4U]);
    calculated_crc = app_net_crc32_iso_hdlc(payload,
                                             (uint16_t)(expected_length - 4U));
    if(supplied_crc != calculated_crc) {
        return 0U;
    }

    (void)memset(&config, 0, sizeof(config));
    config.task_id = bus_relay_read_le32(&payload[0]);
    config.test_mode = payload[6];
    config.contact_groups = payload[7];
    config.enabled_metric_mask = bus_relay_read_le16(&payload[16]);
    config.required_metric_mask = bus_relay_read_le16(&payload[18]);
    config.start_voltage_mv = bus_relay_read_le_i32(&payload[20]);
    config.max_voltage_mv = bus_relay_read_le_i32(&payload[24]);
    config.step_voltage_mv = bus_relay_read_le_i32(&payload[28]);
    config.rated_voltage_mv = bus_relay_read_le_i32(&payload[32]);
    config.stable_time_ms = bus_relay_read_le32(&payload[40]);
    /* 轮询间隔0表示沿用固件500ms缺省；上限1小时防误配置长时间挂起。 */
    config.cycle_delay_ms = bus_relay_read_le32(
        &payload[BUS_RELAY_CONFIG_CYCLE_DELAY_OFFSET]);
    if(config.cycle_delay_ms > 3600000U) {
        return 0U;
    }
    if(config.cycle_delay_ms == 0U) {
        config.cycle_delay_ms = APP_RELAY_TEST_AGING_CYCLE_DELAY_MS;
    }
    config.energize_time_ms = bus_relay_read_le32(&payload[48]);
    config.deenergize_time_ms = bus_relay_read_le32(&payload[52]);
    config.action_timeout_ms = bus_relay_read_le32(&payload[56]);
    config.cycle_count = bus_relay_read_le16(&payload[60]);
    config.metric_count = metric_count;
    config.config_crc32 = supplied_crc;
    for(index = 0U; index < metric_count; index++) {
        const uint8_t *wire = &payload[BUS_RELAY_CONFIG_HEADER_SIZE +
                                      index * BUS_RELAY_METRIC_RULE_SIZE];
        app_relay_test_metric_rule_t *rule = &config.rules[index];
        rule->item_bit = wire[0];
        rule->channel = wire[1];
        rule->flags = wire[2];
        rule->unit = wire[3];
        rule->min_value = bus_relay_read_le_i32(&wire[4]);
        rule->max_value = bus_relay_read_le_i32(&wire[8]);
        rule->link_id = bus_relay_read_le32(&wire[12]);
    }
    return app_relay_test_set_config(&config);
}

/** @brief 校验SET_TEST_PLAN线路格式、CRC32并保存最多32步的不可变计划快照。 */
static uint8_t app_net_apply_test_plan(const uint8_t *payload,
                                       uint16_t payload_length,
                                       uint8_t test_mode)
{
    app_relay_test_plan_t plan;
    uint8_t step_count;
    uint16_t expected_length;
    uint32_t supplied_crc;
    uint32_t index;

    if((payload == NULL) ||
       (payload_length < (BUS_RELAY_PLAN_HEADER_SIZE + BUS_RELAY_PLAN_CRC_SIZE))) {
        return 0U;
    }
    step_count = payload[6];
    if((step_count == 0U) || (step_count > BUS_RELAY_PLAN_MAX_STEP_COUNT)) {
        return 0U;
    }
    expected_length = (uint16_t)(BUS_RELAY_PLAN_HEADER_SIZE +
                      ((uint16_t)step_count * BUS_RELAY_PLAN_STEP_SIZE) +
                      BUS_RELAY_PLAN_CRC_SIZE);
    if(payload_length != expected_length) {
        return 0U;
    }
    supplied_crc = bus_relay_read_le32(&payload[expected_length - 4U]);
    if((supplied_crc == 0U) ||
       (supplied_crc != app_net_crc32_iso_hdlc(payload,
                            (uint16_t)(expected_length - 4U)))) {
        return 0U;
    }

    (void)memset(&plan, 0, sizeof(plan));
    plan.task_id = bus_relay_read_le32(&payload[0]);
    plan.plan_version = bus_relay_read_le16(&payload[4]);
    plan.step_count = step_count;
    plan.safety_finalize_version = payload[7];
    plan.cycle_first_order = payload[8];
    plan.cycle_last_order = payload[9];
    plan.cycle_count = bus_relay_read_le16(&payload[10]);
    plan.plan_crc32 = supplied_crc;
    plan.test_mode = test_mode;
    for(index = 0U; index < step_count; index++) {
        const uint8_t *wire = &payload[BUS_RELAY_PLAN_HEADER_SIZE +
                                      index * BUS_RELAY_PLAN_STEP_SIZE];
        app_relay_test_plan_step_t *step = &plan.steps[index];
        step->order = wire[0];
        step->action = wire[1];
        step->owner = wire[2];
        step->flags = wire[3];
        step->state = (int8_t)wire[4];
        step->argument0 = bus_relay_read_le_i32(&wire[8]);
        step->argument1 = bus_relay_read_le_i32(&wire[12]);
    }
    return app_relay_test_set_plan(&plan);
}

/* 将TCP状态转换为便于串口观察的中文文本。 */
static const char *app_net_state_text(tcp_client_state_t state)
{
    switch(state) {
    case TCP_CLIENT_STATE_IDLE:
        return "空闲";
    case TCP_CLIENT_STATE_CONNECTING:
        return "连接中";
    case TCP_CLIENT_STATE_CONNECTED:
        return "已连接";
    case TCP_CLIENT_STATE_ERROR:
        return "错误";
    default:
        return "未知";
    }
}

/*
 * 函数名称：app_net_log
 * 功能说明：输出 app_net 模块调试日志。
 * 参数 fmt：printf 风格格式字符串。
 * 返回值：1表示RMII链路对象初始化完成，0表示初始化失败。
 *
 * 说明：
 *   仅在 APP_LOG_NET_ENABLE 非 0 时生效。
 */
static void app_net_log(const char *fmt, ...)
{
#if (APP_LOG_NET_ENABLE != 0)
    char line[160];
    va_list ap;
    int len;

    va_start(ap, fmt);
    len = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);

    if(len > 0) {
        if(len >= (int)sizeof(line)) {
            len = (int)sizeof(line) - 1;
        }
        (void)usb_debug_write((const uint8_t *)line, (uint16_t)len);
    }
#else
    (void)fmt;
#endif
}

/*
 * 函数名称：app_net_from_tcp_port
 * 功能说明：把底层 tcp_client 网口类型转换为应用层网口类型。
 * 参数 port：底层网口枚举。
 * 返回值：APP_NET_PORT_RMII。
 */
static app_net_port_t app_net_from_tcp_port(tcp_client_port_t port)
{
    (void)port;
    return APP_NET_PORT_RMII;
}

/*
 * 函数名称：app_net_get_link
 * 功能说明：根据应用层网口获取对应链路对象。
 * 参数 port：应用层目标网口。
 * 返回值：链路对象指针，失败返回 NULL。
 */
static app_net_link_t *app_net_get_link(app_net_port_t port)
{
    if(port == APP_NET_PORT_ACTIVE) {
        port = s_default_port;
    }

    if(port == APP_NET_PORT_RMII) {
        return &s_rmii;
    }

    return NULL;
}

/*
 * 函数名称：app_net_hw_init
 * 功能说明：初始化指定网口的硬件和协议栈。
 * 参数 port：底层网口类型。
 * 返回值：1 表示成功，0 表示失败。
 */
static uint8_t app_net_hw_init(tcp_client_port_t port)
{
    if(port == TCP_CLIENT_PORT_LWIP) {
#if (APP_NET_ENABLE_RMII != 0)
        app_net_log("[网络][RMII] 开始复位外部PHY\r\n");
        netconf_phy_reset();
        app_net_log("[网络][RMII] 外部PHY复位完成，开始初始化ENET和lwIP\r\n");
        return (netconf_init() == 1U) ? 1U : 0U;
#else
        return 0U;
#endif
    }

    return 0U;
}

/*
 * 函数名称：app_net_link_is_up
 * 功能说明：查询物理链路是否已建立。
 * 参数 port：底层网口类型。
 * 返回值：1 表示链路可用，0 表示链路不可用。
 */
static uint8_t app_net_link_is_up(tcp_client_port_t port)
{
    if(port == TCP_CLIENT_PORT_LWIP) {
#if (APP_NET_ENABLE_RMII != 0)
        return (uint8_t)netif_is_link_up(&g_rmii_netif);
#else
        return 0U;
#endif
    }

    return 0U;
}

/*
 * 函数名称：app_net_fill_config
 * 功能说明：根据网口类型填充 tcp_client 配置。
 * 参数 config：输出配置结构体。
 * 参数 port：底层网口类型。
 * 返回值：无。
 */
static void app_net_fill_config(tcp_client_config_t *config, tcp_client_port_t port)
{
    memset(config, 0, sizeof(*config));
    config->port = port;
    config->remote_port = APP_NET_TCP_REMOTE_PORT;

    config->remote_ip[0] = APP_NET_REMOTE_IP0;
    config->remote_ip[1] = APP_NET_REMOTE_IP1;
    config->remote_ip[2] = APP_NET_REMOTE_IP2;
    config->remote_ip[3] = APP_NET_REMOTE_IP3;
}

/*
 * 函数名称：app_net_link_reset
 * 功能说明：复位链路对象状态。
 * 参数 link：待复位链路对象。
 * 返回值：无。
 */
static void app_net_link_reset(app_net_link_t *link)
{
    link->ready = 0U;
    link->last_reconnect_tick = 0U;
    link->last_logged_state = TCP_CLIENT_STATE_IDLE;
    link->last_tcp_enable = (g_app_net_tcp_client_enable != 0U) ? 1U : 0U;
    link->last_link_up = 0xFFU;
    bus_protocol_parse_init(&link->bacp_parser);
    link->last_heartbeat_tx_tick = 0U;
    link->last_heartbeat_ack_tick = 0U;
    link->heartbeat_seq = 0U;
    link->heartbeat_waiting_ack = 0U;
}

/*
 * 函数名称：app_net_tcp_connection_log
 * 功能说明：按独立调试开关输出TCP客户端连接生命周期日志。
 * 参数 fmt：printf风格格式字符串。
 * 返回值：无。
 *
 * 说明：正式版本默认关闭；临时排查连接问题时才启用，不打印DMA收发状态。
 */
static void app_net_tcp_connection_log(const char *fmt, ...)
{
#if (APP_NET_TCP_CONNECTION_LOG_ENABLE != 0U)
    char line[160];
    va_list ap;
    int len;

    va_start(ap, fmt);
    len = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);

    if(len > 0) {
        if(len >= (int)sizeof(line)) {
            len = (int)sizeof(line) - 1;
        }
        (void)usb_debug_write((const uint8_t *)line, (uint16_t)len);
    }
#else
    (void)fmt;
#endif
}

/*
 * 函数名称：app_net_link_init
 * 功能说明：初始化单个链路对象。
 * 参数 link：链路对象。
 * 参数 port：底层网口类型。
 * 参数 name：日志名称。
 * 返回值：1 表示成功，0 表示失败。
 */
static uint8_t app_net_link_init(app_net_link_t *link, tcp_client_port_t port, const char *name)
{
    tcp_client_config_t config;

    link->port = port;
    link->name = name;
    link->tx_queue = xQueueCreate(APP_NET_TX_QUEUE_LENGTH, sizeof(app_net_tx_msg_t));
    if(link->tx_queue == NULL) {
        app_net_log("[网络][%s] 发送队列创建失败\r\n", name);
        return 0U;
    }

    if(app_net_hw_init(port) == 0U) {
        app_net_log("[网络][%s] 硬件或协议栈初始化失败\r\n", name);
        app_net_tcp_connection_log("[TCP客户端] 网络初始化失败，未创建TCP连接\r\n");
        /* 初始化失败不保留约8KB发送队列，避免故障模块长期占用FreeRTOS堆。 */
        vQueueDelete(link->tx_queue);
        link->tx_queue = NULL;
        return 0U;
    }

    app_net_fill_config(&config, port);
    tcp_client_init(&link->client, &config);
    link->ready = 1U;
    link->last_logged_state = link->client.state;
    link->last_tcp_enable = (g_app_net_tcp_client_enable != 0U) ? 1U : 0U;
    link->last_reconnect_tick = xTaskGetTickCount() - pdMS_TO_TICKS(APP_NET_TCP_RECONNECT_MS);
    const uint8_t *local_ip = app_network_config_active()->ip;
    app_net_log("[网络][%s] 初始化成功，本机=%u.%u.%u.%u，服务器=%u.%u.%u.%u:%u\r\n",
                name,
                local_ip[0], local_ip[1], local_ip[2], local_ip[3],
                config.remote_ip[0], config.remote_ip[1], config.remote_ip[2], config.remote_ip[3],
                config.remote_port);
    app_net_log("[网络][%s][TCP] 客户端启动开关=%u（0=关闭，1=启动）\r\n",
                name,
                (unsigned int)link->last_tcp_enable);
    app_net_tcp_connection_log(
        "[TCP客户端] 已启用，目标服务器=%u.%u.%u.%u:%u，等待物理链路\r\n",
        config.remote_ip[0], config.remote_ip[1],
        config.remote_ip[2], config.remote_ip[3], config.remote_port);
    return 1U;
}

/*
 * 函数名称：app_net_raw_cb
 * 功能说明：底层原始字节接收回调。
 * 参数 data：本次收到的字节流。
 * 参数 len：本次收到的字节长度。
 * 返回值：无。
 *
 * 说明：
 *   回调只进行BACP流式组帧和命令分发，不执行继电器控制或指标计算。
 */
static void app_net_bacp_frame_handler(const bus_frame_header_t *header,
                                       const uint8_t *payload,
                                       void *user_arg)
{
    app_net_link_t *link = (app_net_link_t *)user_arg;

    if((link == NULL) || (header == NULL)) {
        return;
    }

    /* 配置快照先于START_TEST到达，并在网络任务内完成CRC和结构校验。 */
    if((header->cmd == BUS_RELAY_CMD_SET_TEST_CONFIG) &&
       (header->channel_id == BUS_PROTOCOL_GLOBAL_CHANNEL)) {
        uint8_t accepted = app_net_apply_test_config(payload, header->payload_len);
        app_net_log("[BACP][启动02] SET_TEST_CONFIG %s，负载=%uB，模式=%u\r\n",
                    (accepted != 0U) ? "已保存" : "被拒绝",
                    (unsigned int)header->payload_len,
                    (unsigned int)header->param[BUS_RELAY_PARAM_TEST_MODE_INDEX]);
        return;
    }

    /* 计划只接收白名单定长步骤；XML文本绝不进入固件。 */
    if((header->cmd == BUS_RELAY_CMD_SET_TEST_PLAN) &&
       (header->channel_id == BUS_PROTOCOL_GLOBAL_CHANNEL)) {
        uint8_t accepted = app_net_apply_test_plan(
            payload, header->payload_len,
            header->param[BUS_RELAY_PARAM_TEST_MODE_INDEX]);
        if(accepted == 0U) {
            app_relay_test_mark_plan_invalid();
        }
        app_net_log("[BACP][启动03] SET_TEST_PLAN %s，负载=%uB，模式=%u\r\n",
                    (accepted != 0U) ? "已保存" : "被拒绝",
                    (unsigned int)header->payload_len,
                    (unsigned int)header->param[BUS_RELAY_PARAM_TEST_MODE_INDEX]);
        return;
    }

    /* 综合校验只读取快照和硬件状态，返回后仍由Qt决定是否发送START_TEST。 */
    if((header->cmd == BUS_RELAY_CMD_VALIDATE_CONFIG) &&
       (header->channel_id == BUS_PROTOCOL_GLOBAL_CHANNEL) &&
       (header->payload_len == BUS_RELAY_VALIDATE_PAYLOAD_SIZE) &&
       (payload != NULL)) {
        uint32_t task_id = bus_relay_read_le32(&payload[0]);
        uint32_t config_crc32 = bus_relay_read_le32(&payload[4]);
        uint16_t error_code = BUS_RELAY_VALIDATE_OK;
        uint32_t detail = 0U;
        uint8_t validation_passed = app_relay_test_validate(
            task_id, config_crc32, &error_code, &detail);
        app_relay_test_status_t status;
        bus_frame_header_t ack_header;
        uint8_t ack_payload[BUS_RELAY_VALIDATE_ACK_PAYLOAD_SIZE];
        uint8_t ack_frame[BUS_PROTOCOL_OVERHEAD + BUS_RELAY_VALIDATE_ACK_PAYLOAD_SIZE];
        int32_t ack_length;

        app_relay_test_get_status(&status);
        (void)memset(ack_payload, 0, sizeof(ack_payload));
        bus_relay_write_le32(&ack_payload[0], task_id);
        bus_relay_write_le32(&ack_payload[4], config_crc32);
        /* 协议约定result=0表示通过，失败原因由error_code给出。 */
        ack_payload[8] = (validation_passed != 0U) ? 0U : 1U;
        ack_payload[9] = (validation_passed != 0U)
            ? BUS_RELAY_STATE_VALIDATE_CONFIG : BUS_RELAY_STATE_FAULT;
        bus_relay_write_le16(&ack_payload[10], error_code);
        bus_relay_write_le32(&ack_payload[12], detail);
        (void)memset(&ack_header, 0, sizeof(ack_header));
        ack_header.cmd = bus_cmd_to_ack(BUS_RELAY_CMD_VALIDATE_CONFIG);
        ack_header.protocol_type = header->protocol_type;
        ack_header.work_mode = header->work_mode;
        ack_header.channel_id = header->channel_id;
        ack_header.flags = BUS_FLAG_IS_ACK;
        if(validation_passed == 0U) {
            ack_header.flags |= BUS_FLAG_IS_ERR;
        }
        ack_header.seq_no = header->seq_no;
        ack_header.param[BUS_RELAY_PARAM_TEST_MODE_INDEX] =
            header->param[BUS_RELAY_PARAM_TEST_MODE_INDEX];
        ack_header.payload_len = BUS_RELAY_VALIDATE_ACK_PAYLOAD_SIZE;
        ack_length = bus_protocol_pack(&ack_header, ack_payload, ack_frame,
                                       (uint16_t)sizeof(ack_frame));
        if(ack_length > 0) {
            (void)app_net_send_bytes(app_net_from_tcp_port(link->port),
                                     ack_frame, (uint16_t)ack_length);
        }
        app_net_log("[BACP][启动05] VALIDATE_CONFIG %s，任务=%lu，CRC=0x%08lX，错误=%u，详情=0x%08lX\r\n",
                    (validation_passed != 0U) ? "通过" : "失败",
                    (unsigned long)task_id,
                    (unsigned long)config_crc32,
                    (unsigned int)error_code,
                    (unsigned long)detail);
        (void)status;
        return;
    }

    /* 电源应答必须由业务任务再次匹配task/request/target，网络层不推进流程。 */
    if((header->cmd == BUS_RELAY_CMD_POWER_APPLIED) &&
       (header->channel_id == BUS_PROTOCOL_GLOBAL_CHANNEL) &&
       (header->payload_len == BUS_RELAY_POWER_APPLIED_PAYLOAD_SIZE) &&
       (payload != NULL)) {
        (void)app_relay_test_apply_power(bus_relay_read_le32(&payload[0]),
                                         bus_relay_read_le32(&payload[4]),
                                         bus_relay_read_le_i32(&payload[8]),
                                         bus_relay_read_le_i32(&payload[12]),
                                         payload[16]);
        return;
    }

    /*
     * STEP_SEQUENCE_END是Qt主控步进扫描的结束信号（模式1）。网络层只
     * 校验长度并转交业务标志，回调内不执行延时、擦写等耗时操作。
     */
    if((header->cmd == BUS_RELAY_CMD_STEP_SEQUENCE_END) &&
       (header->channel_id == BUS_PROTOCOL_GLOBAL_CHANNEL) &&
       (header->payload_len == BUS_RELAY_STEP_SEQ_END_PAYLOAD_SIZE) &&
       (payload != NULL)) {
        (void)app_relay_test_notify_sequence_end(bus_relay_read_le32(&payload[0]));
        return;
    }

    /* STOP_TEST仅投递停止通知；重复停止由业务模块按任务号幂等处理。 */
    if((header->cmd == BUS_RELAY_CMD_STOP_TEST) &&
       (header->channel_id == BUS_PROTOCOL_GLOBAL_CHANNEL) &&
       (header->payload_len == BUS_RELAY_STOP_PAYLOAD_SIZE) &&
       (payload != NULL)) {
        uint8_t accepted = app_relay_test_request_stop(
            bus_relay_read_le32(&payload[0]), payload[4]);
        bus_frame_header_t ack_header = *header;
        uint8_t ack_frame[BUS_PROTOCOL_OVERHEAD + BUS_RELAY_STOP_PAYLOAD_SIZE];
        int32_t ack_length;
        ack_header.cmd = bus_cmd_to_ack(BUS_RELAY_CMD_STOP_TEST);
        ack_header.flags = BUS_FLAG_IS_ACK | ((accepted == 0U) ? BUS_FLAG_IS_ERR : 0U);
        ack_length = bus_protocol_pack(&ack_header, payload, ack_frame,
                                       (uint16_t)sizeof(ack_frame));
        if(ack_length > 0) {
            (void)app_net_send_bytes(app_net_from_tcp_port(link->port),
                                     ack_frame, (uint16_t)ack_length);
        }
        return;
    }

    /* 状态查询不创建任务，直接返回当前原子快照。 */
    if((header->cmd == BUS_RELAY_CMD_GET_TEST_STATUS) &&
       (header->channel_id == BUS_PROTOCOL_GLOBAL_CHANNEL) &&
       (header->payload_len == BUS_RELAY_STATUS_PAYLOAD_SIZE) &&
       (payload != NULL)) {
        app_relay_test_status_t status;
        uint32_t requested_task = bus_relay_read_le32(&payload[0]);
        app_relay_test_get_status(&status);
        if((requested_task == 0U) || (status.task_id == 0U)
           || (requested_task == status.task_id)) {
            app_net_relay_state_handler(status.task_id, status.mode,
                                        status.state, status.step_order,
                                        status.cycle_index,
                                        status.progress_permille, NULL);
        }
        return;
    }

    /* START_TEST只在网络任务中完成格式校验和队列投递，不执行任何延时。 */
    if((header->cmd == BUS_RELAY_CMD_START_TEST) &&
       (header->channel_id == BUS_PROTOCOL_GLOBAL_CHANNEL) &&
       (header->payload_len == BUS_RELAY_START_PAYLOAD_SIZE) &&
       (payload != NULL)) {
        uint32_t task_id = bus_relay_read_le32(&payload[0]);
        uint32_t config_crc32 = bus_relay_read_le32(&payload[4]);
        uint8_t test_mode = header->param[BUS_RELAY_PARAM_TEST_MODE_INDEX];
        app_relay_test_submit_status_t status =
            app_relay_test_submit_start(task_id, config_crc32, test_mode);
        bus_frame_header_t ack_header;
        uint8_t ack_frame[BUS_PROTOCOL_OVERHEAD + BUS_RELAY_START_PAYLOAD_SIZE];
        uint8_t submit_result;
        int32_t ack_length;

        switch(status) {
        case APP_RELAY_TEST_SUBMIT_OK:
            submit_result = BUS_RELAY_SUBMIT_ACCEPTED;
            break;
        case APP_RELAY_TEST_SUBMIT_DUPLICATE:
            submit_result = BUS_RELAY_SUBMIT_DUPLICATE;
            break;
        case APP_RELAY_TEST_SUBMIT_ERROR_ARGUMENT:
            submit_result = BUS_RELAY_SUBMIT_INVALID_ARGUMENT;
            break;
        case APP_RELAY_TEST_SUBMIT_ERROR_NOT_READY:
            submit_result = BUS_RELAY_SUBMIT_NOT_READY;
            break;
        case APP_RELAY_TEST_SUBMIT_ERROR_BUSY:
            submit_result = BUS_RELAY_SUBMIT_BUSY;
            break;
        case APP_RELAY_TEST_SUBMIT_ERROR_CONFIG:
            submit_result = BUS_RELAY_SUBMIT_CONFIG_ERROR;
            break;
        default:
            submit_result = BUS_RELAY_SUBMIT_QUEUE_FULL;
            break;
        }

        /*
         * 即时ACK只确认命令是否成功投递到试验任务，不代表试验已经完成。
         * 复用请求任务负载和序号，Qt可在多工位并发时准确匹配本次开始请求。
         */
        (void)memset(&ack_header, 0, sizeof(ack_header));
        ack_header.cmd = bus_cmd_to_ack(BUS_RELAY_CMD_START_TEST);
        ack_header.protocol_type = header->protocol_type;
        ack_header.work_mode = header->work_mode;
        ack_header.channel_id = header->channel_id;
        ack_header.flags = BUS_FLAG_IS_ACK;
        if(submit_result > BUS_RELAY_SUBMIT_DUPLICATE) {
            ack_header.flags |= BUS_FLAG_IS_ERR;
        }
        ack_header.seq_no = header->seq_no;
        ack_header.param[BUS_RELAY_PARAM_TEST_MODE_INDEX] = test_mode;
        ack_header.param[BUS_RELAY_PARAM_SUBMIT_RESULT_INDEX] = submit_result;
        ack_header.payload_len = BUS_RELAY_START_PAYLOAD_SIZE;
        ack_length = bus_protocol_pack(&ack_header,
                                       payload,
                                       ack_frame,
                                       (uint16_t)sizeof(ack_frame));
        if(ack_length > 0) {
            (void)app_net_send_bytes(app_net_from_tcp_port(link->port),
                                     ack_frame,
                                     (uint16_t)ack_length);
        }

        app_net_log("[BACP] START_TEST task=%lu mode=%u config_crc=0x%08lX 投递状态=%d\r\n",
                    (unsigned long)task_id,
                    (unsigned int)test_mode,
                    (unsigned long)config_crc32,
                    (int)status);
        return;
    }

    /* 只接受全局通道、命令正确且序号与最近一次请求一致的心跳应答。 */
    if((header->cmd == BUS_CMD_HEARTBEAT_ACK) &&
       (header->channel_id == BUS_PROTOCOL_GLOBAL_CHANNEL) &&
       ((header->flags & BUS_FLAG_IS_ACK) != 0U) &&
       (header->seq_no == link->heartbeat_seq)) {
        link->last_heartbeat_ack_tick = xTaskGetTickCount();
        link->heartbeat_waiting_ack = 0U;
    }
}

/*
 * 函数名称：app_net_raw_cb
 * 功能说明：接收TCP原始字节并交给统一BACP流式解析器。
 * 说明：TCP可能拆包或粘包，bus_protocol_parse_feed会跨调用保存解析状态。
 */
static void app_net_raw_cb(const uint8_t *data, uint16_t len)
{
    app_net_link_t *link;

    if((data == NULL) || (len == 0U)) {
        return;
    }

    /*
     * 波形协议(FE FE FE 68)与BACP(0xBA)在同一字节流上按帧头分流：
     * 分流器只匹配自己的帧头并按长度截取，BACP解析输入逐字节不变。
     */
    app_waveform_net_feed(data, len);

    link = app_net_get_link(app_net_from_tcp_port(s_rx_port));
    if(link != NULL) {
        (void)bus_protocol_parse_feed(&link->bacp_parser,
                                      data,
                                      len,
                                      app_net_bacp_frame_handler,
                                      link);
    }

}

/*
 * 函数名称：app_net_poll_heartbeat
 * 功能说明：周期发送BACP心跳，并在应答超时后主动断开失效socket。
 * 参数 link：当前RMII TCP链路对象。
 */
static void app_net_poll_heartbeat(app_net_link_t *link)
{
#if (APP_NET_HEARTBEAT_ENABLE != 0U)
    bus_frame_header_t header;
    uint8_t frame[BUS_PROTOCOL_OVERHEAD];
    TickType_t now_tick;
    int32_t frame_len;

    if((link == NULL) || (tcp_client_is_connected(&link->client) == 0U)) {
        return;
    }

    now_tick = xTaskGetTickCount();

    /* 已发出请求且超过6秒没有收到匹配应答，关闭socket并交给自动重连状态机。 */
    if((link->heartbeat_waiting_ack != 0U) &&
       ((now_tick - link->last_heartbeat_ack_tick) >=
        pdMS_TO_TICKS(APP_NET_HEARTBEAT_TIMEOUT_MS))) {
        app_net_tcp_connection_log("[TCP客户端] 心跳应答超时，主动断开并自动重连\r\n");
        tcp_client_disconnect(&link->client);
        /* 网络任务仅投递通信停止事件，GPIO安全关断由试验任务统一执行。 */
        (void)app_relay_test_request_stop(0U, BUS_RELAY_STOP_DISCONNECT);
        link->heartbeat_waiting_ack = 0U;
        link->last_logged_state = TCP_CLIENT_STATE_IDLE;
        link->last_reconnect_tick = now_tick - pdMS_TO_TICKS(APP_NET_TCP_RECONNECT_MS);
        return;
    }

    if((now_tick - link->last_heartbeat_tx_tick) <
       pdMS_TO_TICKS(APP_NET_HEARTBEAT_INTERVAL_MS)) {
        return;
    }

    (void)memset(&header, 0, sizeof(header));
    link->heartbeat_seq++;
    header.cmd = BUS_CMD_HEARTBEAT;
    header.protocol_type = BUS_PROTO_NONE;
    header.work_mode = BUS_MODE_NONE;
    header.channel_id = BUS_PROTOCOL_GLOBAL_CHANNEL;
    header.flags = BUS_FLAG_ACK_REQ;
    header.seq_no = link->heartbeat_seq;
    header.payload_len = 0U;
    /* 板卡 ID 写入 param[0]，供上位机按槽位路由（约定 1..8，1 基）。 */
    header.param[0] = app_network_config_active()->board_id;

    frame_len = bus_protocol_pack(&header, NULL, frame, (uint16_t)sizeof(frame));
    if((frame_len > 0) &&
       (app_net_send_bytes(app_net_from_tcp_port(link->port),
                           frame,
                           (uint16_t)frame_len) == 0)) {
        link->last_heartbeat_tx_tick = now_tick;
        link->heartbeat_waiting_ack = 1U;
    }
#else
    (void)link;
#endif
}

/*
 * 函数名称：app_net_process_tx_queue
 * 功能说明：处理单个链路的发送队列。
 * 参数 link：目标链路对象。
 * 返回值：无。
 *
 * 说明：
 *   1. 原始字节发送必须完整发送成功后才出队。
 *   2. 若只发送了部分字节，则保留剩余部分并重新放回队首。
 *   3. 若发送失败，则整条消息重新放回队首，等待下次继续发送。
 */
static void app_net_process_tx_queue(app_net_link_t *link)
{
    app_net_tx_msg_t msg;
    int32_t send_ret;

    if((link->tx_queue == NULL) || (tcp_client_is_connected(&link->client) == 0U)) {
        return;
    }

    while(xQueueReceive(link->tx_queue, &msg, 0U) == pdPASS) {
        if(msg.is_raw != 0U) {
            send_ret = tcp_client_send(&link->client, msg.raw_data, msg.raw_len);
            if(send_ret == (int32_t)msg.raw_len) {
                continue;
            }

            if((send_ret > 0) && (send_ret < (int32_t)msg.raw_len)) {
                msg.raw_len = (uint16_t)(msg.raw_len - (uint16_t)send_ret);
                (void)memmove(msg.raw_data, &msg.raw_data[send_ret], msg.raw_len);
            }

            (void)xQueueSendToFront(link->tx_queue, &msg, 0U);
            break;
        } else {
            send_ret = tcp_client_msg_send(&link->client,
                                           msg.type,
                                           (msg.payload[0] != '\0') ? msg.payload : NULL);
            if(send_ret >= 0) {
                continue;
            }

            (void)xQueueSendToFront(link->tx_queue, &msg, 0U);
            break;
        }
    }
}

/*
 * 函数名称：app_net_tick_lwip
 * 功能说明：维护 lwIP 协议栈周期任务。
 * 返回值：无。
 */
static void app_net_tick_lwip(void)
{
#if (APP_NET_ENABLE_RMII != 0)
    netconf_poll();
#endif
}

/*
 * 函数名称：app_net_poll_connection
 * 功能说明：维护单个链路的连接状态。
 * 参数 link：目标链路对象。
 * 返回值：无。
 *
 * 处理内容：
 *   1. 检查物理链路是否在线。
 *   2. 轮询 tcp_client 内部状态机。
 *   3. 在空闲或错误状态下按周期自动重连。
 */
static void app_net_poll_connection(app_net_link_t *link)
{
    TickType_t now_tick;
    int32_t connect_result;
    uint8_t tcp_enable;
    uint8_t link_up;

    if(link->ready == 0U) {
        return;
    }

    tcp_enable = (g_app_net_tcp_client_enable != 0U) ? 1U : 0U;
    if(tcp_enable != link->last_tcp_enable) {
        link->last_tcp_enable = tcp_enable;
        app_net_log("[网络][%s][TCP] 运行开关切换为%u（%s）\r\n",
                    link->name,
                    (unsigned int)tcp_enable,
                    (tcp_enable != 0U) ? "启动" : "关闭");

        if(tcp_enable != 0U) {
            /* 由关闭切换为启动时，允许本轮立即发起第一次连接。 */
            link->last_reconnect_tick = xTaskGetTickCount() -
                                        pdMS_TO_TICKS(APP_NET_TCP_RECONNECT_MS);
        } else {
            /* 停止后丢弃尚未发送的旧数据，避免下次启动时误发。 */
            if(link->tx_queue != NULL) {
                (void)xQueueReset(link->tx_queue);
            }
            (void)app_relay_test_request_stop(0U, BUS_RELAY_STOP_DISCONNECT);
        }
    }

    if(tcp_enable == 0U) {
        if(link->client.state != TCP_CLIENT_STATE_IDLE) {
            tcp_client_disconnect(&link->client);
            link->last_logged_state = TCP_CLIENT_STATE_IDLE;
            app_net_log("[网络][%s][TCP] 已关闭socket，仅保留ENET/lwIP\r\n", link->name);
        }
        return;
    }

    link_up = app_net_link_is_up(link->port);
    if(link_up != link->last_link_up) {
        link->last_link_up = link_up;
        app_net_tcp_connection_log(
            "[TCP客户端] PHY管理状态=%s%s\r\n",
            (link_up != 0U) ? "已连接" : "未连接",
            (link_up != 0U) ? "" : "（仅作参考，继续自动连接）");
    }

    /*
     * 不再因为单次MDIO链路判断为断开而停止自动连接。
     * 当前板卡已经验证RMII数据可通信，但PHY管理接口可能偶发无效读值；
     * connect失败会进入ERROR并按2秒周期重试，断线也会由socket状态机回收。
     */

    tcp_client_poll(&link->client);

    if(link->client.state != link->last_logged_state) {
        app_net_tcp_connection_log(
            "[TCP客户端] 状态=%s，socket=%ld，错误码=%lu\r\n",
            app_net_state_text(link->client.state),
            (long)link->client.handle,
            (unsigned long)link->client.last_error);
        app_net_log("[网络][%s][TCP] 状态：%s -> %s，socket=%ld，错误码=%lu\r\n",
                    link->name,
                    app_net_state_text(link->last_logged_state),
                    app_net_state_text(link->client.state),
                    (long)link->client.handle,
                    (unsigned long)link->client.last_error);
        if(link->client.state == TCP_CLIENT_STATE_CONNECTED) {
            TickType_t connected_tick = xTaskGetTickCount();
            bus_protocol_parse_init(&link->bacp_parser);
            link->last_heartbeat_ack_tick = connected_tick;
            link->last_heartbeat_tx_tick = connected_tick -
                                           pdMS_TO_TICKS(APP_NET_HEARTBEAT_INTERVAL_MS);
            link->heartbeat_waiting_ack = 0U;
        } else if(link->last_logged_state == TCP_CLIENT_STATE_CONNECTED) {
            /* 连接状态机检测到断线时只通知业务任务，不在网络上下文控制输出。 */
            (void)app_relay_test_request_stop(0U, BUS_RELAY_STOP_DISCONNECT);
        }
        link->last_logged_state = link->client.state;
    }

    if((link->client.state != TCP_CLIENT_STATE_IDLE) &&
       (link->client.state != TCP_CLIENT_STATE_ERROR)) {
        return;
    }

    now_tick = xTaskGetTickCount();
    if((now_tick - link->last_reconnect_tick) >= pdMS_TO_TICKS(APP_NET_TCP_RECONNECT_MS)) {
        link->last_reconnect_tick = now_tick;
        app_net_log("[网络][%s][TCP] 开始连接服务器 %u.%u.%u.%u:%u\r\n",
                    link->name,
                    link->client.config.remote_ip[0], link->client.config.remote_ip[1],
                    link->client.config.remote_ip[2], link->client.config.remote_ip[3],
                    link->client.config.remote_port);
        app_net_tcp_connection_log(
            "[TCP客户端] 正在连接 %u.%u.%u.%u:%u\r\n",
            link->client.config.remote_ip[0], link->client.config.remote_ip[1],
            link->client.config.remote_ip[2], link->client.config.remote_ip[3],
            link->client.config.remote_port);

        /* 先让USB任务发出阶段标记；若connect内触发异常，最后日志仍可定位到发送路径。 */
        vTaskDelay(pdMS_TO_TICKS(20U));
        connect_result = tcp_client_connect(&link->client);
        app_net_tcp_connection_log(
            "[TCP客户端] connect返回=%ld，状态=%s，socket=%ld，错误码=%lu\r\n",
            (long)connect_result,
            app_net_state_text(link->client.state),
            (long)link->client.handle,
            (unsigned long)link->client.last_error);
        app_net_log("[网络][%s][TCP] connect返回=%ld，状态=%s，socket=%ld，错误码=%lu\r\n",
                    link->name,
                    (long)connect_result,
                    app_net_state_text(link->client.state),
                    (long)link->client.handle,
                    (unsigned long)link->client.last_error);
        link->last_logged_state = link->client.state;
    }
}

/*
 * 函数名称：app_net_poll_message
 * 功能说明：处理单个链路的收发动作。
 * 参数 link：目标链路对象。
 * 返回值：无。
 *
 * 说明：
 *   接收侧使用原始字节轮询；
 *   发送侧处理发送队列中的待发消息。
 */
static void app_net_poll_message(app_net_link_t *link)
{
    if(tcp_client_is_connected(&link->client) == 0U) {
        return;
    }

    s_rx_port = link->port;
    tcp_client_raw_poll(&link->client, app_net_raw_cb);
    app_net_poll_heartbeat(link);
    app_net_process_tx_queue(link);
}

/*
 * 函数名称：app_net_poll_link
 * 功能说明：单个链路的总轮询入口。
 * 参数 link：目标链路对象。
 * 返回值：无。
 */
static void app_net_poll_link(app_net_link_t *link)
{
    app_net_poll_connection(link);
    app_net_poll_message(link);
}

/*
 * 函数名称：app_net_init
 * 功能说明：初始化 app_net 模块。
 * 返回值：无。
 *
 * 说明：
 *   根据编译开关初始化RMII链路。
 */
uint8_t app_net_init(void)
{
    app_net_link_reset(&s_rmii);

#if (APP_NET_ENABLE_RMII != 0)
    if(app_net_link_init(&s_rmii, TCP_CLIENT_PORT_LWIP, "RMII") == 0U) {
        return 0U;
    }
#endif

    /*
     * 只有ENET、lwIP和TCP链路对象均初始化成功后才接管试验结果回调。
     * 网络初始化失败时继续保留app_relay_test默认串口回调，避免故障网络
     * 使ADC和试验结果日志同时消失。
    */
    s_relay_event_sequence = 0U;
#if (APP_NET_RELAY_METRIC_UPLOAD_ENABLE != 0U)
    if(s_relay_result_queue == NULL) {
        s_relay_result_queue = xQueueCreate(APP_NET_RELAY_RESULT_QUEUE_LENGTH,
                                            sizeof(app_relay_test_result_t));
    }
    if(s_relay_result_queue == NULL) {
        return 0U;
    }
    app_relay_test_set_result_handler(app_net_relay_result_handler, NULL);
#else
    /*
     * Note: 当前联调只通过USB串口查看指标和执行步骤，不向TCP发送
     * METRIC_RESULT。传NULL保持app_relay_test内部固定串口结果接收器。
     */
    app_relay_test_set_result_handler(NULL, NULL);
#endif
    app_relay_test_set_state_handler(app_net_relay_state_handler, NULL);
    app_relay_test_set_finished_handler(app_net_relay_finished_handler, NULL);
    app_relay_test_set_fault_handler(app_net_relay_fault_handler, NULL);

    return 1U;
}

/*
 * 函数名称：app_net_poll
 * 功能说明：app_net 主轮询入口。
 * 返回值：无。
 *
 * 说明：
 *   由 net_task 周期性调用。
 */
void app_net_poll(void)
{
    app_net_tick_lwip();
#if (APP_NET_RELAY_METRIC_UPLOAD_ENABLE != 0U)
    if(s_finished_pending != 0U) {
        /* Note 30: 有挂起的完成帧时优先排空指标队列再补发完成事件。 */
        app_net_flush_pending_finished();
    } else {
        /* 每次轮询只搬运一项，限制突发指标上报对心跳和TCP接收的占用。 */
        (void)app_net_process_relay_result_queue();
    }
#endif

#if (APP_NET_ENABLE_RMII != 0)
    app_net_poll_link(&s_rmii);
#endif

}

uint32_t app_net_relay_result_drop_count(void)
{
    return s_relay_result_drop_count;
}

/*
 * 函数名称：app_net_send
 * 功能说明：发送文本消息到指定网口。
 * 参数 port：目标网口。
 * 参数 type：文本消息类型。
 * 参数 payload：文本负载。
 * 返回值：0 表示入队成功，-1 表示失败。
 */
int32_t app_net_send(app_net_port_t port,
                     tcp_client_msg_type_t type,
                     const char *payload)
{
    app_net_link_t *link;
    app_net_tx_msg_t msg;

    if((g_app_net_tcp_client_enable == 0U) ||
       (port > APP_NET_PORT_RMII) ||
       (type <= TCP_MSG_NONE) ||
       (type >= TCP_MSG_MAX)) {
        return -1;
    }

    link = app_net_get_link(port);
    if((link == NULL) || (link->tx_queue == NULL)) {
        return -1;
    }

    memset(&msg, 0, sizeof(msg));
    msg.type = type;
    msg.is_raw = 0U;
    if(payload != NULL) {
        (void)snprintf(msg.payload, sizeof(msg.payload), "%s", payload);
    }

    return (xQueueSend(link->tx_queue, &msg, 0U) == pdPASS) ? 0 : -1;
}

/*
 * 函数名称：app_net_send_bytes
 * 功能说明：发送原始字节流到指定网口。
 * 参数 port：目标网口。
 * 参数 data：原始字节首地址。
 * 参数 len：原始字节长度。
 * 返回值：0 表示入队成功，-1 表示失败。
 */
int32_t app_net_send_bytes(app_net_port_t port,
                           const uint8_t *data,
                           uint16_t len)
{
    app_net_link_t *link;
    app_net_tx_msg_t msg;

    if((g_app_net_tcp_client_enable == 0U) ||
       (port > APP_NET_PORT_RMII) || (data == NULL) || (len == 0U) ||
       (len > APP_NET_TX_PAYLOAD_SIZE)) {
        return -1;
    }

    link = app_net_get_link(port);
    if((link == NULL) || (link->tx_queue == NULL)) {
        return -1;
    }

    memset(&msg, 0, sizeof(msg));
    msg.is_raw = 1U;
    msg.raw_len = len;
    (void)memcpy(msg.raw_data, data, len);

    return (xQueueSend(link->tx_queue, &msg, 0U) == pdPASS) ? 0 : -1;
}

/*
 * 函数名称：app_net_post_message
 * 功能说明：兼容旧接口，向默认网口发送文本消息。
 * 参数 type：文本消息类型。
 * 参数 payload：文本负载。
 * 返回值：0 表示成功，-1 表示失败。
 */
int32_t app_net_post_message(tcp_client_msg_type_t type, const char *payload)
{
    return app_net_send(APP_NET_PORT_ACTIVE, type, payload);
}

void app_net_tcp_client_set_enable(uint8_t enable)
{
    g_app_net_tcp_client_enable = (enable != 0U) ? 1U : 0U;
}

uint8_t app_net_tcp_client_get_enable(void)
{
    return (g_app_net_tcp_client_enable != 0U) ? 1U : 0U;
}
