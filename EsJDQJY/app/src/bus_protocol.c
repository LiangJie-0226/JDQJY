/*
 * ============================================================================
 * 文件名称：bus_protocol.c
 * 模块名称：BACP — Bus Analyzer Control Protocol
 * 版本：v1.0
 * 说明：总线分析仪控制协议实现，包含 CRC16、帧封装、流式解析、通道管理。
 * ============================================================================
 */

#include "bus_protocol.h"
#include <string.h>

/* ==========================================================================
 * CRC-16 / Modbus 标准算法
 * 多项式：x^16 + x^15 + x^2 + 1 (0x8005)
 * 初始值：0xFFFF
 * ========================================================================== */
static const uint16_t s_crc16_table[256] =
{
    0x0000, 0xC0C1, 0xC181, 0x0140, 0xC301, 0x03C0, 0x0280, 0xC241,
    0xC601, 0x06C0, 0x0780, 0xC741, 0x0500, 0xC5C1, 0xC481, 0x0440,
    0xCC01, 0x0CC0, 0x0D80, 0xCD41, 0x0F00, 0xCFC1, 0xCE81, 0x0E40,
    0x0A00, 0xCAC1, 0xCB81, 0x0B40, 0xC901, 0x09C0, 0x0880, 0xC841,
    0xD801, 0x18C0, 0x1980, 0xD941, 0x1B00, 0xDBC1, 0xDA81, 0x1A40,
    0x1E00, 0xDEC1, 0xDF81, 0x1F40, 0xDD01, 0x1DC0, 0x1C80, 0xDC41,
    0x1400, 0xD4C1, 0xD581, 0x1540, 0xD701, 0x17C0, 0x1680, 0xD641,
    0xD201, 0x12C0, 0x1380, 0xD341, 0x1100, 0xD1C1, 0xD081, 0x1040,
    0xF001, 0x30C0, 0x3180, 0xF141, 0x3300, 0xF3C1, 0xF281, 0x3240,
    0x3600, 0xF6C1, 0xF781, 0x3740, 0xF501, 0x35C0, 0x3480, 0xF441,
    0x3C00, 0xFCC1, 0xFD81, 0x3D40, 0xFF01, 0x3FC0, 0x3E80, 0xFE41,
    0xFA01, 0x3AC0, 0x3B80, 0xFB41, 0x3900, 0xF9C1, 0xF881, 0x3840,
    0x2800, 0xE8C1, 0xE981, 0x2940, 0xEB01, 0x2BC0, 0x2A80, 0xEA41,
    0xEE01, 0x2EC0, 0x2F80, 0xEF41, 0x2D00, 0xEDC1, 0xEC81, 0x2C40,
    0xE401, 0x24C0, 0x2580, 0xE541, 0x2700, 0xE7C1, 0xE681, 0x2640,
    0x2200, 0xE2C1, 0xE381, 0x2340, 0xE101, 0x21C0, 0x2080, 0xE041,
    0xA001, 0x60C0, 0x6180, 0xA141, 0x6300, 0xA3C1, 0xA281, 0x6240,
    0x6600, 0xA6C1, 0xA781, 0x6740, 0xA501, 0x65C0, 0x6480, 0xA441,
    0x6C00, 0xACC1, 0xAD81, 0x6D40, 0xAF01, 0x6FC0, 0x6E80, 0xAE41,
    0xAA01, 0x6AC0, 0x6B80, 0xAB41, 0x6900, 0xA9C1, 0xA881, 0x6840,
    0x7800, 0xB8C1, 0xB981, 0x7940, 0xBB01, 0x7BC0, 0x7A80, 0xBA41,
    0xBE01, 0x7EC0, 0x7F80, 0xBF41, 0x7D00, 0xBDC1, 0xBC81, 0x7C40,
    0xB401, 0x74C0, 0x7580, 0xB541, 0x7700, 0xB7C1, 0xB681, 0x7640,
    0x7200, 0xB2C1, 0xB381, 0x7340, 0xB101, 0x71C0, 0x7080, 0xB041,
    0x5000, 0x90C1, 0x9181, 0x5140, 0x9301, 0x53C0, 0x5280, 0x9241,
    0x9601, 0x56C0, 0x5780, 0x9741, 0x5500, 0x95C1, 0x9481, 0x5440,
    0x9C01, 0x5CC0, 0x5D80, 0x9D41, 0x5F00, 0x9FC1, 0x9E81, 0x5E40,
    0x5A00, 0x9AC1, 0x9B81, 0x5B40, 0x9901, 0x59C0, 0x5880, 0x9841,
    0x8801, 0x48C0, 0x4980, 0x8941, 0x4B00, 0x8BC1, 0x8A81, 0x4A40,
    0x4E00, 0x8EC1, 0x8F81, 0x4F40, 0x8D01, 0x4DC0, 0x4C80, 0x8C41,
    0x4400, 0x84C1, 0x8581, 0x4540, 0x8701, 0x47C0, 0x4680, 0x8641,
    0x8201, 0x42C0, 0x4380, 0x8341, 0x4100, 0x81C1, 0x8081, 0x4040
};

