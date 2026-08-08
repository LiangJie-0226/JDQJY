/*
 * 文件名称：test.c
 *
 * 模块说明：
 *   test 模块用于现场总线外层协议的联调验证。
 *   当前版本只处理原始字节流，不处理文本协议。
 *
 * 当前联调规则：
 *   1. 下位机接收上位机发送的完整外层协议帧。
 *   2. 下位机只解析外层协议字段，不解析数据协议报文内部内容。
 *   3. 回复时仅修改上层“命令”字段，数据协议报文原样返回。
 *   4. 串口只打印回复包的十六进制内容，便于观察实际回包。
 */

#include "test.h"
#include "usb_debug.h"

#include <stdio.h>
#include <string.h>

/* 外层协议固定参数定义。 */
#define TEST_BACP_HEADER_SIZE      5U      /* 包头长度：AA 55 AA 55 AA */
#define TEST_BACP_MIN_FRAME_SIZE   13U     /* 最小帧长度：包头+版本+模式+协议+命令+长度+CRC */
#define TEST_BACP_MAX_FRAME_SIZE   256U    /* 单帧最大长度，当前联调阶段按 256 字节限制 */
#define TEST_HEARTBEAT_REQ_CMD     0x10U   /* 心跳请求命令 */
#define TEST_HEARTBEAT_RSP_CMD     0x11U   /* 心跳回复命令 */

/*
 * 字节流解析器。
 * 用于缓存同一网口收到的原始字节，并在缓存中查找完整协议帧。
 */
typedef struct
{
    uint8_t buffer[TEST_BACP_MAX_FRAME_SIZE * 2U];
    uint16_t len;
} test_stream_parser_t;

/*
 * 协议帧解析结果。
 * 该结构体只保存外层协议字段和数据协议报文指针，不复制 payload 内容。
 */
typedef struct
{
    uint8_t version;
    uint8_t mode;
    uint8_t protocol;
    uint8_t command;
    uint16_t payload_len;
    const uint8_t *payload;
    uint16_t calc_crc;
    uint16_t recv_crc;
} test_frame_t;

/* 固定包头：AA 55 AA 55 AA。 */
static const uint8_t s_bacp_header[TEST_BACP_HEADER_SIZE] = {0xAAU, 0x55U, 0xAAU, 0x55U, 0xAAU};

/* RMII字节流解析缓存。 */
static test_stream_parser_t s_rmii_parser = {0};

/*
 * 函数名称：test_log
 * 功能说明：通过 USB 调试口输出字符串日志。
 * 参数 text：待输出的字符串。
 * 返回值：无。
 */
static void test_log(const char *text)
{
    if(text != NULL) {
        (void)usb_debug_write((const uint8_t *)text, (uint16_t)strlen(text));
    }
}

/*
 * 函数名称：test_get_parser
 * 功能说明：根据网口类型返回对应的字节流解析器。
 * 参数 port：应用层网口枚举。
 * 返回值：解析器指针。
 */
static test_stream_parser_t *test_get_parser(app_net_port_t port)
{
    (void)port;
    return &s_rmii_parser;
}

/*
 * 函数名称：test_crc16_modbus
 * 功能说明：按 CRC16/MODBUS 算法计算校验值。
 * 参数 data：待计算数据首地址。
 * 参数 len：待计算数据长度。
 * 返回值：16 位 CRC 结果。
 */
static uint16_t test_crc16_modbus(const uint8_t *data, uint16_t len)
{
    uint16_t crc = 0xFFFFU;
    uint16_t i;
    uint8_t bit;

    if(data == NULL) {
        return 0U;
    }

    for(i = 0U; i < len; i++) {
        crc ^= data[i];
        for(bit = 0U; bit < 8U; bit++) {
            if((crc & 0x0001U) != 0U) {
                crc = (uint16_t)((crc >> 1U) ^ 0xA001U);
            } else {
                crc >>= 1U;
            }
        }
    }

    return crc;
}

/*
 * 函数名称：test_hex_char
 * 功能说明：把 4bit 数值转换为十六进制字符。
 * 参数 value：输入值，仅低 4bit 有效。
 * 返回值：对应的十六进制字符。
 */
