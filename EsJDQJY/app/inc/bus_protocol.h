/*
 * ============================================================================
 * 文件名称：bus_protocol.h
 * 模块名称：BACP — Bus Analyzer Control Protocol
 * 版本：v1.0
 * 说明：总线分析仪控制协议头文件，定义帧格式、枚举、结构体及 API。
 * ============================================================================
 */

#ifndef BUS_PROTOCOL_H
#define BUS_PROTOCOL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ==========================================================================
 * 协议常量
 * ========================================================================== */
#define BUS_PROTOCOL_MAGIC              0xBAU
#define BUS_PROTOCOL_VERSION            0x01U

#define BUS_PROTOCOL_HEADER_SIZE        18U     /* magic(1) + version(1) + cmd(1) + protocol(1) + mode(1) + ch(1) + flags(1) + seq(1) + param(8) + len(2) */
#define BUS_PROTOCOL_CRC_SIZE           2U
#define BUS_PROTOCOL_OVERHEAD           (BUS_PROTOCOL_HEADER_SIZE + BUS_PROTOCOL_CRC_SIZE)
#define BUS_PROTOCOL_MAX_PAYLOAD        2048U
#define BUS_PROTOCOL_MAX_FRAME_SIZE     (BUS_PROTOCOL_OVERHEAD + BUS_PROTOCOL_MAX_PAYLOAD)

#define BUS_PROTOCOL_CHANNEL_COUNT      16U     /* 通道号 0x00 ~ 0x0F */
#define BUS_PROTOCOL_GLOBAL_CHANNEL     0xFFU   /* 心跳等全局命令使用的通道号 */

/* ==========================================================================
 * 标志位（flags 字段，按位定义）
 * ========================================================================== */
#define BUS_FLAG_ACK_REQ                (1U << 0)   /* 请求应答 */
#define BUS_FLAG_IS_ACK                 (1U << 1)   /* 本帧是应答 */
#define BUS_FLAG_IS_ERR                 (1U << 2)   /* 本帧是错误 */
#define BUS_FLAG_FIRST_FRAG             (1U << 3)   /* 分片首片 */
#define BUS_FLAG_LAST_FRAG              (1U << 4)   /* 分片末片 */

/* ==========================================================================
 * 命令码（CMD）
 * ========================================================================== */
typedef enum
{
    BUS_CMD_SET_CONFIG      = 0x01U,    /* 设置通道配置 */
    BUS_CMD_GET_CONFIG      = 0x02U,    /* 查询通道配置 */
    BUS_CMD_GET_STATUS      = 0x03U,    /* 查询通道状态 */
    BUS_CMD_DATA_TX         = 0x04U,    /* 上位机→MCU 数据下发 */
    BUS_CMD_DATA_RX         = 0x05U,    /* MCU→上位机 数据上报 */
    BUS_CMD_LOOPBACK        = 0x06U,    /* 回环测试 */
    BUS_CMD_START_CHANNEL   = 0x07U,    /* 启动通道 */
    BUS_CMD_STOP_CHANNEL    = 0x08U,    /* 停止通道 */
    BUS_CMD_SET_PHY_PARAM   = 0x09U,    /* 设置物理层参数 */
    BUS_CMD_GET_PHY_PARAM   = 0x0AU,    /* 查询物理层参数 */
    BUS_CMD_HEARTBEAT       = 0x10U,    /* 心跳请求 */
    BUS_CMD_HEARTBEAT_ACK   = 0x11U,    /* 心跳应答 */
    BUS_CMD_NETWORK_CONFIG_READ  = 0x42U, /* USB CDC：读取已保存的网络配置 */
    BUS_CMD_NETWORK_CONFIG_WRITE = 0x43U, /* USB CDC：校验并固化网络配置 */

    BUS_CMD_ERROR           = 0x7FU,    /* 通用错误响应 */

    /* 应答码基值：cmd | 0x80 */
    BUS_CMD_ACK_BASE        = 0x80U
} bus_cmd_t;

