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
/** @brief Qt 通知步进电压扫描序列结束命令码（模式1，Qt主控扫描）。 */
#define BUS_RELAY_CMD_STEP_SEQUENCE_END           0x27U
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
/** @brief 配置头内cycle_delay_ms字段偏移（u32 LE，0表示使用固件缺省500ms）。 */
#define BUS_RELAY_CONFIG_CYCLE_DELAY_OFFSET        44U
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
/** @brief STEP_SEQUENCE_END 负载长度：task_id/flags+保留/last_actual_mv。 */
#define BUS_RELAY_STEP_SEQ_END_PAYLOAD_SIZE       12U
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
/** @brief 固件允许保存的最大计划步骤数。 */
#define BUS_RELAY_PLAN_MAX_STEP_COUNT               32U
/** @brief 保持电压公式枚举：带电降压释放前最后一个四组稳定吸合点。 */
#define BUS_RELAY_HOLD_FORMULA_LAST_STABLE           2U
/*
 * METRIC_RESULT通道码扩展（保持电压区间双帧，2026-09-02）：
 * bit3保持电压拆低/高两帧发布，低值=释放电压(0xFE)，高值=吸合电压(0xFD)。
 * 0xFF=全局单值（其余指标），0~3=时间指标分组，均不冲突。
 */
#define BUS_RELAY_RESULT_CHANNEL_RANGE_LOW          0xFEU
#define BUS_RELAY_RESULT_CHANNEL_RANGE_HIGH         0xFDU
/** @brief VALIDATE_CONFIG ACK固定负载长度。 */
#define BUS_RELAY_VALIDATE_ACK_PAYLOAD_SIZE          16U

/** @brief 综合配置校验结果码。 */
typedef enum
{
    BUS_RELAY_VALIDATE_OK = 0U,
    BUS_RELAY_VALIDATE_CONFIG_MISSING = 1U,
    BUS_RELAY_VALIDATE_CONFIG_CRC = 2U,
    BUS_RELAY_VALIDATE_PLAN_MISSING = 3U,
    BUS_RELAY_VALIDATE_PLAN_FORMAT = 4U,
    BUS_RELAY_VALIDATE_TASK_MODE = 5U,
    BUS_RELAY_VALIDATE_HARDWARE = 6U,
    BUS_RELAY_VALIDATE_UNSAFE_OUTPUT = 7U,
    BUS_RELAY_VALIDATE_BUSY = 8U
} bus_relay_validate_error_t;

/**
 * @brief 综合校验错误码为BUS_RELAY_VALIDATE_HARDWARE时的详情编码。
 *
 * 详情1和2分别表示应用任务队列、AMC131M02业务测量快照尚未就绪；
 * 比较器捕获初始化错误使用0x0001xxxx，其中低16位保存
 * bsp_edge_capture_status_t的有符号原始值，便于Qt准确还原现场原因。
 */
#define BUS_RELAY_HARDWARE_DETAIL_REQUEST_QUEUE       0x00000001UL
#define BUS_RELAY_HARDWARE_DETAIL_COIL_MEASUREMENT    0x00000002UL
#define BUS_RELAY_HARDWARE_DETAIL_EDGE_CAPTURE_BASE   0x00010000UL

/** @brief STOP_TEST原因码。 */
typedef enum
{
    BUS_RELAY_STOP_USER = 1U,
    BUS_RELAY_STOP_DISCONNECT = 2U,
    BUS_RELAY_STOP_POWER_FAILED = 3U,
    BUS_RELAY_STOP_ACTION_TIMEOUT = 4U,
    BUS_RELAY_STOP_HARDWARE_FAULT = 5U
} bus_relay_stop_reason_t;

/** @brief SET_TEST_PLAN标准动作码。 */
typedef enum
{
    BUS_RELAY_ACTION_SAFE_CHECK = 1U,
    BUS_RELAY_ACTION_SET_POWER = 2U,
    BUS_RELAY_ACTION_ARM_ACQUISITION = 3U,
    BUS_RELAY_ACTION_SET_K0 = 4U,
    BUS_RELAY_ACTION_SET_NMOS = 5U,
    BUS_RELAY_ACTION_MEASURE_METRICS = 6U,
    BUS_RELAY_ACTION_LOOP_STEP_VOLTAGE = 7U,
    BUS_RELAY_ACTION_CAPTURE_PICKUP_VOLTAGE = 8U,
    BUS_RELAY_ACTION_CAPTURE_RELEASE_VOLTAGE = 9U,
    BUS_RELAY_ACTION_CALCULATE_HOLD_VOLTAGE = 10U,
    BUS_RELAY_ACTION_MEASURE_PICKUP = 11U,
    BUS_RELAY_ACTION_MEASURE_RELEASE = 12U,
    BUS_RELAY_ACTION_SAFE_FINISH = 13U
} bus_relay_plan_action_t;

/** @brief P0阶段统一故障码。 */
typedef enum
{
    BUS_RELAY_FAULT_NONE = 0x0000U,
    BUS_RELAY_FAULT_CONFIG = 0x0101U,
    BUS_RELAY_FAULT_PLAN = 0x0102U,
    BUS_RELAY_FAULT_POWER_FAILED = 0x0201U,
    BUS_RELAY_FAULT_POWER_TIMEOUT = 0x0202U,
    BUS_RELAY_FAULT_ADC = 0x0301U,
    BUS_RELAY_FAULT_COMPARATOR = 0x0302U,
    BUS_RELAY_FAULT_K0 = 0x0401U,
    BUS_RELAY_FAULT_NMOS = 0x0402U,
    BUS_RELAY_FAULT_DISCONNECTED = 0x0501U,
    BUS_RELAY_FAULT_USER_STOP = 0x0502U,
    BUS_RELAY_FAULT_INTERNAL = 0x0601U
} bus_relay_fault_code_t;

/** @brief FAULT_EVENT严重度。 */
typedef enum
{
    BUS_RELAY_SEVERITY_INFO = 1U,
    BUS_RELAY_SEVERITY_ABORT = 2U,
    BUS_RELAY_SEVERITY_EMERGENCY = 3U
} bus_relay_fault_severity_t;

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