uint16_t bus_protocol_crc16(const uint8_t *data, uint16_t len)
{
    uint16_t crc = 0xFFFFU;
    uint16_t i;

    if(data == NULL) {
        return 0U;
    }

    for(i = 0U; i < len; i++) {
        crc = (uint16_t)((crc >> 8U) ^ s_crc16_table[(crc ^ data[i]) & 0xFFU]);
    }

    return crc;
}

/* ==========================================================================
 * 帧封装
 * ========================================================================== */
int32_t bus_protocol_pack(const bus_frame_header_t *header,
                          const uint8_t *payload,
                          uint8_t *out_buf,
                          uint16_t out_size)
{
    uint16_t total_len;
    uint16_t payload_len;
    uint16_t crc;

    if((header == NULL) || (out_buf == NULL)) {
        return -1;
    }

    payload_len = header->payload_len;

    if(payload_len > BUS_PROTOCOL_MAX_PAYLOAD) {
        return -1;
    }

    total_len = (uint16_t)(BUS_PROTOCOL_OVERHEAD + payload_len);
    if(total_len > out_size) {
        return -1;
    }

    /* 填充头部 */
    out_buf[0] = BUS_PROTOCOL_MAGIC;
    out_buf[1] = BUS_PROTOCOL_VERSION;
    out_buf[2] = header->cmd;
    out_buf[3] = header->protocol_type;
    out_buf[4] = header->work_mode;
    out_buf[5] = header->channel_id;
    out_buf[6] = header->flags;
    out_buf[7] = header->seq_no;
    (void)memcpy(&out_buf[8], header->param, 8U);
    out_buf[16] = (uint8_t)(payload_len & 0xFFU);
    out_buf[17] = (uint8_t)((payload_len >> 8U) & 0xFFU);

    /* 填充负载 */
    if((payload != NULL) && (payload_len > 0U)) {
        (void)memcpy(&out_buf[18], payload, payload_len);
    }

    /* 计算并填充 CRC16 */
    crc = bus_protocol_crc16(out_buf, (uint16_t)(18U + payload_len));
    out_buf[18U + payload_len] = (uint8_t)(crc & 0xFFU);
    out_buf[19U + payload_len] = (uint8_t)((crc >> 8U) & 0xFFU);

    return (int32_t)total_len;
}

/* ==========================================================================
 * 流式解析器
 * ========================================================================== */
void bus_protocol_parse_init(bus_parser_t *parser)
{
    if(parser == NULL) {
        return;
    }

    parser->state = BUS_PARSE_WAIT_MAGIC;
    parser->rx_index = 0U;
    (void)memset(parser->rx_buffer, 0, sizeof(parser->rx_buffer));
}

/*
 * 内部辅助：处理一个已接收到的完整帧
 */