/* ==========================================================================
 * 协议类型（PROTOCOL_TYPE）
 * ========================================================================== */
typedef enum
{
    BUS_PROTO_NONE          = 0x00U,
    BUS_PROTO_MODBUS_RTU    = 0x01U,
    BUS_PROTO_MODBUS_TCP    = 0x02U,
    BUS_PROTO_CANOPEN       = 0x03U,
    BUS_PROTO_PROFIBUS_DP   = 0x04U,
    BUS_PROTO_MODBUS_PLUS   = 0x05U,
    BUS_PROTO_SDI_12        = 0x06U,
    BUS_PROTO_MAX
} bus_protocol_type_t;

/* ==========================================================================
 * 工作模式（WORK_MODE）
 * ========================================================================== */
typedef enum
{
    BUS_MODE_NONE           = 0x00U,
    BUS_MODE_MASTER         = 0x01U,    /* 主站 */
    BUS_MODE_SLAVE          = 0x02U,    /* 从站 */
    BUS_MODE_SNIFFER        = 0x03U,    /* 侦听 */
    BUS_MODE_MAX
} bus_work_mode_t;

/* ==========================================================================
 * 通道状态
 * ========================================================================== */
typedef enum
{
    BUS_CHAN_STATE_IDLE         = 0x00U,    /* 空闲，未配置 */
    BUS_CHAN_STATE_CONFIGURED   = 0x01U,    /* 已配置，未启动 */
    BUS_CHAN_STATE_RUNNING      = 0x02U,    /* 运行中 */
    BUS_CHAN_STATE_ERROR        = 0x03U     /* 错误 */
} bus_channel_state_t;

/* ==========================================================================
 * 错误码
 * ========================================================================== */
typedef enum
{
    BUS_ERR_OK                  = 0x00U,
    BUS_ERR_UNKNOWN_CMD         = 0x01U,
    BUS_ERR_INVALID_VERSION     = 0x02U,
    BUS_ERR_PROTO_NOT_SUPPORT   = 0x03U,
    BUS_ERR_MODE_NOT_SUPPORT    = 0x04U,
    BUS_ERR_CHAN_NOT_INIT       = 0x05U,
    BUS_ERR_CHAN_NOT_RUNNING    = 0x06U,
    BUS_ERR_CHAN_BUSY           = 0x07U,
    BUS_ERR_INVALID_PARAM       = 0x08U,
    BUS_ERR_PHY_FAIL            = 0x09U,
    BUS_ERR_FRAME_CRC           = 0x0AU,
    BUS_ERR_TIMEOUT             = 0x0BU,
    BUS_ERR_BUFFER_OVERFLOW     = 0x0CU,
    BUS_ERR_PAYLOAD_TOO_LONG    = 0x0DU,
    BUS_ERR_INTERNAL            = 0x7FU
} bus_error_t;

/* ==========================================================================
 * 数据方向（用于 DATA_TX / DATA_RX 的 PARAM[4]）
 * ========================================================================== */
typedef enum
{
    BUS_DIR_TX          = 0x00U,    /* 发送 */
    BUS_DIR_RX          = 0x01U,    /* 接收 */
    BUS_DIR_LOOPBACK    = 0x02U,    /* 回环 */
    BUS_DIR_ERROR_FRAME = 0x03U     /* 错误帧（如 CAN 错误帧） */
} bus_direction_t;

/* ==========================================================================
 * 物理层校验位
 * ========================================================================== */
typedef enum
{
    BUS_PARITY_NONE     = 0x00U,
    BUS_PARITY_ODD      = 0x01U,
    BUS_PARITY_EVEN     = 0x02U
} bus_parity_t;

/* ==========================================================================
 * BACP 帧头部结构体（18 字节）
 * ========================================================================== */
