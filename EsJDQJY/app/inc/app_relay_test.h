#ifndef APP_RELAY_TEST_H
#define APP_RELAY_TEST_H

/**
 * @file app_relay_test.h
 * @brief 三种继电器试验的统一调度与指标输出接口。
 *
 * 模块接收网络层投递的开始命令，在独立FreeRTOS任务中执行步进、额定综合
 * 或老化试验。试验算法只产生标准结果结构，不依赖串口或BACP传输方式。
 *
 * Note 1: app_net解析START_TEST后调用app_relay_test_submit_start，不直接控制硬件。
 * Note 2: submit接口只做参数校验、幂等判断和队列投递，因此不会阻塞网络任务。
 * Note 3: app_relay_test_task是唯一业务执行入口，负责按模式串联K0、NMOS和采集。
 * Note 4: 模式1为NMOS持续闭合的单向步进升压，不包含程控电源步进降压。
 * Note 5: 模式2在额定电压下执行一次NC测量、吸合、NO测量和释放流程。
 * Note 6: 模式3重复模式2的单轮动作，并使用cycle_index区分每轮指标。
 * Note 7: 所有物理量使用带单位整数，避免不同编译器之间的浮点线路差异。
 * Note 8: 接触电阻结果的channel直接使用ADS1278-1通道0~7。
 * Note 9: 时间指标channel=0~3表示触点组，0xFF表示四组最大值汇总。
 * Note 10: valid为0表示测量条件不足，使用方不得把value=0当作有效零值。
 * Note 11: fault_flags保存采样和计算故障，后续可原样映射到BACP事件。
 * Note 12: 当前config_crc32仅接受0；正式配置快照接入后必须删除该旁路。
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 三种继电器试验模式；数值与Qt RelayCaseRule::Mode保持一致。 */
typedef enum
{
    APP_RELAY_TEST_MODE_STEP_VOLTAGE = 1, /**< 单向步进升压并捕获吸合/释放电压。 */
    APP_RELAY_TEST_MODE_RATED = 2,       /**< 额定24V下执行一次综合指标测试。 */
    APP_RELAY_TEST_MODE_AGING = 3        /**< 重复额定综合单轮流程的老化测试。 */
} app_relay_test_mode_t;

/** @brief 指标位编号，与数据库item_bit及BACP METRIC_RESULT保持一致。 */
typedef enum
{
    APP_RELAY_METRIC_COIL_POWER = 0,         /**< AMC131M02计算的线圈功率。 */
    APP_RELAY_METRIC_COIL_RESISTANCE = 1,    /**< 线圈电压除以线圈电流。 */
    APP_RELAY_METRIC_PICKUP_VOLTAGE = 2,     /**< 步进升压发生吸合时的线圈电压。 */
    APP_RELAY_METRIC_HOLD_VOLTAGE = 3,       /**< 吸合与释放电压的区间中值。 */
    APP_RELAY_METRIC_RELEASE_VOLTAGE = 4,    /**< 断开NMOS后触点释放时的线圈电压。 */
    APP_RELAY_METRIC_CONTACT_RESISTANCE = 5, /**< 当前闭合NC或NO触点的接触电阻。 */
    APP_RELAY_METRIC_PICKUP_TIME = 6,        /**< NMOS闭合至NO首次确认闭合的时间。 */
    APP_RELAY_METRIC_RELEASE_TIME = 7,       /**< NMOS断开至NC首次确认闭合的时间。 */
    APP_RELAY_METRIC_PICKUP_BOUNCE = 8,      /**< 吸合首末边沿之间的回跳时长。 */
    APP_RELAY_METRIC_PICKUP_BREAK = 9,       /**< NMOS闭合后的首个触点边沿。 */
    APP_RELAY_METRIC_RELEASE_BREAK = 10,     /**< NMOS断开后的首个触点边沿。 */
    APP_RELAY_METRIC_RELEASE_BOUNCE = 11     /**< 释放首末边沿之间的回跳时长。 */
} app_relay_test_metric_t;

/** @brief 指标整数值的固定单位；后续可直接映射BACP METRIC_RESULT.unit。 */
typedef enum
{
    APP_RELAY_UNIT_UV = 1,        /**< 微伏，适用于线圈及触点电压。 */
    APP_RELAY_UNIT_UA = 2,        /**< 微安，适用于实测恒流或线圈电流。 */
    APP_RELAY_UNIT_MILLIOHM = 3,  /**< 毫欧，适用于线圈和触点电阻。 */
    APP_RELAY_UNIT_MW = 4,        /**< 毫瓦，适用于线圈功率。 */
    APP_RELAY_UNIT_US = 5         /**< 微秒，适用于比较器边沿时间指标。 */
} app_relay_test_unit_t;