static int32_t bus_protocol_parse_process_frame(bus_parser_t *parser,
                                                bus_frame_handler_t handler,
                                                void *user_arg)
{
    bus_frame_header_t header;
    uint16_t payload_len;
    uint16_t frame_total_len;
    uint16_t calc_crc;
    uint16_t recv_crc;
    const uint8_t *payload;

    if(parser->rx_index < BUS_PROTOCOL_OVERHEAD) {
        return 0;
    }

    /* 解析头部 */
    header.magic = parser->rx_buffer[0];
    header.version = parser->rx_buffer[1];
    header.cmd = parser->rx_buffer[2];
    header.protocol_type = parser->rx_buffer[3];
    header.work_mode = parser->rx_buffer[4];
    header.channel_id = parser->rx_buffer[5];
    header.flags = parser->rx_buffer[6];
    header.seq_no = parser->rx_buffer[7];
    (void)memcpy(header.param, &parser->rx_buffer[8], 8U);
    payload_len = (uint16_t)(parser->rx_buffer[16] | ((uint16_t)parser->rx_buffer[17] << 8U));
    header.payload_len = payload_len;

    /* 校验 magic */
    if(header.magic != BUS_PROTOCOL_MAGIC) {
        return -1;
    }

    /* 校验 version */
    if(header.version != BUS_PROTOCOL_VERSION) {
        return -1;
    }

    /* 校验 payload 长度 */
    if(payload_len > BUS_PROTOCOL_MAX_PAYLOAD) {
        return -1;
    }

    frame_total_len = (uint16_t)(BUS_PROTOCOL_OVERHEAD + payload_len);
    if(parser->rx_index < frame_total_len) {
        return 0; /* 帧还未收完 */
    }

    /* 校验 CRC */
    calc_crc = bus_protocol_crc16(parser->rx_buffer, (uint16_t)(18U + payload_len));
    recv_crc = (uint16_t)(parser->rx_buffer[18U + payload_len] |
                          ((uint16_t)parser->rx_buffer[19U + payload_len] << 8U));

    if(calc_crc != recv_crc) {
        return -1;
    }

    /* 提取 payload 指针 */
    payload = (payload_len > 0U) ? &parser->rx_buffer[18] : NULL;

    /* 调用回调 */
    if(handler != NULL) {
        handler(&header, payload, user_arg);
    }

    return 1;
}