typedef struct __attribute__((packed))
{
    uint8_t  magic;             /* 0xBA */
    uint8_t  version;           /* 0x01 */
    uint8_t  cmd;               /* 命令码 */
    uint8_t  protocol_type;     /* 协议类型 */
    uint8_t  work_mode;         /* 工作模式 */
    uint8_t  channel_id;        /* 通道号 */
    uint8_t  flags;             /* 标志位 */
    uint8_t  seq_no;            /* 序列号 */
    uint8_t  param[8];          /* 扩展参数 */
    uint16_t payload_len;       /* 负载长度，小端序 */
} bus_frame_header_t;

/* ==========================================================================
 * 通道配置结构体
 * ========================================================================== */
typedef struct
{
    uint8_t                 protocol_type;  /* bus_protocol_type_t */
    uint8_t                 work_mode;      /* bus_work_mode_t */
    uint8_t                 station_addr;   /* 站地址 */
    uint8_t                 options;        /* bit4: 终端电阻使能 */
    uint32_t                baud_rate;      /* 波特率 */
    uint8_t                 data_bits;      /* 数据位 5/6/7/8 */
    uint8_t                 stop_bits;      /* 停止位 1/2 */
    uint8_t                 parity;         /* bus_parity_t */
} bus_channel_config_t;

/* ==========================================================================
 * 通道运行时状态
 * ========================================================================== */
typedef struct
{
    uint8_t                 state;          /* bus_channel_state_t */
    uint8_t                 error_code;     /* bus_error_t */
    uint8_t                 phy_link_up;    /* 0=Down, 1=Up */
    uint8_t                 reserved[5];
} bus_channel_status_t;

/* ==========================================================================
 * 帧解析器状态机
 * ========================================================================== */
typedef enum
{
    BUS_PARSE_WAIT_MAGIC    = 0x00U,    /* 等待同步字 0xBA */
    BUS_PARSE_WAIT_HEADER   = 0x01U,    /* 等待接收剩余头部 */
    BUS_PARSE_WAIT_PAYLOAD  = 0x02U,    /* 等待接收负载 */
    BUS_PARSE_WAIT_CRC      = 0x03U,    /* 等待接收 CRC */
    BUS_PARSE_FRAME_READY   = 0x04U     /* 完整帧已就绪，待提取 */
} bus_parse_state_t;

/* ==========================================================================
 * 帧解析器上下文
 * ========================================================================== */
typedef struct
{
    bus_parse_state_t       state;                  /* 当前解析状态 */
    uint16_t                rx_index;               /* 已接收字节数 */
    uint8_t                 rx_buffer[BUS_PROTOCOL_MAX_FRAME_SIZE]; /* 接收缓冲区 */
} bus_parser_t;

/* ==========================================================================
 * 回调函数类型
 * ========================================================================== */

/*
 * 帧处理回调：当解析器收到一个完整且 CRC 校验通过的帧时调用。
 * 参数：
 *   header  — 帧头部指针（指向 parser 内部缓冲区，非持久化）
 *   payload — 负载数据指针（可能为 NULL，如果 LEN=0）
 *   user_arg — 用户传入的上下文指针
 */
typedef void (*bus_frame_handler_t)(const bus_frame_header_t *header,
                                    const uint8_t *payload,
                                    void *user_arg);

/* ==========================================================================
 * API 函数声明
 * ========================================================================== */

/* ---- CRC16 --------------------------------------------------------------- */
uint16_t bus_protocol_crc16(const uint8_t *data, uint16_t len);

/* ---- 帧封装 --------------------------------------------------------------- */
/*
 * 功能：将 header + payload 封装为完整 BACP 帧，写入 out_buf。
 * 参数：
 *   header   — 帧头部（magic/version 可由函数自动填充，也可外部预填）
 *   payload  — 负载数据指针，可为 NULL
 *   out_buf  — 输出缓冲区
 *   out_size — 输出缓冲区大小
 * 返回：
 *   > 0  — 成功，返回写入的总字节数
 *   -1   — 参数错误或缓冲区不足
 */