static char test_hex_char(uint8_t value)
{
    value &= 0x0FU;
    return (value < 10U) ? (char)('0' + value) : (char)('A' + (value - 10U));
}

/*
 * 函数名称：test_log_reply_hex
 * 功能说明：把回复包按十六进制格式打印到串口。
 * 参数 frame：回复包首地址。
 * 参数 frame_len：回复包长度。
 * 返回值：无。
 *
 * 说明：
 *   当前联调阶段只关注下位机最终回出的标准回复包，
 *   因此串口只打印回复包，不打印请求包细节。
 */
static void test_log_reply_hex(const uint8_t *frame, uint16_t frame_len)
{
    char line[192];
    uint16_t i;
    uint16_t pos;

    if((frame == NULL) || (frame_len == 0U)) {
        return;
    }

    pos = (uint16_t)snprintf(line, sizeof(line), "[回复包] ");
    for(i = 0U; (i < frame_len) && (pos < (uint16_t)(sizeof(line) - 4U)); i++) {
        line[pos++] = test_hex_char((uint8_t)(frame[i] >> 4U));
        line[pos++] = test_hex_char(frame[i]);
        line[pos++] = ' ';
    }
    line[pos++] = '\r';
    line[pos++] = '\n';
    line[pos] = '\0';
    test_log(line);
}

/*
 * 函数名称：test_response_command
 * 功能说明：根据请求命令映射回复命令。
 * 参数 request_command：上位机请求命令。
 * 返回值：下位机应答命令。
 *
 * 命令映射规则：
 *   0x01 -> 0x83  数据回复
 *   0x02/0x03/0x04 -> 0x81 确认回复
 *   0x05 -> 0x84  状态回复
 *   0x10 -> 0x11  心跳回复
 *   其他 -> 0x82  否认回复
 */
static uint8_t test_response_command(uint8_t request_command)
{
    switch(request_command) {
    case 0x01U:
        return 0x83U;
    case 0x02U:
    case 0x03U:
    case 0x04U:
        return 0x81U;
    case 0x05U:
        return 0x84U;
    case TEST_HEARTBEAT_REQ_CMD:
        return TEST_HEARTBEAT_RSP_CMD;
    default:
        return 0x82U;
    }
}

/*
 * 函数名称：test_parse_frame
 * 功能说明：解析一帧完整的外层协议报文。
 * 参数 frame：完整协议帧首地址。
 * 参数 frame_len：协议帧长度。
 * 参数 out_frame：输出解析结果。
 * 返回值：0 表示解析成功，-1 表示失败。
 */
static int32_t test_parse_frame(const uint8_t *frame, uint16_t frame_len, test_frame_t *out_frame)
{
    uint16_t payload_len;

    if((frame == NULL) || (out_frame == NULL) || (frame_len < TEST_BACP_MIN_FRAME_SIZE)) {
        return -1;
    }

    if(memcmp(frame, s_bacp_header, TEST_BACP_HEADER_SIZE) != 0) {
        return -1;
    }

    payload_len = (uint16_t)(((uint16_t)frame[9] << 8U) | frame[10]);
    if(frame_len != (uint16_t)(TEST_BACP_MIN_FRAME_SIZE + payload_len)) {
        return -1;
    }

    out_frame->version = frame[5];
    out_frame->mode = frame[6];
    out_frame->protocol = frame[7];
    out_frame->command = frame[8];
    out_frame->payload_len = payload_len;
    out_frame->payload = (payload_len > 0U) ? &frame[11] : NULL;
    out_frame->calc_crc = test_crc16_modbus(&frame[5], (uint16_t)(6U + payload_len));
    out_frame->recv_crc = (uint16_t)(((uint16_t)frame[11U + payload_len] << 8U) |
                                     frame[12U + payload_len]);
    return 0;
}

