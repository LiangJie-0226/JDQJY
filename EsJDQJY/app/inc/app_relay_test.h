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
 * Note 4: 模式1保持NMOS闭合完成步进升/降压；PH13上升/下降沿分别判定
 *         吸合/释放，并记录对应步进点的AMC131M02 CH1线圈电压。
 * Note 5: 模式2在额定电压下执行一次NC测量、吸合、NO测量和释放流程。
 * Note 6: 模式3重复模式2的单轮动作，并使用cycle_index区分每轮指标。
 * Note 7: 所有物理量使用带单位整数，避免不同编译器之间的浮点线路差异。
 * Note 8: 接触电阻结果的channel直接使用ADS1278-1通道0~7。
 * Note 9: 时间指标channel=0~3表示触点组，0xFF表示四组最大值汇总。
 * Note 10: valid为0表示测量条件不足，使用方不得把value=0当作有效零值。
 * Note 11: fault_flags保存采样和计算故障，后续可原样映射到BACP事件。
 * Note 12: START_TEST必须携带非零配置CRC，并与已经综合校验的配置快照完全一致。
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 三种继电器试验模式；数值与Qt RelayCaseRule::Mode保持一致。 */
typedef enum
{
    APP_RELAY_TEST_MODE_STEP_VOLTAGE = 1, /**< 步进升/降压并按PH13边沿捕获电压。 */
    APP_RELAY_TEST_MODE_RATED = 2,       /**< 额定24V下执行一次综合指标测试。 */
    APP_RELAY_TEST_MODE_AGING = 3        /**< 重复额定综合单轮流程的老化测试。 */
} app_relay_test_mode_t;

/** @brief 指标位编号，与数据库item_bit及BACP METRIC_RESULT保持一致。 */
typedef enum
{
    APP_RELAY_METRIC_COIL_POWER = 0,         /**< AMC131M02计算的线圈功率。 */
    APP_RELAY_METRIC_COIL_RESISTANCE = 1,    /**< 线圈电压除以线圈电流。 */
    APP_RELAY_METRIC_PICKUP_VOLTAGE = 2,     /**< PH13下降沿步进点的CH1线圈电压。 */
    APP_RELAY_METRIC_HOLD_VOLTAGE = 3,       /**< 降压时四组仍全部保持吸合的最低线圈电压。 */
    APP_RELAY_METRIC_RELEASE_VOLTAGE = 4,    /**< PH13上升沿步进点的CH1线圈电压。 */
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
    APP_RELAY_UNIT_US = 5,        /**< 微秒，适用于比较器边沿时间指标。 */
    APP_RELAY_UNIT_MICROOHM = 6   /**< 微欧，保留接触电阻计算精度；旧毫欧编码不变。 */
} app_relay_test_unit_t;

/**
 * @brief 指标结果通道编号。
 *
 * 线圈和聚合时间指标不对应某个ADS1278触点输入，使用0xFF全局通道；
 * 接触电阻直接使用bsp_ads1278_channel_t的0~7编号，从而保持
 * NC1、NO1、NC2、NO2、NC3、NO3、NC4、NO4的实板通道顺序。
 */
#define APP_RELAY_RESULT_CHANNEL_GLOBAL       0xFFU

/** @brief 原理图包含4组转换触点，时间指标按组独立输出。 */
#define APP_RELAY_TEST_CONTACT_GROUP_COUNT    4U

/** @brief 目标触点状态至少保持该时长，才确认最终稳定，单位us。 */
#define APP_RELAY_TEST_CONTACT_STABLE_US       1000U

/**
 * @brief 老化试验相邻两轮之间缺省安全等待时间，单位ms。
 *
 * Qt可在SET_TEST_CONFIG中下发cycle_delay_ms覆盖该缺省值（0视为缺省）。
 * 该参数只影响一轮完成到下一轮开始的间隔，不改变本轮内部NMOS闭合/
 * 断开和指标捕获时序；等待过程支持停止与断线打断。
 */
#define APP_RELAY_TEST_AGING_CYCLE_DELAY_MS     500U

/** @brief 详细阶段定位日志开关：0保留六步流程、结果与异常；1额外输出
 *  执行/计划明细和PH13诊断，用于定位卡点。仅控制日志，不改变执行流程。 */
#define APP_RELAY_TEST_VERBOSE_DIAGNOSTIC_ENABLE 0U

/*
 * 指标简洁日志模式（沿用原时间调试宏名）：1=保留流程步骤、完整指标名称、
 * 数值、单位、参与计算的通道电压/电流及异常；省略稳定标志和老化汇总行。
 * 测量、发布与统计逻辑不变，仅控制打印。
 * 0=额外打印接触/线圈采样明细和老化汇总，供联调核对。
 */
#define APP_RELAY_TEST_TIMING_DEBUG_LOG_ENABLE  1U

/*
 * 接触电阻测量瞬间的ADS1278整帧16通道采样快照日志。
 * 1=在NC/NO每个测量步骤输出两行（CH01~CH08、CH09~CH16，单位mV），
 * 采样帧与接触电阻计算使用的是同一帧，便于把异常指标与原始通道
 * 电压逐一对齐；0=关闭。当前默认关闭，需要时临时改为1。
 */
#define APP_RELAY_TEST_ADS_FRAME_LOG_ENABLE   0U

/**
 * @brief ADS1278 DMA联调隔离开关。
 *
 * 0=暂时不初始化/启动比较器时间捕获，也不计算发布六项时间指标，避免
 * 高频比较器中断干扰ADS1278 DMA验证；1=恢复正式时间测量流程。
 * 【待确认】ADS1278 TAE与跨帧稳定归零后必须恢复为1并重新验收时间指标。
 */