int32_t bus_protocol_parse_feed(bus_parser_t *parser,
                                const uint8_t *data,
                                uint16_t len,
                                bus_frame_handler_t handler,
                                void *user_arg)
{
    uint16_t i;
    int32_t  frame_count = 0;
    int32_t  ret;

    if((parser == NULL) || (data == NULL) || (len == 0U)) {
        return 0;
    }

    for(i = 0U; i < len; i++) {
        const uint8_t byte = data[i];

        switch(parser->state) {
        case BUS_PARSE_WAIT_MAGIC:
            if(byte == BUS_PROTOCOL_MAGIC) {
                parser->rx_buffer[0] = byte;
                parser->rx_index = 1U;
                parser->state = BUS_PARSE_WAIT_HEADER;
            }
            break;

        case BUS_PARSE_WAIT_HEADER:
            parser->rx_buffer[parser->rx_index] = byte;
            parser->rx_index++;

            if(parser->rx_index >= BUS_PROTOCOL_HEADER_SIZE) {
                /* 已收到完整头部，解析 payload_len */
                uint16_t payload_len = (uint16_t)(parser->rx_buffer[16] |
                                                  ((uint16_t)parser->rx_buffer[17] << 8U));

                if(payload_len > BUS_PROTOCOL_MAX_PAYLOAD) {
                    /* payload 长度非法，丢弃并重新寻找 magic */
                    parser->state = BUS_PARSE_WAIT_MAGIC;
                    parser->rx_index = 0U;
                } else if(payload_len == 0U) {
                    /* 无 payload，直接等待 CRC */
                    parser->state = BUS_PARSE_WAIT_CRC;
                } else {
                    parser->state = BUS_PARSE_WAIT_PAYLOAD;
                }
            }
            break;

        case BUS_PARSE_WAIT_PAYLOAD:
            parser->rx_buffer[parser->rx_index] = byte;
            parser->rx_index++;
            {
                uint16_t payload_len = (uint16_t)(parser->rx_buffer[16] |
                                                  ((uint16_t)parser->rx_buffer[17] << 8U));
                uint16_t needed = (uint16_t)(BUS_PROTOCOL_HEADER_SIZE + payload_len);

                if(parser->rx_index >= needed) {
                    parser->state = BUS_PARSE_WAIT_CRC;
                }
            }
            break;

        case BUS_PARSE_WAIT_CRC:
            parser->rx_buffer[parser->rx_index] = byte;
            parser->rx_index++;

            if(parser->rx_index >= (BUS_PROTOCOL_HEADER_SIZE + 2U)) {
                /* 已收到头部 + CRC，现在验证 */
                uint16_t payload_len = (uint16_t)(parser->rx_buffer[16] |
                                                  ((uint16_t)parser->rx_buffer[17] << 8U));
                uint16_t frame_total = (uint16_t)(BUS_PROTOCOL_OVERHEAD + payload_len);

                if(parser->rx_index >= frame_total) {
                    ret = bus_protocol_parse_process_frame(parser, handler, user_arg);
                    if(ret > 0) {
                        frame_count++;
                    }
                    /* 无论成功失败，都重置到 WAIT_MAGIC */
                    parser->state = BUS_PARSE_WAIT_MAGIC;
                    parser->rx_index = 0U;
                }
            }
            break;

        case BUS_PARSE_FRAME_READY:
            /* 不应进入此状态，保险处理 */
            parser->state = BUS_PARSE_WAIT_MAGIC;
            parser->rx_index = 0U;
            break;

        default:
            parser->state = BUS_PARSE_WAIT_MAGIC;
            parser->rx_index = 0U;
            break;
        }
    }

    return frame_count;
}

int32_t bus_protocol_parse_get_frame(bus_parser_t *parser,
                                     bus_frame_header_t *out_header,
                                     const uint8_t **out_payload)
{
    uint16_t payload_len;

    if((parser == NULL) || (out_header == NULL) || (out_payload == NULL)) {
        return 0;
    }

    if(parser->state != BUS_PARSE_FRAME_READY) {
        return 0;
    }

    /* 解析头部 */
    out_header->magic = parser->rx_buffer[0];
    out_header->version = parser->rx_buffer[1];
    out_header->cmd = parser->rx_buffer[2];
    out_header->protocol_type = parser->rx_buffer[3];
    out_header->work_mode = parser->rx_buffer[4];
    out_header->channel_id = parser->rx_buffer[5];
    out_header->flags = parser->rx_buffer[6];
    out_header->seq_no = parser->rx_buffer[7];
    (void)memcpy(out_header->param, &parser->rx_buffer[8], 8U);
    payload_len = (uint16_t)(parser->rx_buffer[16] | ((uint16_t)parser->rx_buffer[17] << 8U));
    out_header->payload_len = payload_len;

    *out_payload = (payload_len > 0U) ? &parser->rx_buffer[18] : NULL;

    /* 重置解析器 */
    parser->state = BUS_PARSE_WAIT_MAGIC;
    parser->rx_index = 0U;

    return 1;
}

/* ==========================================================================
 * 通道管理
 * ========================================================================== */

/* 通道运行时对象 */
typedef struct
{
    bus_channel_config_t    config;     /* 当前配置 */
    bus_channel_status_t    status;     /* 当前状态 */
    uint8_t                 inited;     /* 是否已初始化 */
} bus_channel_runtime_t;

static bus_channel_runtime_t s_channels[BUS_PROTOCOL_CHANNEL_COUNT];
static uint8_t s_channel_sys_inited = 0U;

