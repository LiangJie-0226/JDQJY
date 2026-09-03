#ifndef APP_NET_H
#define APP_NET_H

#include <stdint.h>
#include "tcp_client.h"

/*
 * 模块名称：app_net
 *
 * 模块定位：
 *   app_net 是应用层网络服务模块，负责把业务 task 和底层 TCP client 解耦。
 *
 * 设计原则：
 *   1. 业务 task 不直接访问 tcp_client/socket。
 *   2. 业务 task 只调用 app_net_send() 投递发送请求。
 *   3. net_task 只调用 app_net_poll()，实际 TCP 收发统一在 net_task 内完成。
 *   4. 当前硬件仅使用 RMII/lwIP 网口。
 *
 * 发送示例：
 *   (void)app_net_send(APP_NET_PORT_RMII,   TCP_MSG_DATA, "SENSOR temp=25.6");
 *   (void)app_net_send(APP_NET_PORT_ACTIVE, TCP_MSG_ACK,  "OK");
 */

/* ======================== RMII网络配置 ========================
 * 本工程使用静态IPv4地址。修改地址后需要保证Qt服务端与设备处于可路由网段，
 * 并确保每台设备的IP唯一，避免ARP冲突。默认MAC由bsp_enet_config.h提供，
 * 批量设备后续应从生产数据区读取唯一MAC。
 */
#define APP_NET_ENABLE_RMII                     1U  /* 固定启用当前硬件的ENET0 RMII和lwIP网络服务。 */

/*
 * PHY 全地址扫描只用于硬件调试，不属于正常启动流程。
 * 扫描会连续访问 0~31 共32个MDIO地址，当前联调中故障恰好发生在该阶段，
 * 因此默认关闭并直接使用原理图/板级配置给出的PHY地址。
 * 需要排查PHY绑址时可临时改为1，调试结束后应恢复为0。
 */
#define APP_NET_PHY_ADDRESS_SCAN_ENABLE         0U

/*
 * TCP连接状态日志开关：
 *   1：只打印客户端连接目标、connect返回值、连接成功和连接失败；
 *   0：完全关闭TCP连接日志。
 * 该开关不启用PHY、DMA和lwIP初始化过程的详细日志，不会造成串口刷屏。
 */
/*
 * TCP连接、断线和自动重连属于正常运行状态，正式版本默认不周期打印。
 * 现场定位连接问题时临时改为1，自动重连和心跳功能不受此开关影响。
 */
#define APP_NET_TCP_CONNECTION_LOG_ENABLE       0U

/* ENET启动阶段串口跟踪；定位完成后可改为0，正常网络功能不依赖该日志。 */

/* 本机静态IPv4地址：192.168.100.30。 */
#define APP_NET_RMII_IP0                        192U
#define APP_NET_RMII_IP1                        168U
#define APP_NET_RMII_IP2                        100U
#define APP_NET_RMII_IP3                        30U

/* 子网掩码：255.255.255.0。 */
#define APP_NET_RMII_NETMASK0                   255U
#define APP_NET_RMII_NETMASK1                   255U
#define APP_NET_RMII_NETMASK2                   255U
#define APP_NET_RMII_NETMASK3                   0U

/* 默认网关：192.168.100.1。 */
#define APP_NET_RMII_GATEWAY0                   192U
#define APP_NET_RMII_GATEWAY1                   168U
#define APP_NET_RMII_GATEWAY2                   100U
#define APP_NET_RMII_GATEWAY3                   1U

/* Qt上位机TCP服务端：PC网卡固定为192.168.100.100，监听6000端口。 */
#define APP_NET_REMOTE_IP0                      192U
#define APP_NET_REMOTE_IP1                      168U
#define APP_NET_REMOTE_IP2                      100U
#define APP_NET_REMOTE_IP3                      131U
#define APP_NET_TCP_REMOTE_PORT                 6000U

/* 链路维护：断线后每2秒尝试重新连接Qt服务端。 */
#define APP_NET_TCP_RECONNECT_MS                2000U

/*
 * BACP应用层心跳参数：
 *   周期到达后由嵌入式客户端主动发送BUS_CMD_HEARTBEAT；
 *   超时时间内没有收到序号匹配的BUS_CMD_HEARTBEAT_ACK时，主动断开并重连。
 * APP_NET_HEARTBEAT_TIMEOUT_MS必须大于APP_NET_HEARTBEAT_INTERVAL_MS。
 */
#define APP_NET_HEARTBEAT_ENABLE                1U
#define APP_NET_HEARTBEAT_INTERVAL_MS           2000U
#define APP_NET_HEARTBEAT_TIMEOUT_MS            6000U