/**
 * @brief 指标结果通道编号。
 *
 * 线圈和聚合时间指标不对应某个ADS1278触点输入，使用0xFF全局通道；
 * 接触电阻直接使用bsp_ads1278_channel_t的0~7编号，从而保持
 * NO1、NC1、NO2、NC2、NO3、NC3、NO4、NC4的原理图顺序。
 */
#define APP_RELAY_RESULT_CHANNEL_GLOBAL       0xFFU

/** @brief 原理图包含4组转换触点，时间指标按组独立输出。 */
#define APP_RELAY_TEST_CONTACT_GROUP_COUNT    4U

/**
 * @brief 双阈值比较器的触点状态配置。
 *
 * 每个NC/NO触点对应两路LM2903输出，先按低位、再按高位组成2bit原始值。
 * 原理图中闭合触点使100mA流过10Ω下拉，检测点约为1V：低阈值比较器输出0、
 * 高阈值比较器输出1，因此闭合为0b10；断开检测点约0V，因此输出为0b01。
 * 0b00表示电压位于两个阈值之间，0b11按非法状态处理。
 */
#define APP_RELAY_TEST_CMP_PAIR_CLOSED_VALUE  0x2U
#define APP_RELAY_TEST_CMP_PAIR_OPEN_VALUE    0x1U

/* 编译期拒绝超出2bit范围或互相重叠的触点状态配置。 */
#if ((APP_RELAY_TEST_CMP_PAIR_CLOSED_VALUE > 0x3U) || \
     (APP_RELAY_TEST_CMP_PAIR_OPEN_VALUE > 0x3U) || \
     (APP_RELAY_TEST_CMP_PAIR_CLOSED_VALUE == APP_RELAY_TEST_CMP_PAIR_OPEN_VALUE))
#error "继电器双比较器闭合/断开状态配置无效"
#endif

/** @brief 目标触点状态至少保持该时长，才确认最终稳定，单位us。 */
#define APP_RELAY_TEST_CONTACT_STABLE_US       1000U

/** @brief 时间指标channel=0~3分别表示第1~4组触点。 */
#define APP_RELAY_RESULT_CHANNEL_CONTACT_GROUP(group_index) ((uint8_t)(group_index))

/** @brief 三种试验统一产生的一项定点指标结果。 */
typedef struct
{
    uint32_t task_id;       /**< Qt下发的任务编号，用于关联任务和结果。 */
    uint16_t cycle_index;   /**< 当前循环序号；非循环试验固定为1。 */
    uint8_t mode;           /**< app_relay_test_mode_t定义的试验模式。 */
    uint8_t item_bit;       /**< app_relay_test_metric_t定义的指标位。 */
    uint8_t channel;        /**< 接触电阻为ADC通道；时间为组号；汇总为0xFF。 */
    uint8_t unit;           /**< app_relay_test_unit_t定义的定点单位。 */
    uint8_t valid;          /**< 1表示value有效；0表示硬件条件尚不具备。 */
    uint8_t judgment;       /**< 固定为UNKNOWN；PASS/FAIL由Qt按数据库规则计算。 */
    int32_t value;          /**< 按unit解释的有符号定点数值。 */
    uint32_t fault_flags;   /**< 采样、计算或执行阶段产生的故障位图。 */
} app_relay_test_result_t;

/** @brief 配置快照中一条定点指标判定规则。 */
typedef struct
{
    uint8_t item_bit;       /**< 指标位0~11。 */
    uint8_t channel;        /**< 0通用、1 NC、2 NO。 */
    uint8_t flags;          /**< 下限、上限和必测标志位。 */
    uint8_t unit;           /**< 线路定点单位。 */
    int32_t min_value;      /**< 下限，未配置时忽略。 */
    int32_t max_value;      /**< 上限，未配置时忽略。 */
    uint32_t link_id;       /**< Qt数据库指标关联ID。 */
} app_relay_test_metric_rule_t;

