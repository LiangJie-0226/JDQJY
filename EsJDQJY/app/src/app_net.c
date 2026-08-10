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
#include "app_task.h"                       /* 网络日志和任务级公共配置。 */
#include "bus_protocol.h"                   /* BACP心跳帧封装、CRC和流式解析。 */
#include "test.h"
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
#ifndef APP_NET_BOARD_ID
#define APP_NET_BOARD_ID 1U
#endif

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
    bus_parser_t heartbeat_parser;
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
    bus_protocol_parse_init(&link->heartbeat_parser);
    link->last_heartbeat_tx_tick = 0U;
    link->last_heartbeat_ack_tick = 0U;
    link->heartbeat_seq = 0U;
    link->heartbeat_waiting_ack = 0U;
}

/*
 * 函数名称：app_net_tcp_connection_log
 * 功能说明：只输出TCP客户端连接生命周期日志，不受完整网络调试日志开关影响。
 * 参数 fmt：printf风格格式字符串。
 * 返回值：无。
 *
 * 说明：该日志专门用于判断客户端是否发起连接及连接失败原因，不打印DMA收发状态。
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
    app_net_log("[网络][%s] 初始化成功，本机=%u.%u.%u.%u，服务器=%u.%u.%u.%u:%u\r\n",
                name,
                APP_NET_RMII_IP0, APP_NET_RMII_IP1, APP_NET_RMII_IP2, APP_NET_RMII_IP3,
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
 *   app_net 本身不解析业务协议，直接转发给 test 模块。
 */
static void app_net_heartbeat_frame_handler(const bus_frame_header_t *header,
                                            const uint8_t *payload,
                                            void *user_arg)
{
    app_net_link_t *link = (app_net_link_t *)user_arg;

    (void)payload;

    if((link == NULL) || (header == NULL)) {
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
 * 功能说明：接收TCP原始字节，同时交给BACP心跳解析器和现有业务解析入口。
 * 说明：TCP可能拆包或粘包，bus_protocol_parse_feed会跨调用保存解析状态。
 */
static void app_net_raw_cb(const uint8_t *data, uint16_t len)
{
    app_net_link_t *link;

    if((data == NULL) || (len == 0U)) {
        return;
    }

    link = app_net_get_link(app_net_from_tcp_port(s_rx_port));
    if(link != NULL) {
        (void)bus_protocol_parse_feed(&link->heartbeat_parser,
                                      data,
                                      len,
                                      app_net_heartbeat_frame_handler,
                                      link);
    }

    test_net_on_bytes(app_net_from_tcp_port(s_rx_port), data, len);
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
    header.param[0] = (uint8_t)APP_NET_BOARD_ID;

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
            bus_protocol_parse_init(&link->heartbeat_parser);
            link->last_heartbeat_ack_tick = connected_tick;
            link->last_heartbeat_tx_tick = connected_tick -
                                           pdMS_TO_TICKS(APP_NET_HEARTBEAT_INTERVAL_MS);
            link->heartbeat_waiting_ack = 0U;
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

#if (APP_NET_ENABLE_RMII != 0)
    app_net_poll_link(&s_rmii);
#endif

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