/* 发送队列最多8条消息，每条二进制负载最多512字节。 */
/*
 * 发送队列深度：2026-09-02由8加深至32。步进试验启动时计划步骤状态
 * 事件（约10条）在数毫秒内集中入队，8深度满后xQueueSend零超时静默
 * 丢弃第9条起的帧，实测丢掉LOOP_STEP_VOLTAGE状态与首个POWER_REQUEST
 * （0x31），固件3秒超时中止任务（故障0x0202）。32深度约17KB，可
 * 吸收整轮计划状态+电源请求突发。
 */
#define APP_NET_TX_QUEUE_LENGTH                 32U
#define APP_NET_TX_PAYLOAD_SIZE                 512U
/* 指标结果使用紧凑专用队列，避免每项结果占用512字节通用消息缓冲。 */
/*
 * 一轮额定/老化动作会产生约40条线圈、触点和时间指标。队列至少容纳
 * 4个完整轮次，避免TCP短时忙碌时后续轮次结果被零等待入队丢弃。
 */
#define APP_NET_RELAY_RESULT_QUEUE_LENGTH       192U

/*
 * 指标网络上传联调开关：
 *   0：不注册METRIC_RESULT网络回调，指标仅通过USB虚拟串口打印；
 *   1：把每轮指标编码为BACP METRIC_RESULT并上传Qt。
 * 老化轮询任务依赖每轮指标上传，默认开启；排查网络问题时可临时置0。
 */
#define APP_NET_RELAY_METRIC_UPLOAD_ENABLE      1U

/* 应用层发送目标网口。 */
typedef enum
{
    APP_NET_PORT_ACTIVE = 0,  /* 使用默认网口发送，默认网口在 app_net.c 中配置。 */
    APP_NET_PORT_RMII         /* 指定从 RMII/lwIP 网口发送。 */
} app_net_port_t;

/*
 * TCP客户端运行开关：
 *   0：仅运行PHY、ENET和lwIP，不创建TCP socket。
 *   1：启动TCP客户端，并自动连接APP_NET_REMOTE_IP/APP_NET_TCP_REMOTE_PORT（当前默认值）。
 *
 * 变量允许运行时修改；推荐通过app_net_tcp_client_set_enable()设置。
 */
extern volatile uint8_t g_app_net_tcp_client_enable;

/* 运行时启停TCP客户端。enable非0表示启动，0表示停止并关闭已有socket。 */
void app_net_tcp_client_set_enable(uint8_t enable);

/* 获取当前TCP客户端运行开关，返回1表示启用，0表示停用。 */
uint8_t app_net_tcp_client_get_enable(void);

/*
 * 函数名称：app_net_init
 * 功能说明：初始化 app_net 内部资源，包括 RMII链路对象和发送队列。
 * 调用位置：只在 net_task 启动时调用一次。
 * 返回值：1表示ENET和lwIP初始化成功，0表示失败。
 */
uint8_t app_net_init(void);

/*
 * 函数名称：app_net_poll
 * 功能说明：网络服务主轮询，负责链路维护、自动重连、接收解析和发送队列。
 * 调用位置：只允许 net_task 周期性调用。
 * 返回值：无。
 */
void app_net_poll(void);

/*
 * 函数名称：app_net_send
 * 功能说明：线程安全发送入口，业务 task 调用后只把消息放进目标网口队列。
 * 参数 port：目标网口，可选择默认网口或RMII。
 * 参数 type：TCP 文本协议消息类型，例如 TCP_MSG_DATA/TCP_MSG_CMD/TCP_MSG_ACK。
 * 参数 payload：待发送字符串，可以为 NULL。
 * 返回值：0 表示入队成功，-1 表示参数错误、队列未创建或队列已满。
 */
int32_t app_net_send(app_net_port_t port,
                     tcp_client_msg_type_t type,
                     const char *payload);

/*
 * 二进制发送入口：用于BACP等已经完成封装的帧。函数只复制数据到发送队列，
 * 不在调用任务中直接操作lwIP；len必须在1~APP_NET_TX_PAYLOAD_SIZE范围内。
 */
int32_t app_net_send_bytes(app_net_port_t port,
                           const uint8_t *data,
                           uint16_t len);

/** @brief 返回指标结果队列满导致的累计丢弃数量。 */
uint32_t app_net_relay_result_drop_count(void);

/*
 * 函数名称：app_net_post_message
 * 功能说明：兼容旧接口，等价于 app_net_send(APP_NET_PORT_ACTIVE, type, payload)。
 * 返回值：0 表示入队成功，-1 表示失败。
 */
int32_t app_net_post_message(tcp_client_msg_type_t type, const char *payload);

#endif