/*
 * 函数名称：test_build_frame
 * 功能说明：按标准外层协议重新封装回复包。
 * 参数 request：请求帧解析结果。
 * 参数 response_command：回复命令。
 * 参数 out_frame：输出缓冲区。
 * 参数 out_size：输出缓冲区大小。
 * 参数 out_len：输出实际回复长度。
 * 返回值：0 表示成功，-1 表示失败。
 *
 * 说明：
 *   回复包沿用请求中的版本、模式、协议和数据协议报文，
 *   只替换“命令”字段，并重新计算 CRC。
 */
static int32_t test_build_frame(const test_frame_t *request,
                                uint8_t response_command,
                                uint8_t *out_frame,
                                uint16_t out_size,
                                uint16_t *out_len)
{
    uint16_t crc;
    uint16_t frame_len;

    if((request == NULL) || (out_frame == NULL) || (out_len == NULL)) {
        return -1;
    }

    frame_len = (uint16_t)(TEST_BACP_MIN_FRAME_SIZE + request->payload_len);
    if(frame_len > out_size) {
        return -1;
    }

    (void)memcpy(out_frame, s_bacp_header, TEST_BACP_HEADER_SIZE);
    out_frame[5] = request->version;
    out_frame[6] = request->mode;
    out_frame[7] = request->protocol;
    out_frame[8] = response_command;
    out_frame[9] = (uint8_t)((request->payload_len >> 8U) & 0xFFU);
    out_frame[10] = (uint8_t)(request->payload_len & 0xFFU);

    if((request->payload != NULL) && (request->payload_len > 0U)) {
        (void)memcpy(&out_frame[11], request->payload, request->payload_len);
    }

    crc = test_crc16_modbus(&out_frame[5], (uint16_t)(6U + request->payload_len));
    out_frame[11U + request->payload_len] = (uint8_t)((crc >> 8U) & 0xFFU);
    out_frame[12U + request->payload_len] = (uint8_t)(crc & 0xFFU);
    *out_len = frame_len;
    return 0;
}

/*
 * 函数名称：test_find_header
 * 功能说明：在缓存中查找协议包头位置。
 * 参数 data：缓存首地址。
 * 参数 len：缓存长度。
 * 返回值：找到时返回包头偏移，未找到返回 -1。
 */
static int16_t test_find_header(const uint8_t *data, uint16_t len)
{
    uint16_t i;

    if((data == NULL) || (len < TEST_BACP_HEADER_SIZE)) {
        return -1;
    }

    for(i = 0U; i <= (uint16_t)(len - TEST_BACP_HEADER_SIZE); i++) {
        if(memcmp(&data[i], s_bacp_header, TEST_BACP_HEADER_SIZE) == 0) {
            return (int16_t)i;
        }
    }

    return -1;
}

/*
 * 函数名称：test_process_frame
 * 功能说明：处理一帧完整请求并生成回复。
 * 参数 port：请求来源网口。
 * 参数 frame：完整请求帧首地址。
 * 参数 frame_len：请求帧长度。
 * 返回值：无。
 *
 * 处理流程：
 *   1. 解析外层协议。
 *   2. 校验 CRC。
 *   3. 根据请求命令映射回复命令。
 *   4. 保持数据协议报文原样不变，重新封装回复包。
 *   5. 串口打印回复十六进制包。
 *   6. 通过原来源网口发回上位机。
 */
static void test_process_frame(app_net_port_t port, const uint8_t *frame, uint16_t frame_len)
{
    uint8_t rsp_frame[TEST_BACP_MAX_FRAME_SIZE];
    uint16_t rsp_len = 0U;
    uint8_t rsp_cmd;
    test_frame_t req;

    if(test_parse_frame(frame, frame_len, &req) != 0) {
        return;
    }

    if(req.calc_crc != req.recv_crc) {
        return;
    }

    rsp_cmd = test_response_command(req.command);
    if(test_build_frame(&req, rsp_cmd, rsp_frame, sizeof(rsp_frame), &rsp_len) != 0) {
        return;
    }

    test_log_reply_hex(rsp_frame, rsp_len);
    (void)app_net_send_bytes(port, rsp_frame, rsp_len);
}

