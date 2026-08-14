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
/** @brief 请求校验配置快照命令码。 */
#define BUS_RELAY_CMD_VALIDATE_CONFIG             0x21U
/** @brief 开始继电器试验命令码。 */
#define BUS_RELAY_CMD_START_TEST                 0x22U
/** @brief 请求停止继电器试验命令码。 */
#define BUS_RELAY_CMD_STOP_TEST                   0x23U
/** @brief 查询当前试验状态命令码。 */
#define BUS_RELAY_CMD_GET_TEST_STATUS             0x24U
/** @brief Qt 回送程控电源到位结果命令码。 */
#define BUS_RELAY_CMD_POWER_APPLIED               0x25U
/** @brief 下发 XML 白名单编译后的执行计划命令码。 */
#define BUS_RELAY_CMD_SET_TEST_PLAN               0x26U
/** @brief MCU 异步上报试验状态事件命令码。 */
#define BUS_RELAY_CMD_STATE_CHANGED               0x30U
/** @brief MCU 请求 Qt 设置程控电源命令码。 */
#define BUS_RELAY_CMD_POWER_REQUEST               0x31U
/** @brief MCU 上报降采样曲线数据命令码。 */
#define BUS_RELAY_CMD_SAMPLE_SNAPSHOT             0x32U
/** @brief MCU 上报触点边沿事件命令码。 */
#define BUS_RELAY_CMD_CONTACT_EVENT               0x33U
/** @brief MCU 上报保护或流程故障命令码。 */
#define BUS_RELAY_CMD_FAULT_EVENT                 0x35U
/** @brief MCU 上报试验最终结论命令码。 */
#define BUS_RELAY_CMD_TEST_FINISHED               0x36U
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

/** @brief VALIDATE_CONFIG 负载长度。 */
#define BUS_RELAY_VALIDATE_PAYLOAD_SIZE            8U
/** @brief STOP_TEST 负载长度。 */
#define BUS_RELAY_STOP_PAYLOAD_SIZE                8U
/** @brief GET_TEST_STATUS 负载长度。 */
#define BUS_RELAY_STATUS_PAYLOAD_SIZE              4U
/** @brief POWER_APPLIED 负载长度。 */
#define BUS_RELAY_POWER_APPLIED_PAYLOAD_SIZE       20U
/** @brief STATE_CHANGED 负载长度。 */
#define BUS_RELAY_STATE_PAYLOAD_SIZE               16U
/** @brief POWER_REQUEST 负载长度。 */
#define BUS_RELAY_POWER_REQUEST_PAYLOAD_SIZE       16U
/** @brief CONTACT_EVENT 负载长度。 */
#define BUS_RELAY_CONTACT_EVENT_PAYLOAD_SIZE       20U
/** @brief FAULT_EVENT 负载长度。 */
#define BUS_RELAY_FAULT_EVENT_PAYLOAD_SIZE         16U
/** @brief TEST_FINISHED 负载长度。 */
#define BUS_RELAY_TEST_FINISHED_PAYLOAD_SIZE       16U
/** @brief SET_TEST_PLAN 计划头长度。 */
#define BUS_RELAY_PLAN_HEADER_SIZE                 12U
/** @brief SET_TEST_PLAN 单条步骤长度。 */
#define BUS_RELAY_PLAN_STEP_SIZE                   16U
/** @brief SET_TEST_PLAN 末尾 CRC32 长度。 */
#define BUS_RELAY_PLAN_CRC_SIZE                    4U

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

/** @brief STATE_CHANGED 状态值，与 Qt 工作台 8 步展示对应。 */
typedef enum
{
    BUS_RELAY_STATE_IDLE = 0U,
    BUS_RELAY_STATE_LOAD_CONFIG = 1U,
    BUS_RELAY_STATE_VALIDATE_CONFIG = 2U,
    BUS_RELAY_STATE_SAFETY_CHECK = 3U,
    BUS_RELAY_STATE_PREPARE_ACQUISITION = 4U,
    BUS_RELAY_STATE_CHECK_INITIAL_CONTACT = 5U,
    BUS_RELAY_STATE_RUN_TEST = 6U,
    BUS_RELAY_STATE_JUDGE_AND_HOLD = 7U,
    BUS_RELAY_STATE_FINALIZE = 8U,
    BUS_RELAY_STATE_COMPLETED = 9U,
    BUS_RELAY_STATE_FAULT = 10U
} bus_relay_test_state_t;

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
