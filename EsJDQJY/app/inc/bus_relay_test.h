#ifndef BUS_RELAY_TEST_H
#define BUS_RELAY_TEST_H

/**
 * @file bus_relay_test.h
 * @brief BACP继电器试验业务命令及线路字段解析定义。
 *
 * 本文件只描述协议字段，不包含GPIO控制、指标计算或界面业务。
 */

#include <stdint.h>

/** @brief 下发继电器试验配置快照命令码。 */
#define BUS_RELAY_CMD_SET_TEST_CONFIG             0x20U
/** @brief 开始继电器试验命令码。 */
#define BUS_RELAY_CMD_START_TEST                 0x22U
/** @brief START_TEST负载长度：task_id和config_crc32各4字节。 */
#define BUS_RELAY_START_PAYLOAD_SIZE             8U
/** @brief BACP帧头param数组中存放test_mode的位置。 */
#define BUS_RELAY_PARAM_TEST_MODE_INDEX           0U
/** @brief START_TEST_ACK帧头param数组中存放投递结果的位置。 */
#define BUS_RELAY_PARAM_SUBMIT_RESULT_INDEX        1U

/** @brief 配置快照固定头长度。 */
#define BUS_RELAY_CONFIG_HEADER_SIZE               64U
/** @brief 单条指标判定规则线路长度。 */
#define BUS_RELAY_METRIC_RULE_SIZE                 16U
/** @brief 固件当前最多保存的指标规则数量。 */
#define BUS_RELAY_METRIC_RULE_MAX_COUNT            16U
/** @brief 配置快照末尾CRC32字段长度。 */
#define BUS_RELAY_CONFIG_CRC_SIZE                  4U
/** @brief 单项指标异步上报命令码。 */
#define BUS_RELAY_CMD_METRIC_RESULT                0x34U
/** @brief METRIC_RESULT固定负载长度。 */
#define BUS_RELAY_METRIC_RESULT_PAYLOAD_SIZE       24U

/** @brief 指标规则flags.bit0：配置了下限。 */
#define BUS_RELAY_METRIC_FLAG_HAS_MIN              (1U << 0)
/** @brief 指标规则flags.bit1：配置了上限。 */
#define BUS_RELAY_METRIC_FLAG_HAS_MAX              (1U << 1)
/** @brief 指标规则flags.bit2：该指标为必测项。 */
#define BUS_RELAY_METRIC_FLAG_REQUIRED             (1U << 2)

/** @brief 指标判定结果，与协议METRIC_RESULT.result一致。 */
typedef enum
{
    BUS_RELAY_METRIC_RESULT_UNKNOWN = 0U,
    BUS_RELAY_METRIC_RESULT_PASS = 1U,
    BUS_RELAY_METRIC_RESULT_FAIL = 2U,
    BUS_RELAY_METRIC_RESULT_ABORTED = 3U,
    BUS_RELAY_METRIC_RESULT_FAULT = 4U
} bus_relay_metric_result_t;

/** @brief START_TEST即时应答中的无符号投递结果编码。 */
typedef enum
{
    BUS_RELAY_SUBMIT_ACCEPTED = 0U,
    BUS_RELAY_SUBMIT_DUPLICATE = 1U,
    BUS_RELAY_SUBMIT_INVALID_ARGUMENT = 2U,
    BUS_RELAY_SUBMIT_NOT_READY = 3U,
    BUS_RELAY_SUBMIT_BUSY = 4U,
    BUS_RELAY_SUBMIT_CONFIG_ERROR = 5U,
    BUS_RELAY_SUBMIT_QUEUE_FULL = 6U
} bus_relay_submit_result_t;

/**
 * @brief 从BACP小端字节流读取32位无符号整数。
 * @param data 至少包含4字节的有效输入缓冲区。
 * @return 完成字节序转换后的32位整数。
 */
static inline uint32_t bus_relay_read_le32(const uint8_t *data)
{
    return (uint32_t)data[0] |
           ((uint32_t)data[1] << 8U) |
           ((uint32_t)data[2] << 16U) |
           ((uint32_t)data[3] << 24U);
}

/** @brief 从BACP小端字节流读取16位无符号整数。 */
static inline uint16_t bus_relay_read_le16(const uint8_t *data)
{
    return (uint16_t)data[0] | ((uint16_t)data[1] << 8U);
}

/** @brief 从BACP小端字节流读取32位有符号整数。 */
static inline int32_t bus_relay_read_le_i32(const uint8_t *data)
{
    return (int32_t)bus_relay_read_le32(data);
}

/** @brief 按BACP小端序写入16位无符号整数。 */
static inline void bus_relay_write_le16(uint8_t *data, uint16_t value)
{
    data[0] = (uint8_t)(value & 0xFFU);
    data[1] = (uint8_t)((value >> 8U) & 0xFFU);
}

/** @brief 按BACP小端序写入32位无符号整数。 */
static inline void bus_relay_write_le32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)(value & 0xFFU);
    data[1] = (uint8_t)((value >> 8U) & 0xFFU);
    data[2] = (uint8_t)((value >> 16U) & 0xFFU);
    data[3] = (uint8_t)((value >> 24U) & 0xFFU);
}

#endif /* BUS_RELAY_TEST_H */