#define APP_RELAY_TEST_TIMING_CAPTURE_ENABLE  1U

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
    uint32_t cycle_delay_ms;/**< 老化相邻两轮间隔，单位ms；0按500ms缺省。 */
    int32_t start_voltage_mv; /**< 步进测试起始电压，单位mV。 */
    int32_t max_voltage_mv;   /**< 步进测试最高电压，单位mV。 */
    int32_t step_voltage_mv;  /**< 步进间隔，单位mV。 */
    int32_t rated_voltage_mv; /**< 额定/老化预置电压，单位mV。 */
    uint32_t stable_time_ms;  /**< 每个步进点稳定等待，单位ms。 */
    uint32_t energize_time_ms;/**< 单轮线圈通电时间，单位ms。 */
    uint32_t deenergize_time_ms;/**< 单轮线圈断电时间，单位ms。 */
    uint32_t action_timeout_ms;/**< 单动作超时，单位ms。 */
    uint8_t test_mode;      /**< 三种试验模式。 */
    uint8_t contact_groups; /**< 本板当前要求为4。 */
    uint8_t metric_count;   /**< rules数组有效数量。 */
    app_relay_test_metric_rule_t rules[16]; /**< 预留扩展；当前Qt固定下发0条。 */
} app_relay_test_config_t;

/** @brief SET_TEST_PLAN中的一条不可变标准动作。 */
typedef struct
{
    uint8_t order;
    uint8_t action;
    uint8_t owner;
    uint8_t flags;
    int8_t state;
    int32_t argument0;
    int32_t argument1;
} app_relay_test_plan_step_t;

/** @brief Qt下发、固件校验后保存的不可变执行计划。 */
typedef struct
{
    uint32_t task_id;
    uint32_t plan_crc32;
    uint16_t plan_version;
    uint16_t cycle_count;
    uint8_t step_count;
    uint8_t safety_finalize_version;
    uint8_t cycle_first_order;
    uint8_t cycle_last_order;
    uint8_t test_mode;
    app_relay_test_plan_step_t steps[32];
} app_relay_test_plan_t;

/** @brief 当前任务状态快照，供GET_TEST_STATUS直接上报。 */
typedef struct
{
    uint32_t task_id;
    uint8_t mode;
    uint8_t state;
    uint8_t step_order;
    uint16_t cycle_index;
    uint16_t progress_permille;
} app_relay_test_status_t;

/** @brief 指标结果扩展接收器；串口固定输出，BACP模块通过该回调追加远端上报。 */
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

/** @brief 试验流程故障上报回调。 */
typedef void (*app_relay_test_fault_handler_t)(
    uint32_t task_id,
    uint16_t fault_code,
    uint8_t state,
    uint8_t step_order,
    uint32_t detail,
    uint16_t cycle_index,
    uint8_t severity,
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
 * @brief 注册串口之外的试验指标扩展接收器。
 * @param handler 扩展结果回调；传NULL时仅保留固定串口输出。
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
 * @brief 通知当前活动任务：Qt主控的步进电压扫描序列已结束。
 * @param task_id 发送STEP_SEQUENCE_END时携带的任务号。
 * @return 匹配当前活动任务并已置位返回1；任务不匹配或空闲返回0。
 */
uint8_t app_relay_test_notify_sequence_end(uint32_t task_id);

/** @brief 注册故障事件回调；传NULL时仅执行安全收尾。 */
void app_relay_test_set_fault_handler(app_relay_test_fault_handler_t handler,
                                      void *user_context);

/**
 * @brief 保存Qt下发并已完成线路校验的测试配置快照。
 * @param config 配置对象，函数内部完整复制。
 * @return 保存成功返回1；参数、模式、触点组或规则非法返回0。
 */
uint8_t app_relay_test_set_config(const app_relay_test_config_t *config);

/** @brief 保存已完成线路CRC校验的执行计划。 */
uint8_t app_relay_test_set_plan(const app_relay_test_plan_t *plan);

/**
 * @brief 记录最近一次SET_TEST_PLAN因线路格式或CRC错误被拒绝。
 *
 * 网络层无法构造合法计划快照时调用；下一次综合校验将返回
 * BUS_RELAY_VALIDATE_PLAN_FORMAT，而不是笼统的“计划缺失”。
 */
void app_relay_test_mark_plan_invalid(void);

/** @brief 综合校验配置、计划、任务绑定、硬件就绪和输出安全状态。 */
uint8_t app_relay_test_validate(uint32_t task_id,
                                uint32_t config_crc32,
                                uint16_t *error_code,
                                uint32_t *detail);

/** @brief 请求当前任务安全停止；接口只通知业务任务，不直接操作GPIO。 */
uint8_t app_relay_test_request_stop(uint32_t task_id, uint8_t reason);

/** @brief 交付Qt返回的程控电源到位结果。 */
uint8_t app_relay_test_apply_power(uint32_t task_id,
                                   uint32_t request_id,
                                   int32_t target_voltage_mv,
                                   int32_t actual_voltage_mv,
                                   uint8_t applied);

/** @brief 读取当前任务状态快照。 */
void app_relay_test_get_status(app_relay_test_status_t *status);
/** @brief 原子占用空闲试验窗口，成功返回 1，忙返回 0。 */
uint8_t app_relay_test_begin_maintenance(void);
/** @brief 固化完成后释放试验启动窗口。 */
void app_relay_test_end_maintenance(void);

/**
 * @brief 从网络任务异步投递三种模式共用的START_TEST请求。
 * @param task_id 非零任务编号。
 * @param config_crc32 Qt配置快照CRC；必须非零并匹配当前任务的已校验配置。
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