void bus_channel_init(void)
{
    uint8_t i;

    if(s_channel_sys_inited != 0U) {
        return;
    }

    for(i = 0U; i < BUS_PROTOCOL_CHANNEL_COUNT; i++) {
        (void)memset(&s_channels[i], 0, sizeof(bus_channel_runtime_t));
        s_channels[i].status.state = BUS_CHAN_STATE_IDLE;
        s_channels[i].inited = 1U;
    }

    s_channel_sys_inited = 1U;
}

int32_t bus_channel_config(uint8_t channel_id, const bus_channel_config_t *config)
{
    bus_channel_runtime_t *ch;

    if((channel_id >= BUS_PROTOCOL_CHANNEL_COUNT) || (config == NULL)) {
        return -(int32_t)BUS_ERR_INVALID_PARAM;
    }

    if(s_channel_sys_inited == 0U) {
        return -(int32_t)BUS_ERR_CHAN_NOT_INIT;
    }

    ch = &s_channels[channel_id];

    if(ch->inited == 0U) {
        return -(int32_t)BUS_ERR_CHAN_NOT_INIT;
    }

    /* 状态检查：只能在 IDLE 或 CONFIGURED 状态配置 */
    if((ch->status.state != BUS_CHAN_STATE_IDLE) &&
       (ch->status.state != BUS_CHAN_STATE_CONFIGURED)) {
        return -(int32_t)BUS_ERR_CHAN_BUSY;
    }

    /* 校验协议类型 */
    if((config->protocol_type >= (uint8_t)BUS_PROTO_MAX) &&
       (config->protocol_type != (uint8_t)BUS_PROTO_NONE)) {
        return -(int32_t)BUS_ERR_PROTO_NOT_SUPPORT;
    }

    /* 校验工作模式 */
    if((config->work_mode >= (uint8_t)BUS_MODE_MAX) &&
       (config->work_mode != (uint8_t)BUS_MODE_NONE)) {
        return -(int32_t)BUS_ERR_MODE_NOT_SUPPORT;
    }

    /* 保存配置 */
    ch->config = *config;
    ch->status.state = BUS_CHAN_STATE_CONFIGURED;
    ch->status.error_code = BUS_ERR_OK;

    return 0;
}

int32_t bus_channel_start(uint8_t channel_id)
{
    bus_channel_runtime_t *ch;

    if(channel_id >= BUS_PROTOCOL_CHANNEL_COUNT) {
        return -(int32_t)BUS_ERR_INVALID_PARAM;
    }

    if(s_channel_sys_inited == 0U) {
        return -(int32_t)BUS_ERR_CHAN_NOT_INIT;
    }

    ch = &s_channels[channel_id];

    if(ch->inited == 0U) {
        return -(int32_t)BUS_ERR_CHAN_NOT_INIT;
    }

    if(ch->status.state != BUS_CHAN_STATE_CONFIGURED) {
        return -(int32_t)BUS_ERR_CHAN_NOT_RUNNING;
    }

    /* TODO: 调用底层驱动初始化并启动物理通道 */
    /* 例如：uart_init(channel_id, config.baud_rate, ...) */
    /*       can_init(channel_id, config.baud_rate, ...) */
    /*       profibus_init(channel_id, ...) */

    ch->status.state = BUS_CHAN_STATE_RUNNING;
    ch->status.error_code = BUS_ERR_OK;
    ch->status.phy_link_up = 1U; /* 假设启动成功，实际应由底层驱动更新 */

    return 0;
}

int32_t bus_channel_stop(uint8_t channel_id)
{
    bus_channel_runtime_t *ch;

    if(channel_id >= BUS_PROTOCOL_CHANNEL_COUNT) {
        return -(int32_t)BUS_ERR_INVALID_PARAM;
    }

    if(s_channel_sys_inited == 0U) {
        return -(int32_t)BUS_ERR_CHAN_NOT_INIT;
    }

    ch = &s_channels[channel_id];

    if(ch->inited == 0U) {
        return -(int32_t)BUS_ERR_CHAN_NOT_INIT;
    }

    if(ch->status.state != BUS_CHAN_STATE_RUNNING) {
        return -(int32_t)BUS_ERR_CHAN_NOT_RUNNING;
    }

    /* TODO: 调用底层驱动关闭物理通道 */

    ch->status.state = BUS_CHAN_STATE_CONFIGURED;
    ch->status.phy_link_up = 0U;

    return 0;
}