/** @brief MCU保存的一份不可变测试配置快照。 */
typedef struct
{
    uint32_t task_id;       /**< Qt任务号。 */
    uint32_t config_crc32;  /**< 配置负载CRC32。 */
    uint16_t enabled_metric_mask; /**< 启用指标位图。 */
    uint16_t required_metric_mask;/**< 必测指标位图。 */
    uint16_t cycle_count;   /**< 老化循环次数。 */
    uint8_t test_mode;      /**< 三种试验模式。 */
    uint8_t contact_groups; /**< 本板当前要求为4。 */
    uint8_t metric_count;   /**< rules数组有效数量。 */
    app_relay_test_metric_rule_t rules[16]; /**< 预留扩展；当前Qt固定下发0条。 */
} app_relay_test_config_t;

/** @brief 指标结果接收器；当前默认串口，后续BACP上送模块可注册新接收器。 */
typedef void (*app_relay_test_result_handler_t)(
    const app_relay_test_result_t *result,
    void *user_context);

/** @brief 试验状态事件接收器，用于 BACP STATE_CHANGED 上送。 */
typedef void (*app_relay_test_state_handler_t)(
    uint32_t task_id,
    uint8_t mode,
    uint8_t state,
    uint8_t step_order,
    uint16_t cycle_index,
    uint16_t progress_permille,
    void *user_context);

/** @brief 试验完成事件接收器，用于 BACP TEST_FINISHED 上送。 */
typedef void (*app_relay_test_finished_handler_t)(
    uint32_t task_id,
    uint8_t result,
    uint8_t final_state,
    uint16_t completed_cycles,
    uint16_t pass_metric_mask,
    uint16_t fail_metric_mask,
    uint16_t fault_code,
    void *user_context);

typedef enum
{
    APP_RELAY_TEST_SUBMIT_OK = 0,             /**< 新任务已成功写入执行队列。 */
    APP_RELAY_TEST_SUBMIT_DUPLICATE = 1,      /**< 相同任务已运行或完成，按幂等成功。 */
    APP_RELAY_TEST_SUBMIT_ERROR_ARGUMENT = -1,/**< 任务号为0或模式不在1~3。 */
    APP_RELAY_TEST_SUBMIT_ERROR_NOT_READY = -2,/**< 执行队列尚未初始化。 */
    APP_RELAY_TEST_SUBMIT_ERROR_BUSY = -3,    /**< 当前已有其他任务运行。 */
    APP_RELAY_TEST_SUBMIT_ERROR_CONFIG = -4,  /**< 当前联调版不接受非零配置CRC。 */
    APP_RELAY_TEST_SUBMIT_ERROR_QUEUE = -5    /**< FreeRTOS队列已满，投递失败。 */
} app_relay_test_submit_status_t;

/**
 * @brief 建立统一试验命令队列并安装默认串口结果接收器。
 * @return 初始化成功返回1；队列创建失败返回0。
 */
uint8_t app_relay_test_init(void);

/**
 * @brief 注册试验指标结果接收器。
 * @param handler 结果回调；传NULL恢复默认串口输出。
 * @param user_context 调用回调时原样传回的使用方上下文。
 */
void app_relay_test_set_result_handler(app_relay_test_result_handler_t handler,
                                       void *user_context);

/** @brief 注册试验状态事件接收器；传NULL恢复默认空处理。 */
void app_relay_test_set_state_handler(app_relay_test_state_handler_t handler,
                                      void *user_context);

/** @brief 注册试验完成事件接收器；传NULL恢复默认空处理。 */
void app_relay_test_set_finished_handler(app_relay_test_finished_handler_t handler,
                                         void *user_context);

/**
 * @brief 保存Qt下发并已完成线路校验的测试配置快照。
 * @param config 配置对象，函数内部完整复制。
 * @return 保存成功返回1；参数、模式、触点组或规则非法返回0。
 */
uint8_t app_relay_test_set_config(const app_relay_test_config_t *config);

/**
 * @brief 从网络任务异步投递三种模式共用的START_TEST请求。
 * @param task_id 非零任务编号。
 * @param config_crc32 Qt配置快照CRC；当前联调阶段仅接受0。
 * @param mode app_relay_test_mode_t定义的试验模式。
 * @return app_relay_test_submit_status_t定义的投递结果。
 */
app_relay_test_submit_status_t app_relay_test_submit_start(uint32_t task_id,
                                                           uint32_t config_crc32,
                                                           uint8_t mode);

/**
 * @brief 三种继电器试验共用的FreeRTOS任务入口。
 * @param argument FreeRTOS任务参数，当前未使用。
 */
void app_relay_test_task(void *argument);

#ifdef __cplusplus
}
#endif

#endif /* APP_RELAY_TEST_H */