int32_t bus_protocol_pack(const bus_frame_header_t *header,
                          const uint8_t *payload,
                          uint8_t *out_buf,
                          uint16_t out_size);

/* ---- 流式解析器 ----------------------------------------------------------- */
/*
 * 功能：初始化解析器状态机。
 */
void bus_protocol_parse_init(bus_parser_t *parser);

/*
 * 功能：向解析器喂入一段字节流。
 * 参数：
 *   parser   — 解析器上下文
 *   data     — 输入字节流
 *   len      — 输入长度
 *   handler  — 帧处理回调（收到完整帧时调用，可为 NULL 表示只解析不回调）
 *   user_arg — 回调上下文指针
 * 返回：
 *   本次调用中共处理了多少个完整帧（≥0）
 */
int32_t bus_protocol_parse_feed(bus_parser_t *parser,
                                const uint8_t *data,
                                uint16_t len,
                                bus_frame_handler_t handler,
                                void *user_arg);

/*
 * 功能：从解析器中提取当前已就绪的完整帧（如果存在）。
 * 返回：
 *   1  — 成功提取，*out_header 和 *out_payload 已填充
 *   0  — 当前没有就绪的帧
 * 说明：
 *   提取后解析器会自动重置到 WAIT_MAGIC 状态。
 *   out_payload 指向 parser 内部缓冲区，非持久化，如需保留请复制。
 */
int32_t bus_protocol_parse_get_frame(bus_parser_t *parser,
                                     bus_frame_header_t *out_header,
                                     const uint8_t **out_payload);

/* ---- 通道管理（简化框架）--------------------------------------------------- */
/*
 * 功能：初始化通道管理子系统。
 */
void bus_channel_init(void);

/*
 * 功能：配置指定通道的协议类型和工作模式。
 * 返回：
 *   0  — 成功
 *   <0 — 错误码（bus_error_t 取负值）
 */
int32_t bus_channel_config(uint8_t channel_id, const bus_channel_config_t *config);

/*
 * 功能：启动指定通道。
 */
int32_t bus_channel_start(uint8_t channel_id);

/*
 * 功能：停止指定通道。
 */
int32_t bus_channel_stop(uint8_t channel_id);

/*
 * 功能：获取通道当前状态。
 */
int32_t bus_channel_get_status(uint8_t channel_id, bus_channel_status_t *status);

/*
 * 功能：获取通道当前配置（只读指针）。
 */
const bus_channel_config_t *bus_channel_get_config(uint8_t channel_id);

/* ---- 辅助函数 ------------------------------------------------------------- */
/*
 * 功能：将 bus_cmd_t 转换为对应的 ACK 命令码。
 */
static inline uint8_t bus_cmd_to_ack(uint8_t cmd)
{
    /* 0x01~0x7E均为可应答请求；0x7F保留为通用错误命令。 */
    if((cmd >= BUS_CMD_SET_CONFIG) && (cmd < BUS_CMD_ERROR)) {
        return (uint8_t)(cmd | BUS_CMD_ACK_BASE);
    }
    return cmd;
}

/*
 * 功能：判断 cmd 是否为应答帧。
 */
static inline uint8_t bus_cmd_is_ack(uint8_t cmd)
{
    return ((cmd & BUS_CMD_ACK_BASE) != 0U) ? 1U : 0U;
}

/*
 * 功能：获取协议类型可读字符串。
 */
const char *bus_proto_type_str(uint8_t protocol_type);

/*
 * 功能：获取工作模式可读字符串。
 */
const char *bus_work_mode_str(uint8_t work_mode);

/*
 * 功能：获取错误码可读字符串。
 */
const char *bus_error_str(uint8_t error_code);

#ifdef __cplusplus
}
#endif

#endif /* BUS_PROTOCOL_H */