int32_t bus_channel_get_status(uint8_t channel_id, bus_channel_status_t *status)
{
    bus_channel_runtime_t *ch;

    if((channel_id >= BUS_PROTOCOL_CHANNEL_COUNT) || (status == NULL)) {
        return -(int32_t)BUS_ERR_INVALID_PARAM;
    }

    if(s_channel_sys_inited == 0U) {
        return -(int32_t)BUS_ERR_CHAN_NOT_INIT;
    }

    ch = &s_channels[channel_id];

    if(ch->inited == 0U) {
        return -(int32_t)BUS_ERR_CHAN_NOT_INIT;
    }

    *status = ch->status;
    return 0;
}

const bus_channel_config_t *bus_channel_get_config(uint8_t channel_id)
{
    if(channel_id >= BUS_PROTOCOL_CHANNEL_COUNT) {
        return NULL;
    }

    if(s_channel_sys_inited == 0U) {
        return NULL;
    }

    if(s_channels[channel_id].inited == 0U) {
        return NULL;
    }

    return &s_channels[channel_id].config;
}

/* ==========================================================================
 * 辅助字符串函数
 * ========================================================================== */
const char *bus_proto_type_str(uint8_t protocol_type)
{
    switch(protocol_type) {
    case BUS_PROTO_NONE:        return "NONE";
    case BUS_PROTO_MODBUS_RTU:  return "MODBUS_RTU";
    case BUS_PROTO_MODBUS_TCP:  return "MODBUS_TCP";
    case BUS_PROTO_CANOPEN:     return "CANOPEN";
    case BUS_PROTO_PROFIBUS_DP: return "PROFIBUS_DP";
    case BUS_PROTO_MODBUS_PLUS: return "MODBUS_PLUS";
    case BUS_PROTO_SDI_12:      return "SDI_12";
    default:                    return "UNKNOWN";
    }
}

const char *bus_work_mode_str(uint8_t work_mode)
{
    switch(work_mode) {
    case BUS_MODE_NONE:     return "NONE";
    case BUS_MODE_MASTER:   return "MASTER";
    case BUS_MODE_SLAVE:    return "SLAVE";
    case BUS_MODE_SNIFFER:  return "SNIFFER";
    default:                return "UNKNOWN";
    }
}

const char *bus_error_str(uint8_t error_code)
{
    switch(error_code) {
    case BUS_ERR_OK:                return "OK";
    case BUS_ERR_UNKNOWN_CMD:       return "UNKNOWN_CMD";
    case BUS_ERR_INVALID_VERSION:   return "INVALID_VERSION";
    case BUS_ERR_PROTO_NOT_SUPPORT: return "PROTO_NOT_SUPPORT";
    case BUS_ERR_MODE_NOT_SUPPORT:  return "MODE_NOT_SUPPORT";
    case BUS_ERR_CHAN_NOT_INIT:     return "CHAN_NOT_INIT";
    case BUS_ERR_CHAN_NOT_RUNNING:  return "CHAN_NOT_RUNNING";
    case BUS_ERR_CHAN_BUSY:         return "CHAN_BUSY";
    case BUS_ERR_INVALID_PARAM:     return "INVALID_PARAM";
    case BUS_ERR_PHY_FAIL:          return "PHY_FAIL";
    case BUS_ERR_FRAME_CRC:         return "FRAME_CRC";
    case BUS_ERR_TIMEOUT:           return "TIMEOUT";
    case BUS_ERR_BUFFER_OVERFLOW:   return "BUFFER_OVERFLOW";
    case BUS_ERR_PAYLOAD_TOO_LONG:  return "PAYLOAD_TOO_LONG";
    case BUS_ERR_INTERNAL:          return "INTERNAL";
    default:                        return "UNKNOWN";
    }
}