/*
 * 函数名称：test_send_demo
 * 功能说明：测试任务周期调用的示例接口。
 * 返回值：无。
 *
 * 说明：
 *   当前联调阶段不主动发送任何测试文本，避免干扰上位机协议联调。
 */
void test_send_demo(void)
{
    /* 当前阶段保留空实现。 */
}

/*
 * 函数名称：test_net_on_message
 * 功能说明：兼容旧文本协议入口。
 * 返回值：无。
 *
 * 说明：
 *   当前版本只联调字节协议，因此该接口保留但不处理任何文本消息。
 */
void test_net_on_message(app_net_port_t port,
                         tcp_client_msg_type_t type,
                         const char *payload,
                         uint16_t len)
{
    (void)port;
    (void)type;
    (void)payload;
    (void)len;
}

/*
 * 函数名称：test_net_on_bytes
 * 功能说明：原始字节流接收入口。
 * 参数 port：数据来源网口。
 * 参数 data：本次收到的字节数据。
 * 参数 len：本次收到的字节长度。
 * 返回值：无。
 *
 * 说明：
 *   该函数负责在流式数据中查找完整协议帧，支持粘包和拆包场景。
 */
void test_net_on_bytes(app_net_port_t port,
                       const uint8_t *data,
                       uint16_t len)
{
    test_stream_parser_t *parser;

    if((data == NULL) || (len == 0U)) {
        return;
    }

    parser = test_get_parser(port);
    if(parser == NULL) {
        return;
    }

    /* 缓冲区放不下新数据时直接复位，避免越界。 */
    if((uint16_t)(parser->len + len) > (uint16_t)sizeof(parser->buffer)) {
        parser->len = 0U;
    }

    if((uint16_t)(parser->len + len) > (uint16_t)sizeof(parser->buffer)) {
        return;
    }

    (void)memcpy(&parser->buffer[parser->len], data, len);
    parser->len = (uint16_t)(parser->len + len);

    while(parser->len >= TEST_BACP_HEADER_SIZE) {
        int16_t offset;
        uint16_t payload_len;
        uint16_t frame_len;

        offset = test_find_header(parser->buffer, parser->len);
        if(offset < 0) {
            /*
             * 未找到包头时保留尾部少量字节，
             * 以便处理“包头刚好被拆到下一次接收”的场景。
             */
            if(parser->len > (TEST_BACP_HEADER_SIZE - 1U)) {
                (void)memmove(parser->buffer,
                              &parser->buffer[parser->len - (TEST_BACP_HEADER_SIZE - 1U)],
                              TEST_BACP_HEADER_SIZE - 1U);
                parser->len = TEST_BACP_HEADER_SIZE - 1U;
            }
            break;
        }

        /* 包头前存在杂散字节时，丢弃无效前导数据。 */
        if(offset > 0) {
            (void)memmove(parser->buffer, &parser->buffer[offset], parser->len - (uint16_t)offset);
            parser->len = (uint16_t)(parser->len - (uint16_t)offset);
        }

        if(parser->len < TEST_BACP_MIN_FRAME_SIZE) {
            break;
        }

        payload_len = (uint16_t)(((uint16_t)parser->buffer[9] << 8U) | parser->buffer[10]);
        frame_len = (uint16_t)(TEST_BACP_MIN_FRAME_SIZE + payload_len);

        /*
         * 帧长度异常时向前丢 1 字节重新同步，
         * 避免错误长度导致解析器长期卡死。
         */
        if(frame_len > TEST_BACP_MAX_FRAME_SIZE) {
            (void)memmove(parser->buffer, &parser->buffer[1], parser->len - 1U);
            parser->len--;
            continue;
        }

        /* 数据还未收完整时，等待下一次字节流补齐。 */
        if(parser->len < frame_len) {
            break;
        }

        test_process_frame(port, parser->buffer, frame_len);

        /* 继续处理缓存中后续可能存在的下一帧。 */
        if(parser->len > frame_len) {
            (void)memmove(parser->buffer, &parser->buffer[frame_len], parser->len - frame_len);
        }
        parser->len = (uint16_t)(parser->len - frame_len);
    }
}
