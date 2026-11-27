/**
 * @file app_relay_test.c
 * @brief 三种继电器试验的业务流程调度、指标计算和结果发布实现。
 *
 * Note 1: 本文件位于应用层，只组织试验步骤，不直接实现SPI、GPIO或USB驱动。
 * Note 2: GPIO安全互锁由bsp_relay_control负责，ADS1278采样由bsp_ads1278负责。
 * Note 3: 线圈物理量由app_coil_measure提供，触点前端反算由app_contact提供。
 * Note 4: 网络接收任务只调用app_relay_test_submit_start投递请求，不执行延时流程。
 * Note 5: app_relay_test_task从队列取出请求后，在独立FreeRTOS任务中执行试验。
 *
 * 一、所有模式共同的启动顺序
 * Note 6:  1. 调用bsp_relay_control_safe_off，确保K0和线圈NMOS均断开。
 * Note 7:  2. 当前联调版等待1秒，模拟Qt程控电源已经达到案例目标电压。
 * Note 8:  3. 等待AMC131M02产生有效线圈采样，超时则进入安全收尾。
 * Note 9:  4. 闭合K0，将程控电源接入继电器测试回路。
 * Note 10: 5. 初始化比较器统一计时和边沿捕获；失败时仅时间指标无效。
 * Note 11: 6. 根据mode分派步进升压、额定24V综合或老化测试。
 *
 * 二、模式1：步进升压测试（Qt主控扫描、MCU触点稳态捕获）
 * Note 12: 1. Qt按案例参数逐点升压（start→max全程，不因吸合提前停止），
 *           末点保持电压不变并发送STEP_SEQUENCE_END；固件发布全部指标、
 *           TEST_FINISHED后Qt才断开程控电源。
 * Note 13: 2. 固件闭合NMOS后按固定节拍轮询16路触点比较器（GPIO直读）。
 * Note 14: 3. 四组全部达到"NC断开+NO闭合"稳态（5ms二次确认滤除过渡
 *           态）即吸合，判沿瞬间取最新AMC CH1中值快照为吸合电压。
 * Note 15: 4. PH13下降沿与四组全NC稳态并行作为释放判据（取窗口最小值
 *           剔释放反峰伪样本）；序列结束时四组仍全NO吸合说明流程无降压
 *           释放段，释放/保持电压按valid=0发布并立即收尾。
 * Note 16: 5. 每次取值后重建AMC窗口，两个沿互不混入对方之前的样本。
 * Note 17: 6. Qt完成扫描后发送STEP_SEQUENCE_END；固件断开NMOS并发布指标。
 * Note 18: 7. 保持电压不做单独计算，直接取[释放电压,吸合电压]区间，
 *           拆通道0xFE(低)/0xFD(高)两帧发布。
 * Note 19: 8. PH13线圈施密特阈值折算线圈侧约23.8V/17.9V，与继电器实际
 *           吸合点(15~17V)不匹配，仅作日志参考；触点稳态判据只用于
 *           模式1电压指标，不影响模式2/3时间指标逻辑。
 *
 * 三、模式2：额定24V综合测试
 * Note 24: 1. Qt先将程控电源设置为24V并确认到位，当前由1秒临时等待代替。
 * Note 25: 2. K0闭合且NMOS断开时，继电器处于释放态。
 * Note 26: 3. 同步读取ADS1278-1的NC1~NC4压降和ADS1278-2的四路恒流。
 * Note 27: 4. 只计算当前闭合的四组NC接触电阻，NO开路侧不计算电阻。
 * Note 28: 5. 启动吸合边沿捕获并闭合NMOS，将该动作作为吸合统一时间参考。
 * Note 29: 6. 等待继电器稳定吸合，同时收集全部比较器边沿。
 * Note 30: 7. 读取AMC131M02线圈电压、电流，并发布线圈阻抗和功率。
 * Note 31: 8. 四组分别根据NC断开、NO首次/最终闭合计算吸合三项时间。
 * Note 32: 9. 稳定吸合后只计算NO1~NO4接触电阻，NC开路侧不计算。
 * Note 33: 10. 启动释放边沿捕获并断开NMOS，将该动作作为释放统一时间参考。
 * Note 34: 11. 四组分别收集NO断开、NC首次/最终闭合和回跳边沿。
 * Note 35: 12. 发布释放断开、释放时间和释放回跳指标。
 *
 * 四、模式3：老化测试
 * Note 36: 1. K0在整个老化任务期间保持闭合，避免每轮机械操作K0。
 * Note 37: 2. 每轮调用与模式2相同的NC测量、NMOS吸合、NO测量和释放流程。
 * Note 38: 3. 每轮产生独立cycle_index，便于后续BACP结果关联和趋势分析。
 * Note 39: 4. 线圈功率和阻抗累计最小值、平均值、最大值及故障次数。
 * Note 40: 5. 任一轮NMOS动作失败立即退出循环并进入统一安全收尾。
 *
 * 五、原理图通道和换算规则
 * Note 41: ADS1278-1 CH1/3/5/7依次为NC1~NC4触点压降。
 * Note 42: ADS1278-1 CH2/4/6/8依次为NO1~NO4触点压降。
 * Note 43: ADS1278-2 CH8/7/6/5依次为恒流源1~4监测电压。
 * Note 44: 每路恒流采样电阻为4.7欧姆，监测模拟链路总差分增益约为1。
 * Note 45: 实际测试电流I(uA)=abs(Umonitor(uV))/4.7欧姆。
 * Note 46: app_contact先反算约101.2004倍触点模拟前端，再按实际电流计算电阻。
 * Note 47: 结果统一使用整数物理单位，线路协议不得发送C语言float内存。
 *
 * 六、统一退出顺序
 * Note 48: 正常完成、采样超时、控制失败都必须跳转或落入cleanup路径。
 * Note 49: cleanup先停止比较器捕获，再调用safe_off依次断开NMOS和K0。
 * Note 50: 当前默认结果处理器只打印串口；后续可替换为BACP结果上报器。
 */
#include "app_relay_test.h"

#include "app_coil_measure.h"
#include "app_contact.h"
#include "app_adc_buffer.h"
#include "bus_relay_test.h"
#include "bsp_ads1278.h"
#include "bsp_edge_capture.h"
#include "bsp_relay_control.h"
#include "usb_debug.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* Note 51: 以下宏是当前联调默认值，不能视为正式案例配置。 */
/* Note 52: 时间宏统一使用毫秒，进入FreeRTOS接口前通过pdMS_TO_TICKS转换。 */
/* Note 53: 电压宏统一使用毫伏，和Qt案例XML中的电压单位保持一致。 */
/* 当前联调参数；完整版本由SET_TEST_CONFIG不可变快照替换。 */
#define APP_RELAY_TEST_ACTION_ON_MS               300U   /* NMOS闭合300ms后读取本阶段模拟量并计算指标。 */
#define APP_RELAY_TEST_ACTION_OFF_MS              300U   /* NMOS断开后等待触点完成释放。 */
#define APP_RELAY_TEST_CAPTURE_WINDOW_MS          \
    (BSP_EDGE_CAPTURE_CONFIG_WINDOW_US / 1000U)          /* 硬件时间捕获窗口，随bsp_edge_capture.h配置为25ms。 */
#define APP_RELAY_TEST_STEP_START_MV               0U     /* 步进测试起始目标电压。 */
#define APP_RELAY_TEST_STEP_MAX_MV                 24000U /* 步进测试最高目标电压。 */
#define APP_RELAY_TEST_STEP_MV                     1000U  /* 相邻两个目标点间隔1V。 */
#define APP_RELAY_TEST_STEP_STABLE_MS              100U   /* 每个目标点的临时稳定等待。 */
/** @brief 触点稳态轮询周期(ms)：快于电源斜坡与触点过渡时长，保证不漏沿。 */
#define APP_RELAY_TEST_STEP_POLL_MS               2U
/** @brief 触点稳态二次确认间隔(ms)：滤除触点过渡/抖动瞬间的混合电平。 */
#define APP_RELAY_TEST_STEP_CONTACT_CONFIRM_MS    5U
/** @brief 四组触点全部达到目标稳态时的组位图。 */
#define APP_RELAY_TEST_ALL_CONTACT_GROUPS_MASK    0x0FU

/*
 * 恒流源原理图参数：每路使用4.7Ω采样电阻。监测前端先由100k/100k
 * 分压为1/2，再由THS4551的2k/1k网络放大2倍，总差分增益约为1倍。
 * ADS1278测得的监测差分电压满足：Vadc = I × 4.7Ω。
 * 使用千分数保存参数，避免在固件业务计算中引入浮点数。
 */
#define APP_RELAY_TEST_CURRENT_SHUNT_MILLIOHM      4700U
#define APP_RELAY_TEST_CURRENT_MONITOR_GAIN_X1000  1000U
#define APP_RELAY_TEST_MIN_CONTACT_CURRENT_UA      1000U
/** @brief 联调阶段使用测量起点之后连续3帧的逐通道中值。 */
#define APP_RELAY_TEST_CONTACT_SAMPLE_COUNT         3U
/** @brief 等待新鲜ADS1278帧的最大时间，超时后终止本轮。 */
#define APP_RELAY_TEST_CONTACT_FRAME_TIMEOUT_MS     200U

/** @brief ADS1278不可用或还没有完整帧。 */
#define APP_RELAY_TEST_FAULT_ADS1278               (1UL << 0)
/** @brief 恒流监测值过低，不能可靠计算接触电阻。 */
#define APP_RELAY_TEST_FAULT_CONTACT_CURRENT       (1UL << 1)
/** @brief 触点换算失败、极性异常或ADC接近满量程。 */
#define APP_RELAY_TEST_FAULT_CONTACT_CONVERSION    (1UL << 2)
/** @brief 比较器边沿环形缓冲发生溢出，时间序列不完整。 */
#define APP_RELAY_TEST_FAULT_EDGE_OVERFLOW          (1UL << 3)
/** @brief 历史初态故障位保留；单路边沿方案不再由二位静态编码置位。 */
#define APP_RELAY_TEST_FAULT_CONTACT_INITIAL_STATE  (1UL << 4)
/** @brief 捕获结束时目标触点没有稳定保持闭合。 */
#define APP_RELAY_TEST_FAULT_CONTACT_NOT_STABLE     (1UL << 5)
/** @brief 目标触点闭合早于原触点断开，触点转换顺序异常。 */
#define APP_RELAY_TEST_FAULT_CONTACT_SEQUENCE       (1UL << 6)
/** @brief 比较器捕获驱动未启用，所有时间指标无效。 */
#define APP_RELAY_TEST_FAULT_CAPTURE_UNAVAILABLE    (1UL << 7)
/** @brief 本轮未取得AMC131M02线圈电压/电流有效快照。 */
#define APP_RELAY_TEST_FAULT_COIL_SAMPLE            (1UL << 8)
/** @brief 保留的历史故障位；新方案中PH13仅诊断，不再因其缺失置位。 */
#define APP_RELAY_TEST_FAULT_TIME_ZERO_FALLBACK     (1UL << 9)

/*
 * 通道排列依据2026-08-24实板核对结论与bsp_ads1278_channel_t：
 * ADS1278-1：CH1/3/5/7为NC1~NC4，CH2/4/6/8为NO1~NO4（与早期原理图
 * 摘录相反，以释放态实测承流通道为准）；
 * ADS1278-2：CH8/7/6/5依次为恒流源1~4监测。
 */
static const bsp_ads1278_channel_t s_contact_no_channels[4] = {
    BSP_ADS1278_CHANNEL_CONTACT1_NO, /* Note 54: 组1常开触点位于ADC1-CH2。 */
    BSP_ADS1278_CHANNEL_CONTACT2_NO, /* Note 55: 组2常开触点位于ADC1-CH4。 */
    BSP_ADS1278_CHANNEL_CONTACT3_NO, /* Note 56: 组3常开触点位于ADC1-CH6。 */
    BSP_ADS1278_CHANNEL_CONTACT4_NO  /* Note 57: 组4常开触点位于ADC1-CH8。 */
};

static const bsp_ads1278_channel_t s_contact_nc_channels[4] = {
    BSP_ADS1278_CHANNEL_CONTACT1_NC, /* Note 58: 组1常闭触点位于ADC1-CH1。 */
    BSP_ADS1278_CHANNEL_CONTACT2_NC, /* Note 59: 组2常闭触点位于ADC1-CH3。 */
    BSP_ADS1278_CHANNEL_CONTACT3_NC, /* Note 60: 组3常闭触点位于ADC1-CH5。 */
    BSP_ADS1278_CHANNEL_CONTACT4_NC  /* Note 61: 组4常闭触点位于ADC1-CH7。 */
};

static const bsp_ads1278_channel_t s_current_monitor_channels[4] = {
    BSP_ADS1278_CHANNEL_CURRENT_SOURCE1, /* Note 62: 源1位于ADC2-CH8。 */
    BSP_ADS1278_CHANNEL_CURRENT_SOURCE2, /* Note 63: 源2位于ADC2-CH7。 */
    BSP_ADS1278_CHANNEL_CURRENT_SOURCE3, /* Note 64: 源3位于ADC2-CH6。 */
    BSP_ADS1278_CHANNEL_CURRENT_SOURCE4  /* Note 65: 源4位于ADC2-CH5。 */
};

/* Note 66: 队列只传递任务号和模式，禁止传递指向Qt接收缓冲区的临时指针。 */
typedef struct
{
    uint32_t task_id; /* Qt生成的非零任务号，用于幂等判断和结果关联。 */
    uint8_t mode;     /* 取值1~3，与app_relay_test_mode_t保持一致。 */
} app_relay_test_request_t;

/** @brief 单组触点在一次吸合或释放窗口内的三项时间。 */
typedef struct
{
    uint32_t break_us;              /* 时间零点到原闭合触点首次断开的时间。 */
    uint32_t action_us;             /* 时间零点到目标触点首次可靠闭合的时间。 */
    uint32_t bounce_us;             /* 目标触点首次闭合到末次有效闭合的时间。 */
    uint32_t first_target_us;       /* 目标触点首次确认闭合的绝对窗口时间戳。 */
    uint32_t final_target_us;       /* 目标触点末次有效闭合的绝对窗口时间戳。 */
    uint32_t first_source_open_us;  /* 原闭合触点首次确认断开的绝对窗口时间戳。 */
    uint32_t fault_flags;           /* 本组初态、顺序、稳定性和缓冲故障。 */
    uint8_t break_valid;            /* 原闭合触点已经确认断开。 */
    uint8_t action_valid;           /* 目标触点已经确认稳定闭合。 */
    uint8_t bounce_valid;           /* 已经形成可计算的首次和末次闭合时间。 */
    uint8_t target_rebound_pending; /* 首次闭合后出现过确认OPEN，待再次闭合。 */
} app_relay_test_group_timing_t;

/** @brief 一次吸合或释放窗口内4组触点的独立计算结果。 */
typedef struct
{
    app_relay_test_group_timing_t group[APP_RELAY_TEST_CONTACT_GROUP_COUNT];
    uint32_t initial_state_mask;    /* NMOS动作前17路比较器的同步初始状态。 */
    uint32_t final_state_mask;      /* 捕获窗口停止时17路比较器的同步状态。 */
    uint32_t command_us;            /* NMOS GPIO动作时刻，所有正式时间指标的统一零点。 */
    uint32_t end_us;                /* 捕获停止前的同源计数器时间。 */
    uint32_t overflow_count;        /* 环形缓冲丢失的边沿数量。 */
} app_relay_test_timing_window_t;

/* Note 68: 老化统计只保留累计量和极值，不在片内RAM保存全部历史。 */
typedef struct
{
    uint64_t power_sum_mw;               /* 有效轮次线圈功率累加和。 */
    uint64_t resistance_sum_milliohm;    /* 有效轮次线圈阻抗累加和。 */
    uint32_t power_min_mw;               /* 老化期间最小线圈功率。 */
    uint32_t power_max_mw;               /* 老化期间最大线圈功率。 */
    uint32_t resistance_min_milliohm;    /* 老化期间最小线圈阻抗。 */
    uint32_t resistance_max_milliohm;    /* 老化期间最大线圈阻抗。 */
    uint32_t valid_count;                /* 已纳入统计的有效轮次。 */
    uint32_t fault_count;                /* 线圈采样携带故障标志的轮次。 */
} app_relay_test_statistics_t;

/* Note 69: 静态状态只由本模块维护，外部必须通过公开接口访问。 */
static QueueHandle_t s_request_queue; /* 网络任务到试验任务的FreeRTOS队列。 */
static volatile uint32_t s_active_task_id; /* 0为空闲，非0表示正在运行。 */
static uint8_t s_maintenance_active;
static volatile uint32_t s_last_task_id; /* 保存最近完成任务号用于幂等应答。 */
static app_relay_test_result_handler_t s_result_handler; /* 当前指标输出回调。 */
static void *s_result_context; /* 注册回调时由使用方提供的透明上下文。 */
static app_relay_test_state_handler_t s_state_handler; /* 试验状态事件回调。 */
static void *s_state_context;
static app_relay_test_finished_handler_t s_finished_handler; /* 完成事件回调。 */
static void *s_finished_context;
static app_relay_test_config_t s_test_config; /* Qt最近一次完整下发的不可变配置快照。 */
static uint8_t s_test_config_valid; /* 1表示s_test_config已经完成结构校验。 */
static app_relay_test_plan_t s_test_plan; /* Qt下发并完成CRC校验的执行计划。 */
static uint8_t s_test_plan_valid; /* 1表示计划结构与安全收尾均有效。 */
static uint8_t s_test_plan_invalid; /* 1表示最近计划因格式或CRC错误被拒绝。 */
static app_relay_test_status_t s_status; /* GET_TEST_STATUS读取的原子状态快照。 */
static TaskHandle_t s_test_task_handle; /* 运行试验任务句柄，用于控制通知。 */
static volatile uint8_t s_stop_requested; /* 非0表示需要尽快进入安全收尾。 */
static volatile uint8_t s_stop_reason; /* bus_relay_stop_reason_t停止原因。 */
static app_relay_test_fault_handler_t s_fault_handler;
static void *s_fault_context;
static volatile uint32_t s_power_request_id;
static volatile uint32_t s_pending_power_request_id;
static volatile int32_t s_pending_power_target_mv;
static volatile uint8_t s_power_response_ready;
static volatile uint8_t s_power_response_applied;
static volatile int32_t s_power_actual_mv;
/* Qt发送STEP_SEQUENCE_END后置位，模式1扫描循环据此退出并进入收尾。 */
static volatile uint8_t s_sequence_end_requested;
/* 捕获停止后在任务上下文按CCR原始计数排序，避免跨Timer的NVIC先后改变事件顺序。 */
static bsp_edge_capture_event_t
    s_timing_events[BSP_EDGE_CAPTURE_EVENT_BUFFER_SIZE];

#define APP_RELAY_NOTIFY_STOP                       (1UL << 0)
#define APP_RELAY_NOTIFY_POWER                      (1UL << 1)

/** @brief 多任务安全地把一条流程日志追加到USB虚拟串口。 */
static void app_relay_test_log(const char *format, ...)
{
    char line[256];      /* Note 70: 栈上定长缓冲限制单条日志最大长度。 */
    va_list arguments;   /* Note 71: 保存可变参数遍历状态。 */
    int length;          /* Note 72: 保存格式化所需或实际写入字符数。 */

#if (APP_RELAY_TEST_VERBOSE_DIAGNOSTIC_ENABLE == 0U)
    /*
     * 正常模式隐藏阶段定位和计划解释明细，只保留流程摘要、指标及失败日志。
     * 失败、超时、终止以及无有效快照的详细行继续输出，避免隐藏异常。
     */
    if((format != NULL) &&
       ((strncmp(format, "[执行步骤]", sizeof("[执行步骤]") - 1U) == 0) ||
        (strncmp(format, "[计划步骤]", sizeof("[计划步骤]") - 1U) == 0) ||
        (strncmp(format, "[计划执行]", sizeof("[计划执行]") - 1U) == 0) ||
        (strncmp(format, "[任务执行]", sizeof("[任务执行]") - 1U) == 0)) &&
       (strstr(format, "失败") == NULL) &&
       (strstr(format, "中止") == NULL) &&
       (strstr(format, "终止") == NULL) &&
       (strstr(format, "超时") == NULL) &&
       (strstr(format, "无AMC有效快照") == NULL)) {
        return;
    }
#endif

    /* Note 73: va_start必须与最后一个具名参数format配对。 */
    va_start(arguments, format);
    /* Note 74: vsnprintf限制写入长度，避免流程日志破坏任务栈。 */
    length = vsnprintf(line, sizeof(line), format, arguments);
    /* Note 75: 可变参数使用完毕后必须调用va_end。 */
    va_end(arguments);
    /* Note 76: 只有产生了非空文本才进入USB调试发送队列。 */
    if(length > 0) {
        /* Note 77: 当输出被截断时最多发送缓冲区中真实存在的255字节。 */
        uint16_t count = (uint16_t)(((uint32_t)length < sizeof(line)) ?
                         (uint32_t)length : (sizeof(line) - 1U));
        /* Note 78: 日志发送失败不改变继电器硬件流程，避免调试口成为控制依赖。 */
        (void)usb_debug_write((const uint8_t *)line, count);
    }
}

/** @brief 判断当前结果是否属于六项比较器时间指标。 */
static uint8_t app_relay_test_is_timing_metric(uint8_t item_bit)
{
    return (uint8_t)((item_bit >= APP_RELAY_METRIC_PICKUP_TIME) &&
                     (item_bit <= APP_RELAY_METRIC_RELEASE_BOUNCE));
}

/** @brief 返回有符号值的符号文本：负数返回"-"，非负返回空串，供串口格式化。 */
static const char *app_relay_test_sign_text(int32_t value)
{
    return (value < 0) ? "-" : "";
}

/** @brief 返回有符号32位绝对值；经64位中转避免INT32_MIN直接取负溢出。 */
static uint32_t app_relay_test_abs_value(int32_t value)
{
    return (value < 0) ? (uint32_t)(-(int64_t)value) : (uint32_t)value;
}

#if (APP_RELAY_TEST_TIMING_DEBUG_LOG_ENABLE != 0U)
/** @brief 将已有uV/uA定点值格式化为mV/mA数值文本，保留三位小数。 */
static void app_relay_test_format_milli_unit(char *text, size_t capacity, int32_t value)
{
    uint32_t magnitude = app_relay_test_abs_value(value);
    (void)snprintf(text, capacity, "%s%lu.%03lu",
                   app_relay_test_sign_text(value),
                   (unsigned long)(magnitude / 1000U),
                   (unsigned long)(magnitude % 1000U));
}
#endif

#if (APP_RELAY_TEST_ADS_FRAME_LOG_ENABLE != 0U)
/**
 * @brief 输出接触电阻测量瞬间ADS1278整帧16通道采样电压。
 *
 * 快照与接触电阻计算使用同一帧，指标异常时可直接把结果对齐到原始
 * 通道电压。16通道拆成CH01~CH08、CH09~CH16两行输出，避免超出流程
 * 日志的256字节缓冲；电压格式与[接触电阻]行一致，为带符号mV三位小数。
 *
 * @param frame 参与本次接触电阻计算的完整采样帧，不允许为NULL。
 * @param phase_text 阶段文本："NC"或"NO"。
 * @param cycle 当前试验轮次。
 */
static void app_relay_test_log_ads_frame(const bsp_ads1278_frame_t *frame,
                                         const char *phase_text,
                                         uint16_t cycle)
{
    char line[240];
    uint32_t half;

    for(half = 0U; half < 2U; half++) {
        uint32_t first = half * 8U;
        uint32_t channel = first;
        int offset = snprintf(line, sizeof(line),
                              "[ADS采样][%s][第%u轮] 帧=%lu CH%02lu~CH%02lu:",
                              phase_text,
                              (unsigned int)cycle,
                              (unsigned long)frame->sequence,
                              (unsigned long)(first + 1U),
                              (unsigned long)(first + 8U));
        while((offset > 0) && ((uint32_t)offset < sizeof(line)) &&
              (channel < (first + 8U))) {
            int32_t voltage_uv = bsp_ads1278_code_to_uv(
                frame->channel[channel]);
            uint32_t absolute_uv = app_relay_test_abs_value(voltage_uv);
            int append_length = snprintf(
                &line[offset], sizeof(line) - (uint32_t)offset,
                " CH%02lu=%s%lu.%03lumV",
                (unsigned long)(channel + 1U),
                app_relay_test_sign_text(voltage_uv),
                (unsigned long)(absolute_uv / 1000U),
                (unsigned long)(absolute_uv % 1000U));
            if((append_length <= 0) ||
               ((uint32_t)append_length >=
                (sizeof(line) - (uint32_t)offset))) {
                break;
            }
            offset += append_length;
            channel++;
        }
        app_relay_test_log("%s\r\n", line);
    }
}
#endif

/** @brief 返回指标中文名称，供当前串口接收器显示。 */
static const char *app_relay_test_metric_name(uint8_t item_bit)
{
    /* Note 79: 数组下标与协议itemBit保持一致，禁止在中间插入新指标。 */
    static const char *names[12] = {
        /* Note 80: bit0~bit4依次对应线圈功率、阻抗及三项步进电压。 */
        "线圈功率", "线圈阻抗", "吸合电压", "保持电压", "释放电压",
        /* Note 81: bit5~bit11依次对应接触电阻和六项动作时间。 */
        "接触电阻", "吸合时间", "释放时间", "吸合回跳时间", "吸合断开时间",
        "释放断开时间", "释放回跳时间"
    };
    /* Note 82: 非法位号返回固定文本，避免越界访问名称数组。 */
    return (item_bit < 12U) ? names[item_bit] : "未知指标";
}

/**
 * @brief 返回指标定点值对应的物理单位文本。
 * @param unit app_relay_test_unit_t定义的单位编号。
 * @return 固定生命周期的只读单位字符串；非法编号返回"未知单位"。
 */
static const char *app_relay_test_unit_name(uint8_t unit)
{
    /* Note 83: 单位编号与BACP METRIC_RESULT.unit保持一致，串口不得另设换算规则。 */
    static const char *names[5] = {"uV", "uA", "mOhm", "mW", "us"};

    /* 协议单位从1开始，先检查范围再转换为数组下标，防止越界。 */
    return ((unit >= APP_RELAY_UNIT_UV) && (unit <= APP_RELAY_UNIT_US)) ?
           names[unit - APP_RELAY_UNIT_UV] : "未知单位";
}

/**
 * @brief 返回计划动作码对应的中文名称。
 * @param action bus_relay_plan_action_t定义的动作码。
 * @return 固定生命周期的只读名称；未知动作返回"未知动作"。
 */
static const char *app_relay_test_action_name(uint8_t action)
{
    /* Note 84: 名称只用于串口诊断，实际执行仍严格依据冻结的数值动作码。 */
    switch(action) {
    case BUS_RELAY_ACTION_SAFE_CHECK: return "安全检查";
    case BUS_RELAY_ACTION_SET_POWER: return "确认程控电源";
    case BUS_RELAY_ACTION_ARM_ACQUISITION: return "准备采集";
    case BUS_RELAY_ACTION_SET_K0: return "设置K0";
    case BUS_RELAY_ACTION_SET_NMOS: return "设置NMOS";
    case BUS_RELAY_ACTION_MEASURE_METRICS: return "循环测量指标";
    case BUS_RELAY_ACTION_LOOP_STEP_VOLTAGE: return "步进升压/降压";
    case BUS_RELAY_ACTION_CAPTURE_PICKUP_VOLTAGE: return "捕获吸合电压";
    case BUS_RELAY_ACTION_CAPTURE_RELEASE_VOLTAGE: return "捕获释放电压";
    case BUS_RELAY_ACTION_CALCULATE_HOLD_VOLTAGE: return "确认保持电压";
    case BUS_RELAY_ACTION_MEASURE_PICKUP: return "额定电压综合测量";
    case BUS_RELAY_ACTION_MEASURE_RELEASE: return "释放阶段测量";
    case BUS_RELAY_ACTION_SAFE_FINISH: return "安全收尾";
    default: return "未知动作";
    }
}

/** @brief 默认结果接收器：仅负责串口格式化，不参与任何指标计算。 */
static void app_relay_test_serial_result_handler(
    const app_relay_test_result_t *result,
    void *user_context)
{
    char value_text[32];
    char fault_text[32] = "";
    const char *unit_text = app_relay_test_unit_name(result->unit);
    const char *source_text = "";

    /* Note 84: 当前默认接收器不使用调用方上下文，显式转换用于消除告警。 */
    (void)user_context;
    /*
     * 以下指标已由测量现场合并输出（完整名称、数值、单位及异常），
     * 这里禁止再逐条镜像刷屏：
     * - 六项时间指标：按4组明细和整机最大值组合输出；
     * - 线圈功率/阻抗：合并到[线圈指标]行；
     * - 接触电阻：合并到[接触电阻]行。
     */
    if((app_relay_test_is_timing_metric(result->item_bit) != 0U) ||
       (result->item_bit == APP_RELAY_METRIC_COIL_POWER) ||
       (result->item_bit == APP_RELAY_METRIC_COIL_RESISTANCE) ||
       (result->item_bit == APP_RELAY_METRIC_CONTACT_RESISTANCE)) {
        return;
    }
    /* Note 240: 日志电压用V显示并保留uV精度；协议值不变，无效值显示--。 */
    if(result->unit == APP_RELAY_UNIT_UV) {
        uint32_t magnitude_uv = app_relay_test_abs_value(result->value);
        unit_text = "V";
        (void)snprintf(value_text, sizeof(value_text), "%s%lu.%06lu",
                       app_relay_test_sign_text(result->value),
                       (unsigned long)(magnitude_uv / 1000000U),
                       (unsigned long)(magnitude_uv % 1000000U));
    } else {
        (void)snprintf(value_text, sizeof(value_text), "%ld", (long)result->value);
    }
    if(result->valid == 0U) {
        (void)snprintf(value_text, sizeof(value_text), "--");
    }
    if(result->fault_flags != 0U) {
        (void)snprintf(fault_text, sizeof(fault_text), " 故障=0x%lX",
                       (unsigned long)result->fault_flags);
    }
    if(result->item_bit == APP_RELAY_METRIC_PICKUP_VOLTAGE) {
        source_text = " 来源=四组触点全NO稳态确认点AMC131M02 CH1";
    } else if(result->item_bit == APP_RELAY_METRIC_RELEASE_VOLTAGE) {
        source_text = " 来源=PH13下降沿瞬间AMC131M02 CH1";
    } else if(result->item_bit == APP_RELAY_METRIC_HOLD_VOLTAGE) {
        source_text = " 来源=吸合~释放电压区间直接取值";
    }
    app_relay_test_log("[指标][任务%lu][第%u轮] %s=%s%s%s%s\r\n",
                       (unsigned long)result->task_id,
                       (unsigned int)result->cycle_index,
                       app_relay_test_metric_name(result->item_bit),
                       value_text, unit_text, source_text, fault_text);
}

/** @brief 统一发布单项指标；试验算法不直接依赖串口或BACP。 */
static void app_relay_test_publish_result(const app_relay_test_request_t *request,
                                          uint16_t cycle,
                                          uint8_t item_bit,
                                          uint8_t channel,
                                          uint8_t unit,
                                          uint8_t valid,
                                          int32_t value,
                                          uint32_t fault_flags)
{
    /* Note 88: 结果对象放在当前任务栈中，回调必须在返回前完成读取或复制。 */
    app_relay_test_result_t result;

    /* Note 88: task_id把异步结果关联回Qt发起的同一任务。 */
    result.task_id = request->task_id;
    /* Note 89: cycle_index在额定试验固定为1，在老化试验中逐轮递增。 */
    result.cycle_index = cycle;
    /* Note 90: mode说明结果来自步进、额定或老化流程。 */
    result.mode = request->mode;
    /* Note 91: item_bit使用协议约定的指标位号。 */
    result.item_bit = item_bit;
    /* Note 92: channel为0xFF时表示线圈或整机指标，否则表示ADS1278通道。 */
    result.channel = channel;
    /* Note 93: unit与value共同确定物理量，禁止使用隐含小数位。 */
    result.unit = unit;
    /* Note 94: valid为0时value仅作诊断，不能参与合格判定。 */
    result.valid = valid;
    /* MCU只负责计算物理量；合格判定由Qt使用数据库规则完成。 */
    result.judgment = BUS_RELAY_METRIC_RESULT_UNKNOWN;
    /* Note 95: value采用整数物理单位，避免嵌入式浮点格式化依赖。 */
    result.value = value;
    /* Note 96: fault_flags说明无效或异常的具体原因。 */
    result.fault_flags = fault_flags;
    /*
     * Note 98: 串口是固定的本机诊断出口，始终打印本次实际计算结果。
     * 网络层注册BACP回调后只增加远端上报，不能再覆盖串口输出；这样一次计算
     * 同时服务实板串口观察和Qt逐轮入库，且不会在网络回调中重复计算指标。
     */
    app_relay_test_serial_result_handler(&result, NULL);
    /* 注册回调若正好是默认串口处理器则不再调用，避免初始化阶段重复打印。 */
    if((s_result_handler != NULL) &&
       (s_result_handler != app_relay_test_serial_result_handler)) {
        s_result_handler(&result, s_result_context);
    }
}

/** @brief 统一发布试验状态事件；未注册回调时静默。 */
static void app_relay_test_emit_state(const app_relay_test_request_t *request,
                                      uint8_t state,
                                      uint8_t step_order,
                                      uint16_t cycle_index,
                                      uint16_t progress_permille)
{
    taskENTER_CRITICAL();
    s_status.task_id = request->task_id;
    s_status.mode = request->mode;
    s_status.state = state;
    s_status.step_order = step_order;
    s_status.cycle_index = cycle_index;
    s_status.progress_permille = progress_permille;
    taskEXIT_CRITICAL();
    if(s_state_handler != NULL) {
        s_state_handler(request->task_id, request->mode, state, step_order,
                        cycle_index, progress_permille, s_state_context);
    }
}

/** @brief 上报故障事件；回调为空时仍保留安全停机行为。 */
static void app_relay_test_emit_fault(const app_relay_test_request_t *request,
                                      uint16_t fault_code,
                                      uint32_t detail,
                                      uint16_t cycle_index,
                                      uint8_t severity)
{
    if(s_fault_handler != NULL) {
        s_fault_handler(request->task_id, fault_code, s_status.state,
                        s_status.step_order, detail, cycle_index, severity,
                        s_fault_context);
    }
}

/** @brief 可被STOP_TEST或断线通知提前打断的任务等待。 */
static uint8_t app_relay_test_wait_interruptible(uint32_t delay_ms)
{
    uint32_t notified = 0U;
    if(s_stop_requested != 0U) {
        return 0U;
    }
    if(xTaskNotifyWait(0U, APP_RELAY_NOTIFY_STOP, &notified,
                       pdMS_TO_TICKS(delay_ms)) == pdTRUE) {
        if((notified & APP_RELAY_NOTIFY_STOP) != 0U) {
            return 0U;
        }
    }
    return (s_stop_requested == 0U) ? 1U : 0U;
}

/** @brief 读取PH13线圈比较器当前电平：非0为高，0为低。 */
static uint8_t app_relay_test_ph13_high(void)
{
    return (uint8_t)((bsp_edge_capture_read_state()
                      & BSP_EDGE_CAPTURE_COIL_CMP_BIT) != 0U);
}

/**
 * @brief 取判沿瞬间的AMC131M02 CH1最新快照并重建窗口。
 *
 * 直接读最新快照（约滞后1个采样周期，含沿前最近样本）；取值后重建
 * AMC窗口，保证下一次判沿不混入旧电压点样本。
 * @param out_uv 输出窗口中值（uV），平稳扫描段使用。
 * @param out_min_uv 输出窗口最小值（uV）；释放瞬间线圈反峰会让AMC
 *                   单极性输入过量程、把样本读成约29V满量程伪值，
 *                   释放类取值必须用窗口最小值剔除该尖峰。
 * @param out_valid 输出取值是否有效。
 */
static void app_relay_test_take_ch1_snapshot(int32_t *out_uv,
                                             int32_t *out_min_uv,
                                             uint8_t *out_valid)
{
    app_coil_measurement_t measurement;

    if(app_coil_measure_get_latest(&measurement) != 0U) {
        if(out_uv != NULL) {
            *out_uv = measurement.coil_voltage_uv;
        }
        if(out_min_uv != NULL) {
            *out_min_uv = measurement.minimum_voltage_uv;
        }
        *out_valid = 1U;
        /* 诊断：窗口极差异常偏大说明混入坏样本，便于定位取值可疑的沿。 */
        app_relay_test_log(
            "[步进诊断] CH1中值=%lduV 窗口最小=%lduV 窗口范围[%ld,%ld]uV\r\n",
            (long)measurement.coil_voltage_uv,
            (long)measurement.minimum_voltage_uv,
            (long)measurement.minimum_voltage_uv,
            (long)measurement.maximum_voltage_uv);
    }
    /* 重建窗口：丢弃本沿之前的样本，下一次判沿不混入旧电压点。 */
    app_coil_measure_restart_window();
}

/**
 * @brief 记录一次触点稳态沿对应的AMC131M02 CH1线圈电压。
 *
 * 吸合判据=四组全部"NC断开+NO闭合"稳态；PH13线圈施密特阈值折算
 * 线圈侧约23.8V/17.9V，与继电器实际吸合点（15~17V）不匹配，仅作
 * 日志参考，不参与吸合判据。取值用窗口中值（平稳扫描段无尖峰）。
 *
 * @param group_mask 确认时刻达到目标稳态的组位图，仅用于日志。
 * @param out_uv 输出取到的线圈电压（uV）。
 * @param out_valid 输出取值是否有效。
 */
static void app_relay_test_record_contact_edge(uint8_t group_mask,
                                               int32_t *out_uv,
                                               uint8_t *out_valid)
{
    app_relay_test_take_ch1_snapshot(out_uv, NULL, out_valid);
    app_relay_test_log(
        "[步进试验][吸合] 四组稳态掩码=0x%X PH13参考=%s AMC131M02 CH1=%lduV valid=%u\r\n",
        (unsigned int)group_mask,
        (app_relay_test_ph13_high() != 0U) ? "高" : "低",
        (long)*out_uv,
        (unsigned int)*out_valid);
}

/**
 * @brief 记录PH13下降沿（线圈释放）瞬间的线圈电压。
 *
 * 释放瞬间衔铁运动使线圈产生负向反峰，AMC单极性输入过量程会把样本
 * 读成约29V满量程伪值；因此释放取值使用窗口最小值剔除尖峰。
 * @param out_uv 输出取到的线圈电压（uV，窗口最小值）。
 * @param out_valid 输出取值是否有效。
 */
static void app_relay_test_record_ph13_release(int32_t *out_uv,
                                               uint8_t *out_valid)
{
    app_relay_test_take_ch1_snapshot(NULL, out_uv, out_valid);
    app_relay_test_log(
        "[步进试验][释放] PH13下降沿（窗口最小值剔尖峰） AMC131M02 CH1=%lduV valid=%u\r\n",
        (long)*out_uv,
        (unsigned int)*out_valid);
}

/** @brief 统一发布试验完成事件；未注册回调时静默。 */
static void app_relay_test_emit_finished(const app_relay_test_request_t *request,
                                         uint8_t result,
                                         uint8_t final_state,
                                         uint16_t completed_cycles,
                                         uint16_t pass_metric_mask,
                                         uint16_t fail_metric_mask,
                                         uint16_t fault_code)
{
    if(s_finished_handler != NULL) {
        s_finished_handler(request->task_id, result, final_state,
                           completed_cycles, pass_metric_mask,
                           fail_metric_mask, fault_code, s_finished_context);
    }
}

/** @brief 最长等待10秒，取得AMC131M02产生的第一份有效线圈物理量。 */
static uint8_t app_relay_test_wait_coil_measurement(
    app_coil_measurement_t *measurement)
{
    /* Note 98: 100次重试配合100ms延时，最长等待约10秒。 */
    uint32_t retry;
    /* Note 99: 每轮只读取驱动保存的最新有效测量快照。 */
    for(retry = 0U; retry < 100U; retry++) {
        /* Note 100: 返回非零表示AMC131M02已有一帧可用物理量。 */
        if(app_coil_measure_get_latest(measurement) != 0U) {
            /* Note 101: 获得有效数据后立即结束等待。 */
            return 1U;
        }
        /* Note 102: 等待可被停止或断线通知打断，避免安全出口被固定延时阻塞。 */
        if(app_relay_test_wait_interruptible(100U) == 0U) {
            return 0U;
        }
    }
    /* Note 103: 超过等待上限后由上层执行安全关断。 */
    return 0U;
}

/** @brief 返回指定组某个固定比较器事件的逻辑位。 */
static uint32_t app_relay_test_signal_mask(uint32_t group,
                                           uint8_t signal_offset)
{
    return (1UL << (group * 4U + signal_offset));
}

/**
 * @brief 从16路触点比较器位图提取完整处于NC或NO闭合稳态的触点组。
 *
 * Note 32: 比较器为同相输出，稳态只有两种——L/H双低=触点闭合(0b00)、
 * L/H双高=触点断开(0b11)；混合态仅出现在触点电压穿越两阈值之间的
 * 过渡瞬间，不作为稳态判据。
 * @param state_mask 16路比较器当前电平位图。
 * @param select_no 非0取"NC断开+NO闭合"（吸合态）组，0取"NC闭合+NO断开"。
 * @return 达到目标稳态的组位图，bit0..3对应G1..G4。
 */
static uint8_t app_relay_test_closed_group_mask(uint32_t state_mask,
                                                uint8_t select_no)
{
    uint32_t group;
    uint8_t group_mask = 0U;

    for(group = 0U; group < APP_RELAY_TEST_CONTACT_GROUP_COUNT; group++) {
        uint32_t nc_l = app_relay_test_signal_mask(group, 0U);
        uint32_t nc_h = app_relay_test_signal_mask(group, 1U);
        uint32_t no_l = app_relay_test_signal_mask(group, 2U);
        uint32_t no_h = app_relay_test_signal_mask(group, 3U);
        uint8_t nc_closed = (uint8_t)(((state_mask & nc_l) == 0U) &&
                                      ((state_mask & nc_h) == 0U));
        uint8_t nc_open = (uint8_t)(((state_mask & nc_l) != 0U) &&
                                    ((state_mask & nc_h) != 0U));
        uint8_t no_closed = (uint8_t)(((state_mask & no_l) == 0U) &&
                                      ((state_mask & no_h) == 0U));
        uint8_t no_open = (uint8_t)(((state_mask & no_l) != 0U) &&
                                    ((state_mask & no_h) != 0U));
        uint8_t target_reached = (select_no != 0U)
                                     ? (uint8_t)(nc_open && no_closed)
                                     : (uint8_t)(nc_closed && no_open);

        if(target_reached != 0U) {
            group_mask |= (uint8_t)(1U << group);
        }
    }
    return group_mask;
}

/**
 * @brief 停止捕获并按4组NC/NO状态机计算本阶段时间。
 * @param timing 本窗口计算结果和启动时保存的初态、命令时间。
 * @param is_pickup 非0表示吸合阶段；0表示释放阶段。
 *
 * Note A: 正式时间零点始终是T_CMD_ON/T_CMD_OFF，即NMOS GPIO命令时刻。
 *         PH13线圈比较器边沿只用于诊断线圈建压/退磁延迟，不改变指标零点。
 * Note B: 按实板窗口末态使用固定单路边沿：
 *         H上升沿=确认OPEN，L下降沿=确认CLOSE。
 *         回跳终点只在目标H上升沿后再次出现目标L下降沿时推进。
 */
static void app_relay_test_collect_capture(
    app_relay_test_timing_window_t *timing,
    uint8_t is_pickup)
{
    bsp_edge_capture_event_t event;
    uint32_t zero_base_us;
    uint32_t group;
    uint16_t event_index;
    uint16_t sorted_event_count = 0U;
    /* Note C: 在同一短临界区冻结时间和Timer，禁止结束边界后再插入事件。 */
    taskENTER_CRITICAL();
    timing->end_us = bsp_edge_capture_timestamp_us();
    bsp_edge_capture_stop();
    timing->final_state_mask = bsp_edge_capture_read_state();
    taskEXIT_CRITICAL();
    timing->overflow_count = bsp_edge_capture_overflow_count();

    for(group = 0U; group < APP_RELAY_TEST_CONTACT_GROUP_COUNT; group++) {
        if(timing->overflow_count != 0U) {
            timing->group[group].fault_flags |= APP_RELAY_TEST_FAULT_EDGE_OVERFLOW;
        }
    }

    while((sorted_event_count < BSP_EDGE_CAPTURE_EVENT_BUFFER_SIZE) &&
          (bsp_edge_capture_pop(&event) == BSP_EDGE_CAPTURE_OK)) {
        s_timing_events[sorted_event_count] = event;
        sorted_event_count++;
    }
    /* 溢出时区分容量不足(环形满)与中断负载不足(过捕获)，指导后续扩容或消抖。 */
    if(timing->overflow_count != 0U) {
        app_relay_test_log(
            "[边沿诊断] 本窗溢出=%lu（环形满=%lu 过捕获=%lu）事件=%u/%u\r\n",
            (unsigned long)timing->overflow_count,
            (unsigned long)bsp_edge_capture_ring_full_count(),
            (unsigned long)bsp_edge_capture_overcapture_count(),
            (unsigned int)sorted_event_count,
            (unsigned int)BSP_EDGE_CAPTURE_EVENT_BUFFER_SIZE);
    }
    /*
     * Note D: 不按ISR入队先后计算。不同Timer的IRQ服务顺序可能与真实边沿
     * 顺序不同，使用CCR原始0.5us计数做稳定插入排序后再运行触点状态机。
     */
    for(event_index = 1U; event_index < sorted_event_count; event_index++) {
        bsp_edge_capture_event_t ordered_event = s_timing_events[event_index];
        uint16_t insert_index = event_index;

        while((insert_index > 0U) &&
              (s_timing_events[insert_index - 1U].timestamp_count >
               ordered_event.timestamp_count)) {
            s_timing_events[insert_index] = s_timing_events[insert_index - 1U];
            insert_index--;
        }
        s_timing_events[insert_index] = ordered_event;
    }

    for(event_index = 0U; event_index < sorted_event_count; event_index++) {
        event = s_timing_events[event_index];
        if(event.timestamp_us < timing->command_us) {
            continue;
        }
        for(group = 0U; group < APP_RELAY_TEST_CONTACT_GROUP_COUNT; group++) {
            uint32_t source_open_mask = app_relay_test_signal_mask(
                group, (is_pickup != 0U) ? 1U : 3U);
            uint32_t target_close_mask = app_relay_test_signal_mask(
                group, (is_pickup != 0U) ? 2U : 0U);
            uint32_t target_open_mask = app_relay_test_signal_mask(
                group, (is_pickup != 0U) ? 3U : 1U);
            app_relay_test_group_timing_t *group_timing = &timing->group[group];

            if(((event.rising_mask & source_open_mask) != 0U) &&
               (group_timing->first_source_open_us == 0U)) {
                /* 源触点H比较器上升沿即确认OPEN。 */
                group_timing->first_source_open_us = event.timestamp_us;
            }

            if((event.falling_mask & target_close_mask) != 0U) {
                if(group_timing->first_target_us == 0U) {
                    group_timing->first_target_us = event.timestamp_us;
                    group_timing->final_target_us = event.timestamp_us;
                } else if(group_timing->target_rebound_pending != 0U) {
                    /* 只有确认OPEN后的再次CLOSE才构成一次完整深回跳。 */
                    group_timing->final_target_us = event.timestamp_us;
                }
                group_timing->target_rebound_pending = 0U;
            }
            if(((event.rising_mask & target_open_mask) != 0U) &&
               (group_timing->first_target_us != 0U)) {
                group_timing->target_rebound_pending = 1U;
            }
        }
    }

    /* Note A: 按已确认方案，正式时间指标固定以NMOS命令时刻为零点。 */
    zero_base_us = timing->command_us;

    for(group = 0U; group < APP_RELAY_TEST_CONTACT_GROUP_COUNT; group++) {
        app_relay_test_group_timing_t *group_timing = &timing->group[group];
        uint32_t target_close_mask = app_relay_test_signal_mask(
            group, (is_pickup != 0U) ? 2U : 0U);

        if((group_timing->first_source_open_us != 0U) &&
           (group_timing->first_source_open_us >= zero_base_us)) {
            /* 断开时间 = 源触点首次确认断开时刻 - 时间零点。 */
            group_timing->break_us =
                group_timing->first_source_open_us - zero_base_us;
            group_timing->break_valid = 1U;
        }

        if((group_timing->final_target_us != 0U) &&
           (group_timing->target_rebound_pending == 0U) &&
           ((timing->final_state_mask & target_close_mask) == 0U) &&
           ((timing->end_us - group_timing->final_target_us) >=
            APP_RELAY_TEST_CONTACT_STABLE_US)) {
            /* 动作时间截止到目标触点首次闭合，不包含后续触点回跳。 */
            group_timing->action_us =
                group_timing->first_target_us - zero_base_us;
            group_timing->bounce_us =
                group_timing->final_target_us - group_timing->first_target_us;
            group_timing->action_valid = 1U;
            group_timing->bounce_valid = 1U;
        } else {
            group_timing->fault_flags |= APP_RELAY_TEST_FAULT_CONTACT_NOT_STABLE;
        }

        if((group_timing->break_valid != 0U) &&
           (group_timing->first_target_us != 0U) &&
           (group_timing->first_target_us <
            group_timing->first_source_open_us)) {
            group_timing->fault_flags |= APP_RELAY_TEST_FAULT_CONTACT_SEQUENCE;
        }

        /* FIFO溢出或先合后断时事件序列不可信，整组时间不得参与判定。 */
        if((group_timing->fault_flags &
             (APP_RELAY_TEST_FAULT_EDGE_OVERFLOW |
              APP_RELAY_TEST_FAULT_CONTACT_SEQUENCE)) != 0U) {
            group_timing->break_valid = 0U;
            group_timing->action_valid = 0U;
            group_timing->bounce_valid = 0U;
        }
    }
}

/** @brief 串口专用毫秒格式化；有效零值为0.000，无效值为--。 */
static void app_relay_test_format_time_ms(char *text, size_t capacity,
                                          uint32_t value_us, uint8_t valid)
{
    if(valid == 0U) {
        (void)snprintf(text, capacity, "--");
    } else {
        (void)snprintf(text, capacity, "%lu.%03lu",
                       (unsigned long)(value_us / 1000U),
                       (unsigned long)(value_us % 1000U));
    }
}

/** @brief 输出一行时间结果；group从1开始，0表示四组最大值汇总。 */
static void app_relay_test_log_timing(uint16_t cycle, uint8_t is_pickup,
                                     uint32_t group,
                                     uint32_t break_us, uint32_t action_us,
                                     uint32_t bounce_us, uint8_t break_valid,
                                     uint8_t action_valid, uint8_t bounce_valid,
                                     uint32_t faults)
{
    char break_text[16];
    char action_text[16];
    char bounce_text[16];
    char group_text[24];
    char fault_text[32] = "";

    app_relay_test_format_time_ms(break_text, sizeof(break_text), break_us, break_valid);
    app_relay_test_format_time_ms(action_text, sizeof(action_text), action_us, action_valid);
    app_relay_test_format_time_ms(bounce_text, sizeof(bounce_text), bounce_us, bounce_valid);
    if(group == 0U) {
        (void)snprintf(group_text, sizeof(group_text), "四组最大值");
    } else {
        (void)snprintf(group_text, sizeof(group_text), "第%lu组", (unsigned long)group);
    }
    if(faults != 0U) {
        (void)snprintf(fault_text, sizeof(fault_text), " 故障=0x%lX",
                       (unsigned long)faults);
    }
    /* Note 239: 仅日志换算为ms；计算值、有效位和BACP上报仍保持原来的us。 */
    app_relay_test_log(
        "[%s][第%u轮][%s] %s断开时间=%sms %s时间=%sms %s回跳时间=%sms%s\r\n",
        (group == 0U) ? "时间汇总" : "时间指标",
        (unsigned int)cycle, group_text,
        (is_pickup != 0U) ? "吸合" : "释放", break_text,
        (is_pickup != 0U) ? "吸合" : "释放", action_text,
        (is_pickup != 0U) ? "吸合" : "释放", bounce_text, fault_text);
}

/** @brief 发布4组原始时间和4组最大值组成的整机汇总时间。 */
static void app_relay_test_emit_timing(
    const app_relay_test_request_t *request,
    uint16_t cycle,
    const app_relay_test_timing_window_t *timing,
    uint8_t is_pickup,
    uint8_t capture_available)
{
    uint8_t break_bit = (is_pickup != 0U) ? APP_RELAY_METRIC_PICKUP_BREAK :
                                           APP_RELAY_METRIC_RELEASE_BREAK;
    uint8_t action_bit = (is_pickup != 0U) ? APP_RELAY_METRIC_PICKUP_TIME :
                                            APP_RELAY_METRIC_RELEASE_TIME;
    uint8_t bounce_bit = (is_pickup != 0U) ? APP_RELAY_METRIC_PICKUP_BOUNCE :
                                            APP_RELAY_METRIC_RELEASE_BOUNCE;
    uint32_t break_max_us = 0U;
    uint32_t action_max_us = 0U;
    uint32_t bounce_max_us = 0U;
    uint32_t aggregate_faults = 0U;
    uint8_t all_break_valid = capture_available;
    uint8_t all_action_valid = capture_available;
    uint8_t all_bounce_valid = capture_available;
    uint32_t group;

    for(group = 0U; group < APP_RELAY_TEST_CONTACT_GROUP_COUNT; group++) {
        const app_relay_test_group_timing_t *group_timing = &timing->group[group];
        uint8_t channel = APP_RELAY_RESULT_CHANNEL_CONTACT_GROUP(group);
        uint32_t faults = group_timing->fault_flags;

        if(capture_available == 0U) {
            faults |= APP_RELAY_TEST_FAULT_CAPTURE_UNAVAILABLE;
        }

        /* 无捕获或无效指标只显示--，不输出可能残留的诊断中间值。 */
        app_relay_test_log_timing(cycle, is_pickup, group + 1U,
            group_timing->break_us, group_timing->action_us, group_timing->bounce_us,
            (uint8_t)(capture_available && group_timing->break_valid),
            (uint8_t)(capture_available && group_timing->action_valid),
            (uint8_t)(capture_available && group_timing->bounce_valid), faults);

        /* 结构化发布断开时间，供当前串口接收器或后续BACP接收器使用。 */
        app_relay_test_publish_result(request, cycle, break_bit, channel,
            APP_RELAY_UNIT_US, group_timing->break_valid,
            (int32_t)group_timing->break_us, faults);
        app_relay_test_publish_result(request, cycle, action_bit, channel,
            APP_RELAY_UNIT_US, group_timing->action_valid,
            (int32_t)group_timing->action_us, faults);
        app_relay_test_publish_result(request, cycle, bounce_bit, channel,
            APP_RELAY_UNIT_US, group_timing->bounce_valid,
            (int32_t)group_timing->bounce_us, faults);

        if(group_timing->break_valid == 0U) all_break_valid = 0U;
        if(group_timing->action_valid == 0U) all_action_valid = 0U;
        if(group_timing->bounce_valid == 0U) all_bounce_valid = 0U;
        /* 失效结果可能保留诊断中间值，禁止把它纳入整机最大值。 */
        if((group_timing->break_valid != 0U) &&
           (group_timing->break_us > break_max_us)) {
            break_max_us = group_timing->break_us;
        }
        /* 仅在目标触点已确认稳定后，首次闭合时间才可参与汇总。 */
        if((group_timing->action_valid != 0U) &&
           (group_timing->action_us > action_max_us)) {
            action_max_us = group_timing->action_us;
        }
        /* 回跳起止边沿完整且目标最终稳定时，回跳时间才可参与汇总。 */
        if((group_timing->bounce_valid != 0U) &&
           (group_timing->bounce_us > bounce_max_us)) {
            bounce_max_us = group_timing->bounce_us;
        }
        aggregate_faults |= faults;
    }

    app_relay_test_publish_result(request, cycle, break_bit,
        APP_RELAY_RESULT_CHANNEL_GLOBAL, APP_RELAY_UNIT_US,
        all_break_valid, (int32_t)break_max_us, aggregate_faults);
    app_relay_test_publish_result(request, cycle, action_bit,
        APP_RELAY_RESULT_CHANNEL_GLOBAL, APP_RELAY_UNIT_US,
        all_action_valid, (int32_t)action_max_us, aggregate_faults);
    app_relay_test_publish_result(request, cycle, bounce_bit,
        APP_RELAY_RESULT_CHANNEL_GLOBAL, APP_RELAY_UNIT_US,
        all_bounce_valid, (int32_t)bounce_max_us, aggregate_faults);

    /* 汇总有效性仍要求四组对应指标全部有效。 */
    app_relay_test_log_timing(cycle, is_pickup, 0U,
        break_max_us, action_max_us, bounce_max_us,
        all_break_valid, all_action_valid, all_bounce_valid, aggregate_faults);
}

/** @brief 把一轮线圈值加入老化趋势统计。 */
static void app_relay_test_update_statistics(
    app_relay_test_statistics_t *statistics,
    const app_coil_measurement_t *measurement)
{
    /* Note 126: 第一份有效样本同时初始化最小值和最大值。 */
    if(statistics->valid_count == 0U) {
        /* Note 127: 初始化线圈功率范围，单位mW。 */
        statistics->power_min_mw = statistics->power_max_mw = measurement->power_mw;
        /* Note 128: 初始化线圈阻抗范围，单位mΩ。 */
        statistics->resistance_min_milliohm = statistics->resistance_max_milliohm =
            measurement->resistance_milliohm;
    }
    /* Note 129: 当前功率更小时更新功率下界。 */
    if(measurement->power_mw < statistics->power_min_mw) {
        statistics->power_min_mw = measurement->power_mw;
    }
    /* Note 130: 当前功率更大时更新功率上界。 */
    if(measurement->power_mw > statistics->power_max_mw) {
        statistics->power_max_mw = measurement->power_mw;
    }
    /* Note 131: 当前阻抗更小时更新阻抗下界。 */
    if(measurement->resistance_milliohm < statistics->resistance_min_milliohm) {
        statistics->resistance_min_milliohm = measurement->resistance_milliohm;
    }
    /* Note 132: 当前阻抗更大时更新阻抗上界。 */
    if(measurement->resistance_milliohm > statistics->resistance_max_milliohm) {
        statistics->resistance_max_milliohm = measurement->resistance_milliohm;
    }
    /* Note 133: 累加功率，任务结束时除以有效样本数得到平均值。 */
    statistics->power_sum_mw += measurement->power_mw;
    /* Note 134: 累加阻抗，任务结束时除以有效样本数得到平均值。 */
    statistics->resistance_sum_milliohm += measurement->resistance_milliohm;
    /* Note 135: 记录参与统计的有效线圈样本数量。 */
    statistics->valid_count++;
    /* Note 136: 单独统计包含故障位的测量轮次。 */
    if(measurement->fault_flags != 0U) {
        statistics->fault_count++;
    }
}

/**
 * @brief 根据恒流监测ADC电压计算该组实际测试电流。
 * @param monitor_voltage_uv ADS1278-2恒流监测通道差分电压，单位uV。
 * @return 实际电流绝对值，单位uA。
 *
 * 原理图关系：Vadc = I × 4.7Ω。使用64位整数完成换算：
 * I(uA) = |Vadc(uV)| × 1000000 / (4700mΩ × 1000/1000)。
 */
static uint32_t app_relay_test_current_from_monitor_uv(int32_t monitor_voltage_uv)
{
    /* Note 137: 先转成64位再取绝对值，避免INT32_MIN取反溢出。 */
    uint64_t voltage_magnitude_uv = (monitor_voltage_uv < 0) ?
        (uint64_t)(-(int64_t)monitor_voltage_uv) :
        (uint64_t)monitor_voltage_uv;
    /* Note 138: 分母包含4.7Ω采样电阻和以1000为基数的模拟增益。 */
    uint64_t denominator =
        (uint64_t)APP_RELAY_TEST_CURRENT_SHUNT_MILLIOHM *
        (uint64_t)APP_RELAY_TEST_CURRENT_MONITOR_GAIN_X1000;

    /* Note 139: 加半个分母实现整数四舍五入，返回单位为uA。 */
    return (uint32_t)((voltage_magnitude_uv * 1000000ULL +
                       (denominator / 2ULL)) / denominator);
}

/** @brief 对固定奇数个有符号采样值排序并返回中值。 */
static int32_t app_relay_test_median_code(int32_t *values, uint32_t count)
{
    uint32_t index;

    for(index = 1U; index < count; index++) {
        int32_t value = values[index];
        uint32_t position = index;

        while((position > 0U) && (values[position - 1U] > value)) {
            values[position] = values[position - 1U];
            position--;
        }
        values[position] = value;
    }
    return values[count / 2U];
}

/**
 * @brief 等待测量起点之后的连续新帧，并生成逐通道中值帧。
 * @param start_sequence 测量开始时缓冲区累计写入序号。
 * @param start_tick_ms 测量开始时FreeRTOS毫秒时间戳。
 * @param frame 输出的16通道中值帧。
 * @return 1表示取得足量新鲜帧，0表示停止、超时或缓冲异常。
 *
 * Note 143: ADS1278采样任务是驱动新帧接口的唯一消费者。业务任务仅从
 * app_adc_buffer读取，避免两个任务争抢bsp_ads1278_get_latest_frame()。
 */
static uint8_t app_relay_test_wait_contact_frame(uint32_t start_sequence,
                                                 uint32_t start_tick_ms,
                                                 bsp_ads1278_frame_t *frame)
{
    app_adc_buffer_snapshot_t snapshot;
    app_adc_buffer_sample_t samples[APP_RELAY_TEST_CONTACT_SAMPLE_COUNT];
    TickType_t begin_tick = xTaskGetTickCount();
    uint32_t channel;

    while((xTaskGetTickCount() - begin_tick) <
          pdMS_TO_TICKS(APP_RELAY_TEST_CONTACT_FRAME_TIMEOUT_MS)) {
        uint32_t current_sequence = app_adc_buffer_write_sequence();

        if((uint32_t)(current_sequence - start_sequence) >=
           APP_RELAY_TEST_CONTACT_SAMPLE_COUNT) {
            if((app_adc_buffer_snapshot_recent(
                    APP_RELAY_TEST_CONTACT_SAMPLE_COUNT, &snapshot) ==
                APP_ADC_BUFFER_OK) &&
               (snapshot.sample_count == APP_RELAY_TEST_CONTACT_SAMPLE_COUNT) &&
               ((uint32_t)(snapshot.write_sequence - start_sequence) >=
                APP_RELAY_TEST_CONTACT_SAMPLE_COUNT) &&
               (app_adc_buffer_snapshot_read(
                    &snapshot, 0U, samples,
                    APP_RELAY_TEST_CONTACT_SAMPLE_COUNT) == APP_ADC_BUFFER_OK) &&
               ((int32_t)(samples[0].tick_ms - start_tick_ms) >= 0)) {
                for(channel = 0U; channel < BSP_ADS1278_CHANNEL_COUNT; channel++) {
                    int32_t values[APP_RELAY_TEST_CONTACT_SAMPLE_COUNT];
                    uint32_t sample;

                    for(sample = 0U;
                        sample < APP_RELAY_TEST_CONTACT_SAMPLE_COUNT; sample++) {
                        values[sample] = samples[sample].frame.channel[channel];
                    }
                    frame->channel[channel] = app_relay_test_median_code(
                        values, APP_RELAY_TEST_CONTACT_SAMPLE_COUNT);
                }
                frame->sequence =
                    samples[APP_RELAY_TEST_CONTACT_SAMPLE_COUNT - 1U].frame.sequence;
                return 1U;
            }
        }

        if(app_relay_test_wait_interruptible(1U) == 0U) {
            return 0U;
        }
    }
    return 0U;
}

/**
 * @brief 同步读取4组当前闭合触点的压降和实际恒流，并发布接触电阻。
 * @param request 当前试验请求。
 * @param cycle 当前额定测试或老化轮次。
 * @param measure_no 0测量NC1~NC4，非0测量NO1~NO4。
 * @return 1表示取得新鲜帧并完成发布，0表示采样超时或流程被停止。
 *
 * 本函数只计算当前机械状态下应闭合的一侧。断开侧不能把开路电压换算成
 * 接触电阻。通道映射直接使用bsp_ads1278_channel_t，避免手写CH编号倒序。
 */
static uint8_t app_relay_test_measure_contact_set(
    const app_relay_test_request_t *request,
    uint16_t cycle,
    uint8_t measure_no)
{
    /* Note 140: NMOS断开测NC通道，NMOS闭合吸合后测NO通道。 */
    const bsp_ads1278_channel_t *contact_channels =
        (measure_no != 0U) ? s_contact_no_channels : s_contact_nc_channels;
    /* Note 141: 一帧同时包含8路触点压降和4路恒流监测值，保证同帧计算。 */
    bsp_ads1278_frame_t frame;
    /* Note 142: group范围0~3，对应继电器的4组转换触点。 */
    uint32_t group;
    uint32_t start_sequence = app_adc_buffer_write_sequence();
    uint32_t start_tick_ms = (uint32_t)(xTaskGetTickCount() *
                                       (TickType_t)portTICK_PERIOD_MS);

    /* Note 144: 只接受本测量步骤开始后进入共享缓冲的连续新鲜帧。 */
    if(app_relay_test_wait_contact_frame(start_sequence, start_tick_ms,
                                         &frame) == 0U) {
        /* Note 144: 逐组上报错误，使Qt能明确知道缺失的是哪些通道。 */
        for(group = 0U; group < 4U; group++) {
            app_relay_test_log(
                "[接触电阻][%s][第%u轮][第%lu组] 200ms内不足3个新鲜ADS1278帧 "
                "(起始写序号=%lu 当前=%lu) | "
                "接触电阻=--mOhm 故障=0x%lX\r\n",
                (measure_no != 0U) ? "NO" : "NC",
                (unsigned int)cycle,
                (unsigned long)(group + 1U),
                (unsigned long)start_sequence,
                (unsigned long)app_adc_buffer_write_sequence(),
                (unsigned long)APP_RELAY_TEST_FAULT_ADS1278);
            app_relay_test_publish_result(
                request, cycle, APP_RELAY_METRIC_CONTACT_RESISTANCE,
                (uint8_t)contact_channels[group], APP_RELAY_UNIT_MILLIOHM,
                0U, 0, APP_RELAY_TEST_FAULT_ADS1278);
        }
        /* Note 145: 无采样帧时不能继续进行除法换算。 */
        return 0U;
    }

#if (APP_RELAY_TEST_ADS_FRAME_LOG_ENABLE != 0U)
    /* 输出与本次计算同帧的16通道快照，便于把指标异常对齐到原始通道电压。 */
    app_relay_test_log_ads_frame(&frame,
                                 (measure_no != 0U) ? "NO" : "NC",
                                 cycle);
#endif

    /* Note 146: 依次处理4组触点，每组配对一个触点通道和一个恒流监测通道。 */
    for(group = 0U; group < 4U; group++) {
        /* Note 147: 取得当前机械状态下实际闭合触点的ADS1278通道。 */
        bsp_ads1278_channel_t contact_channel = contact_channels[group];
        /* Note 148: 取得同组恒流源4.7Ω采样电阻对应的ADS1278通道。 */
        bsp_ads1278_channel_t monitor_channel = s_current_monitor_channels[group];
        /* Note 149: 把24位补码转换为触点两端差分电压，单位uV。 */
        int32_t contact_adc_uv = bsp_ads1278_code_to_uv(
            frame.channel[(uint32_t)contact_channel]);
        /* Note 150: 把恒流监测码值转换为4.7Ω两端差分电压，单位uV。 */
        int32_t monitor_adc_uv = bsp_ads1278_code_to_uv(
            frame.channel[(uint32_t)monitor_channel]);
        /* Note 151: 根据监测电压反算本组实际测试电流，单位uA。 */
        uint32_t current_ua =
            app_relay_test_current_from_monitor_uv(monitor_adc_uv);
        /* Note 152: contact接收应用层统一计算出的压降、电流、电阻和标志。 */
        app_contact_measurement_t contact = {0};
        /* Note 153: status保存接触电阻计算函数的返回状态。 */
        app_contact_status_t status = APP_CONTACT_ERROR_CURRENT_ZERO;
        /* Note 154: fault_flags累积本组触点测量的故障原因。 */
        uint32_t fault_flags = 0U;
        /* Note 155: 默认结果无效，完整通过检查后才置1。 */
        uint8_t valid = 0U;
        /* Note 156: 对外发布单位为mΩ，初始值设为0。 */
        int32_t resistance_milliohm = 0;

        /* Note 157: 电流过小通常表示恒流源未接通，此时禁止计算接触电阻。 */
        /* 非零电流时先完成模拟前端反算，使无效结果也能打印实际触点压降。 */
        if(current_ua != 0U) {
            status = app_contact_calculate((uint32_t)contact_channel,
                                           contact_adc_uv,
                                           current_ua,
                                           &contact);
        }
        if(current_ua < APP_RELAY_TEST_MIN_CONTACT_CURRENT_UA) {
            /* Note 158: 记录实际测试电流不足故障。 */
            fault_flags |= APP_RELAY_TEST_FAULT_CONTACT_CURRENT;
        } else {
            /* Note 159: 使用R=U/I计算接触电阻，内部精度为uΩ。 */
            /* Note 160: 仅接受计算成功、无内部告警且电阻非负的结果。 */
            if((status == APP_CONTACT_OK) &&
               (contact.flags == APP_CONTACT_FLAG_NONE) &&
               (contact.resistance_uohm >= 0)) {
                /* Note 161: uΩ加500后除1000，四舍五入转换成mΩ。 */
                resistance_milliohm =
                    (contact.resistance_uohm + 500) / 1000;
                /* Note 162: 所有约束满足后标记该组结果有效。 */
                valid = 1U;
            } else {
                /* Note 163: 计算失败或结果异常时记录转换故障。 */
                fault_flags |= APP_RELAY_TEST_FAULT_CONTACT_CONVERSION;
            }
        }

#if (APP_RELAY_TEST_TIMING_DEBUG_LOG_ENABLE == 0U)
        /*
         * Note 165: 每组合并输出一行：触点通道采样电压、前端反算压降、
         * 恒流监测通道采样电压、实际测试电流、电阻结果与有效/故障位。
         * CH编号按原理图从1开始显示；原始24位码值不输出，避免日志过长。
         */
        app_relay_test_log(
            "[接触电阻][%s][第%u轮][第%lu组] "
            "CH%u采样=%s%lu.%03lumV 压降=%s%lu.%03lumV | "
            "CH%u恒流采样=%s%lu.%03lumV 电流=%lu.%03lumA | "
            "接触电阻=%ldmOhm 有效=%u 故障=0x%lX\r\n",
            (measure_no != 0U) ? "NO" : "NC",
            (unsigned int)cycle,
            (unsigned long)(group + 1U),
            (unsigned int)((uint32_t)contact_channel + 1U),
            app_relay_test_sign_text(contact_adc_uv),
            (unsigned long)(app_relay_test_abs_value(contact_adc_uv) / 1000U),
            (unsigned long)(app_relay_test_abs_value(contact_adc_uv) % 1000U),
            app_relay_test_sign_text(contact.contact_voltage_uv),
            (unsigned long)(app_relay_test_abs_value(
                contact.contact_voltage_uv) / 1000U),
            (unsigned long)(app_relay_test_abs_value(
                contact.contact_voltage_uv) % 1000U),
            (unsigned int)((uint32_t)monitor_channel + 1U),
            app_relay_test_sign_text(monitor_adc_uv),
            (unsigned long)(app_relay_test_abs_value(monitor_adc_uv) / 1000U),
            (unsigned long)(app_relay_test_abs_value(monitor_adc_uv) % 1000U),
            (unsigned long)(current_ua / 1000U),
            (unsigned long)(current_ua % 1000U),
            (long)resistance_milliohm,
            (unsigned int)valid,
            (unsigned long)fault_flags);
#else
        {
            char value_text[16] = "--";
            char fault_text[32] = "";
            char contact_voltage_text[16];
            char monitor_voltage_text[16];
            char drop_text[16] = "--";
            /* Note 273: 复用本次计算的同一组输入，不额外读取驱动或最新帧。 */
            app_relay_test_format_milli_unit(contact_voltage_text,
                                             sizeof(contact_voltage_text), contact_adc_uv);
            app_relay_test_format_milli_unit(monitor_voltage_text,
                                             sizeof(monitor_voltage_text), monitor_adc_uv);
            if(status == APP_CONTACT_OK) {
                app_relay_test_format_milli_unit(drop_text, sizeof(drop_text),
                                                 contact.contact_voltage_uv);
            }
            if(valid != 0U) {
                (void)snprintf(value_text, sizeof(value_text), "%ld",
                               (long)resistance_milliohm);
            }
            if(fault_flags != 0U) {
                (void)snprintf(fault_text, sizeof(fault_text), " 故障=0x%lX",
                               (unsigned long)fault_flags);
            }
            app_relay_test_log(
                "[接触电阻][%s][第%u轮][第%lu组] 接触电阻=%smOhm | "
                "ADS1278 CH%u=%smV 压降=%smV 恒流CH%u=%smV 电流=%lu.%03lumA%s\r\n",
                (measure_no != 0U) ? "NO" : "NC", (unsigned int)cycle,
                (unsigned long)(group + 1U), value_text,
                (unsigned int)((uint32_t)contact_channel + 1U), contact_voltage_text,
                drop_text, (unsigned int)((uint32_t)monitor_channel + 1U),
                monitor_voltage_text, (unsigned long)(current_ua / 1000U),
                (unsigned long)(current_ua % 1000U), fault_text);
        }
#endif

        /* Note 164: 每组触点独立发布，channel明确指出NC/NO实际ADS通道。 */
        app_relay_test_publish_result(
            request, cycle, APP_RELAY_METRIC_CONTACT_RESISTANCE,
            (uint8_t)contact_channel, APP_RELAY_UNIT_MILLIOHM,
            valid, resistance_milliohm, fault_flags);
    }
    return 1U;
}

/**
 * @brief 在同一微秒计数器时基内操作NMOS并保存命令时间。
 *
 * 短临界区保证读取2MHz同步计数器与GPIO写入之间不会被其他任务打断。
 * 命令时戳是正式时间指标的T_CMD_ON/T_CMD_OFF；该临界区只包含寄存器访问，不包含
 * 延时、日志或队列操作。
 */
static bsp_relay_control_status_t app_relay_test_set_nmos_timed(
    bsp_relay_output_t state,
    app_relay_test_timing_window_t *timing,
    uint8_t capture_active)
{
    bsp_relay_control_status_t status;
    uint32_t before_us;
    uint32_t after_us;

    if(capture_active == 0U) {
        return bsp_relay_control_set_nmos(state);
    }

    taskENTER_CRITICAL();
    before_us = bsp_edge_capture_timestamp_us();
    status = bsp_relay_control_set_nmos(state);
    after_us = bsp_edge_capture_timestamp_us();
    taskEXIT_CRITICAL();

    /*
     * Note T1: GPIO写入位于两次同源计数器读取之间。取包围区间中点作为
     * T_CMD，可消除固定使用写入前时间造成的正偏差，并把软件零点误差限制
     * 在该短临界区的一半以内；边沿时间仍完全来自硬件CCR锁存。
     */
    timing->command_us = before_us + ((after_us - before_us + 1U) / 2U);
    return status;
}

/** @brief 执行额定测试和老化共同使用的一次闭合/断开动作。 */
static uint8_t app_relay_test_run_cycle(const app_relay_test_request_t *request,
                                        uint16_t cycle,
                                        uint8_t capture_ready,
                                        app_relay_test_statistics_t *statistics)
{
    /* Note 165: measurement保存本轮额定电压下的线圈电压、电流、功率和阻抗。 */
    app_coil_measurement_t measurement;
    /* Note 166: pickup保存NMOS闭合后的4组独立触点时间。 */
    app_relay_test_timing_window_t pickup = {0};
    /* Note 167: release保存NMOS断开后的4组独立触点时间。 */
    app_relay_test_timing_window_t release = {0};
    uint8_t pickup_capture_active = 0U;
    uint8_t release_capture_active = 0U;
    uint8_t coil_metric_valid;
    uint32_t coil_fault_flags;
    uint32_t coil_current_magnitude;
    bsp_relay_control_status_t nmos_status;

    /* 每轮从确定的释放态开始，日志序号表示真实硬件动作和计算先后关系。 */
    app_relay_test_log(
                       "[执行步骤][任务%lu][第%u轮][01] 开始本轮测试，K0=%u NMOS=%u\r\n",
                       (unsigned long)request->task_id,
                       (unsigned int)cycle,
                       (unsigned int)bsp_relay_control_get_k0(),
                       (unsigned int)bsp_relay_control_get_nmos());
    app_relay_test_log(
        "\r\n========== [任务%lu][第%u轮] 开始 ==========\r\n",
        (unsigned long)request->task_id,
        (unsigned int)cycle);

    /* 每轮开始先确认NMOS断开，此状态下继电器的NC触点应处于闭合状态。 */
    nmos_status = bsp_relay_control_set_nmos(BSP_RELAY_OUTPUT_OPEN);
    if(nmos_status != BSP_RELAY_CONTROL_OK) {
        app_relay_test_log(
                           "[执行步骤][任务%lu][第%u轮][02] NMOS断开命令失败，返回=%d\r\n",
                           (unsigned long)request->task_id,
                           (unsigned int)cycle,
                           (int)nmos_status);
        /* Note 168: 无法确认线圈断电状态时终止本轮，避免误测NC。 */
        return 0U;
    }
    app_relay_test_log(
        "[执行步骤][任务%lu][第%u轮][02] NMOS已断开，PG9锁存=%u\r\n",
        (unsigned long)request->task_id,
        (unsigned int)cycle,
        (unsigned int)bsp_relay_control_get_nmos());
    /* Note 169: 在NMOS闭合之前采集一次4组NC接触电阻。 */
    app_relay_test_log(
        "[执行步骤][任务%lu][第%u轮][03] NMOS闭合前测量4组NC接触电阻\r\n",
        (unsigned long)request->task_id,
        (unsigned int)cycle);
    app_relay_test_log("[流程][第%u轮][1/6] NMOS闭合前测量4组NC接触电阻\r\n",
                       (unsigned int)cycle);
    if(app_relay_test_measure_contact_set(request, cycle, 0U) == 0U) {
        app_relay_test_log(
            "[流程][第%u轮] NC接触电阻等待新鲜ADS1278帧超时，终止本轮\r\n",
            (unsigned int)cycle);
        return 0U;
    }

    /* Note 170: 比较器可用时，在NMOS闭合之前开启吸合时间窗口。 */
    if(capture_ready != 0U) {
        if(bsp_edge_capture_start() == BSP_EDGE_CAPTURE_OK) {
            pickup.initial_state_mask = bsp_edge_capture_read_state();
            pickup_capture_active = 1U;
        }
    }
    app_relay_test_log(
        "[执行步骤][任务%lu][第%u轮][04] 吸合边沿捕获=%s，初态=0x%08X，准备闭合NMOS\r\n",
        (unsigned long)request->task_id,
        (unsigned int)cycle,
        (pickup_capture_active != 0U) ? "已启动" : "未启动",
        (unsigned int)pickup.initial_state_mask);
    /* Note 171: 闭合NMOS给线圈上电，继电器应从NC切换到NO。 */
    nmos_status = app_relay_test_set_nmos_timed(BSP_RELAY_OUTPUT_CLOSED,
                                                &pickup,
                                                pickup_capture_active);
    if(nmos_status != BSP_RELAY_CONTROL_OK) {
        /* Note 172: NMOS操作失败时停止已经打开的捕获窗口。 */
        if(bsp_edge_capture_is_active() != 0U) {
            bsp_edge_capture_stop();
        }
        /* Note 173: 返回失败，让老化循环停止并执行统一安全关断。 */
        app_relay_test_log(
            "[执行步骤][任务%lu][第%u轮][05] NMOS闭合命令失败，返回=%d，K0=%u NMOS=%u\r\n",
            (unsigned long)request->task_id,
            (unsigned int)cycle,
            (int)nmos_status,
            (unsigned int)bsp_relay_control_get_k0(),
            (unsigned int)bsp_relay_control_get_nmos());
        return 0U;
    }
    app_relay_test_log(
        "[执行步骤][任务%lu][第%u轮][05] NMOS已闭合，PG9锁存=%u，"
        "硬件捕获%ums/总稳定%ums\r\n",
        (unsigned long)request->task_id,
        (unsigned int)cycle,
        (unsigned int)bsp_relay_control_get_nmos(),
        (unsigned int)APP_RELAY_TEST_CAPTURE_WINDOW_MS,
        (unsigned int)APP_RELAY_TEST_ACTION_ON_MS);
    app_relay_test_log("[流程][第%u轮][2/6] NMOS闭合，开始吸合捕获\r\n",
                       (unsigned int)cycle);
    /*
     * Note 174: 丢弃NMOS闭合前的断电滤波窗口。下一帧AMC样本将建立本次
     * 上电阶段的新窗口，避免9点中值仍被旧0V样本主导而产生0功率、0阻抗。
     */
    app_coil_measure_restart_window();
    /* Note 175: 比较器边沿只在15ms硬件窗口内捕获，避免16位计数器回绕。 */
    if(app_relay_test_wait_interruptible(APP_RELAY_TEST_CAPTURE_WINDOW_MS) == 0U) {
        if(bsp_edge_capture_is_active() != 0U) {
            bsp_edge_capture_stop();
        }
        return 0U;
    }
    /* Note 176: 15ms到期立即冻结定时器并汇总吸合阶段边沿。 */
    if(pickup_capture_active != 0U) {
        app_relay_test_collect_capture(&pickup, 1U);
    }
    /* Note 177: 补齐原300ms稳定时间，但不再让硬件时间计数器继续运行。 */
    if(app_relay_test_wait_interruptible(
           APP_RELAY_TEST_ACTION_ON_MS - APP_RELAY_TEST_CAPTURE_WINDOW_MS) == 0U) {
        return 0U;
    }

    /* 读取NMOS闭合稳定后的AMC快照，用于区分GPIO命令与线圈实际得电。 */
    if(app_coil_measure_get_latest(&measurement) != 0U) {
        app_relay_test_log(
            "[执行步骤][任务%lu][第%u轮][05.1] NMOS闭合确认：PG9=%u 线圈=%lduV 电流=%lduA 稳定=%u\r\n",
            (unsigned long)request->task_id,
            (unsigned int)cycle,
            (unsigned int)bsp_relay_control_get_nmos(),
            (long)measurement.coil_voltage_uv,
            (long)measurement.current_ua,
            (unsigned int)measurement.stable);
    } else {
        app_relay_test_log(
            "[执行步骤][任务%lu][第%u轮][05.1] NMOS闭合后无AMC有效快照\r\n",
            (unsigned long)request->task_id,
            (unsigned int)cycle);
    }
    app_relay_test_log(
        "[执行步骤][任务%lu][第%u轮][06] 计算线圈及吸合时间指标\r\n",
        (unsigned long)request->task_id,
        (unsigned int)cycle);
    app_relay_test_log("[流程][第%u轮][3/6] 计算线圈与吸合时间指标\r\n",
                       (unsigned int)cycle);

    /* Note 176: 使用AMC131M02最新有效值计算并发布线圈指标。 */
    if(app_coil_measure_get_latest(&measurement) != 0U) {
        coil_current_magnitude = (measurement.current_ua < 0) ?
            (uint32_t)(-(int64_t)measurement.current_ua) :
            (uint32_t)measurement.current_ua;
        coil_metric_valid = (coil_current_magnitude >=
                             APP_COIL_MEASURE_MIN_CALC_CURRENT_UA) ? 1U : 0U;
        coil_fault_flags = measurement.fault_flags;
        if(coil_metric_valid == 0U) {
            coil_fault_flags |= APP_RELAY_TEST_FAULT_COIL_SAMPLE;
        }
#if (APP_RELAY_TEST_TIMING_DEBUG_LOG_ENABLE == 0U)
        /*
         * Note 177: 线圈指标合并输出一行：AMC实测线圈电压与电流（即可
         * 视作线圈回路的“通道采集电压”）、滤波稳定标志、功率/阻抗结果
         * 及有效/故障位；平均、极值等滤波诊断不再占用常规日志。
         */
        app_relay_test_log(
            "[线圈指标][第%u轮] AMC131M02 CH1换算电压=%s%lu.%03lumV CH0换算电流=%s%lu.%03lumA "
            "稳定=%u | 线圈功率=%lumW 线圈阻抗=%lumOhm 有效=%u 故障=0x%lX\r\n",
            (unsigned int)cycle,
            app_relay_test_sign_text(measurement.coil_voltage_uv),
            (unsigned long)(app_relay_test_abs_value(
                measurement.coil_voltage_uv) / 1000U),
            (unsigned long)(app_relay_test_abs_value(
                measurement.coil_voltage_uv) % 1000U),
            app_relay_test_sign_text(measurement.current_ua),
            (unsigned long)(app_relay_test_abs_value(
                measurement.current_ua) / 1000U),
            (unsigned long)(app_relay_test_abs_value(
                measurement.current_ua) % 1000U),
            (unsigned int)measurement.stable,
            (unsigned long)measurement.power_mw,
            (unsigned long)measurement.resistance_milliohm,
            (unsigned int)coil_metric_valid,
            (unsigned long)coil_fault_flags);
#else
        {
            char power_text[16] = "--";
            char resistance_text[16] = "--";
            char fault_text[32] = "";
            char voltage_text[16];
            char current_text[16];
            /* Note 274: 打印功率/阻抗实际使用的滤波快照，不能混入更新后的样本。 */
            app_relay_test_format_milli_unit(voltage_text, sizeof(voltage_text),
                                             measurement.coil_voltage_uv);
            app_relay_test_format_milli_unit(current_text, sizeof(current_text),
                                             measurement.current_ua);
            if(coil_metric_valid != 0U) {
                (void)snprintf(power_text, sizeof(power_text), "%lu",
                               (unsigned long)measurement.power_mw);
                (void)snprintf(resistance_text, sizeof(resistance_text), "%lu",
                               (unsigned long)measurement.resistance_milliohm);
            }
            if(coil_fault_flags != 0U) {
                (void)snprintf(fault_text, sizeof(fault_text), " 故障=0x%lX",
                               (unsigned long)coil_fault_flags);
            }
            app_relay_test_log(
                "[线圈指标][第%u轮] 线圈功率=%smW 线圈阻抗=%smOhm | "
                "AMC131M02 CH1换算电压=%smV CH0换算电流=%smA%s\r\n",
                (unsigned int)cycle, power_text, resistance_text,
                voltage_text, current_text, fault_text);
        }
#endif
        /* Note 177: 发布线圈功率，单位mW。 */
        app_relay_test_publish_result(request, cycle, APP_RELAY_METRIC_COIL_POWER,
                                      APP_RELAY_RESULT_CHANNEL_GLOBAL,
                                      APP_RELAY_UNIT_MW, coil_metric_valid,
                                      (int32_t)measurement.power_mw,
                                      coil_fault_flags);
        /* Note 178: 发布线圈阻抗，单位mΩ。 */
        app_relay_test_publish_result(request, cycle,
                                      APP_RELAY_METRIC_COIL_RESISTANCE,
                                      APP_RELAY_RESULT_CHANNEL_GLOBAL,
                                      APP_RELAY_UNIT_MILLIOHM, coil_metric_valid,
                                      (int32_t)measurement.resistance_milliohm,
                                      coil_fault_flags);
        /* Note 179: 老化模式传入统计对象，额定模式传入NULL。 */
        if((statistics != NULL) && (coil_metric_valid != 0U)) {
            app_relay_test_update_statistics(statistics, &measurement);
        }
    } else {
        /*
         * 本轮线圈ADC没有有效值时仍上传功率和阻抗两项无效结果。
         * 这样Qt可以按cycle_index确认“本轮已执行但采样失败”，而不会把
         * 缺少记录误解为尚未执行或网络漏包。
         */
        app_relay_test_log(
            "[线圈指标][第%u轮] 线圈功率=--mW 线圈阻抗=--mOhm "
            "无AMC有效快照 故障=0x%lX\r\n",
            (unsigned int)cycle,
            (unsigned long)APP_RELAY_TEST_FAULT_COIL_SAMPLE);
        app_relay_test_publish_result(request, cycle,
                                      APP_RELAY_METRIC_COIL_POWER,
                                      APP_RELAY_RESULT_CHANNEL_GLOBAL,
                                      APP_RELAY_UNIT_MW, 0U, 0,
                                      APP_RELAY_TEST_FAULT_COIL_SAMPLE);
        app_relay_test_publish_result(request, cycle,
                                      APP_RELAY_METRIC_COIL_RESISTANCE,
                                      APP_RELAY_RESULT_CHANNEL_GLOBAL,
                                      APP_RELAY_UNIT_MILLIOHM, 0U, 0,
                                      APP_RELAY_TEST_FAULT_COIL_SAMPLE);
    }
    /* Note 180: 发布吸合断开、吸合时间和吸合回跳三项时间。 */
#if (APP_RELAY_TEST_TIMING_CAPTURE_ENABLE != 0U)
    app_relay_test_emit_timing(request, cycle, &pickup, 1U,
                               pickup_capture_active);
#endif

    /* 线圈稳定吸合后只测4组闭合的NO触点；NC此时为开路，不计算电阻。 */
    app_relay_test_log(
        "[执行步骤][任务%lu][第%u轮][07] 测量4组NO接触电阻\r\n",
        (unsigned long)request->task_id,
        (unsigned int)cycle);
    app_relay_test_log("[流程][第%u轮][4/6] 测量4组NO接触电阻\r\n",
                       (unsigned int)cycle);
    if(app_relay_test_measure_contact_set(request, cycle, 1U) == 0U) {
        app_relay_test_log(
            "[流程][第%u轮] NO接触电阻等待新鲜ADS1278帧超时，终止本轮\r\n",
            (unsigned int)cycle);
        return 0U;
    }

    /* Note 181: 在NMOS断开前打开释放时间捕获窗口。 */
    if(capture_ready != 0U) {
        if(bsp_edge_capture_start() == BSP_EDGE_CAPTURE_OK) {
            release.initial_state_mask = bsp_edge_capture_read_state();
            release_capture_active = 1U;
        }
    }
    app_relay_test_log(
        "[执行步骤][任务%lu][第%u轮][08] 释放边沿捕获=%s，准备断开NMOS\r\n",
        (unsigned long)request->task_id,
        (unsigned int)cycle,
        (release_capture_active != 0U) ? "已启动" : "未启动");
    /* Note 182: 断开NMOS使线圈掉电，触点应从NO恢复到NC。 */
    nmos_status = app_relay_test_set_nmos_timed(BSP_RELAY_OUTPUT_OPEN,
                                                &release,
                                                release_capture_active);
    if(nmos_status != BSP_RELAY_CONTROL_OK) {
        app_relay_test_log(
            "[执行步骤][任务%lu][第%u轮][09] NMOS断开命令失败，返回=%d\r\n",
            (unsigned long)request->task_id,
            (unsigned int)cycle,
            (int)nmos_status);
        return 0U;
    }
    app_relay_test_log(
        "[执行步骤][任务%lu][第%u轮][09] NMOS已断开，PG9锁存=%u，"
        "硬件捕获%ums/总稳定%ums\r\n",
        (unsigned long)request->task_id,
        (unsigned int)cycle,
        (unsigned int)bsp_relay_control_get_nmos(),
        (unsigned int)APP_RELAY_TEST_CAPTURE_WINDOW_MS,
        (unsigned int)APP_RELAY_TEST_ACTION_OFF_MS);
    app_relay_test_log("[流程][第%u轮][5/6] NMOS断开，开始释放捕获\r\n",
                       (unsigned int)cycle);
    /* Note 184: 释放边沿同样只捕获15ms，并在窗口到期后立即冻结。 */
    if(app_relay_test_wait_interruptible(APP_RELAY_TEST_CAPTURE_WINDOW_MS) == 0U) {
        if(bsp_edge_capture_is_active() != 0U) {
            bsp_edge_capture_stop();
        }
        return 0U;
    }
    /* Note 185: 停止并汇总释放阶段比较器事件。 */
    if(release_capture_active != 0U) {
        app_relay_test_collect_capture(&release, 0U);
    }
    /* Note 186: 补齐剩余稳定时间，保留原有模拟量读取节拍。 */
    if(app_relay_test_wait_interruptible(
           APP_RELAY_TEST_ACTION_OFF_MS - APP_RELAY_TEST_CAPTURE_WINDOW_MS) == 0U) {
        return 0U;
    }
    if(app_coil_measure_get_latest(&measurement) != 0U) {
        app_relay_test_log(
            "[执行步骤][任务%lu][第%u轮][09.1] NMOS断开确认：PG9=%u 线圈=%lduV 电流=%lduA\r\n",
            (unsigned long)request->task_id,
            (unsigned int)cycle,
            (unsigned int)bsp_relay_control_get_nmos(),
            (long)measurement.coil_voltage_uv,
            (long)measurement.current_ua);
    }
    /* Note 185: 发布释放断开、释放时间和释放回跳三项时间。 */
    app_relay_test_log(
        "[执行步骤][任务%lu][第%u轮][10] 计算释放时间指标\r\n",
        (unsigned long)request->task_id,
        (unsigned int)cycle);
    app_relay_test_log("[流程][第%u轮][6/6] 计算释放时间指标\r\n",
                       (unsigned int)cycle);
#if (APP_RELAY_TEST_TIMING_CAPTURE_ENABLE != 0U)
    app_relay_test_emit_timing(request, cycle, &release, 0U,
                               release_capture_active);
#endif
    /* Note 186: 本轮闭合和断开动作均完成。 */
    app_relay_test_log("[执行步骤][任务%lu][第%u轮][11] 本轮完成\r\n",
                       (unsigned long)request->task_id,
                       (unsigned int)cycle);
    app_relay_test_log(
        "========== [任务%lu][第%u轮] 完成 ==========\r\n",
        (unsigned long)request->task_id,
        (unsigned int)cycle);
    return 1U;
}

/**
 * @brief 模式1：Qt主控步进扫描下的触点稳态沿捕获与指标计算。
 *
 * Qt按案例参数逐点升压（start→max全程，不因吸合提前停止），末点驻留后
 * 单次命令电源降回0V。本函数闭合NMOS后以固定节拍轮询16路触点比较器：
 * 四组全部达到"NC断开+NO闭合"稳态（二次确认滤除过渡态）即吸合，判沿
 * 瞬间取最新AMC131M02 CH1快照为吸合电压，扫描继续；四组全部恢复
 * "NC闭合+NO断开"稳态即释放（通常在Qt降0V回落斜坡期间），同样取最新
 * 快照为释放电压。PH13线圈施密特阈值(约23.8V/17.9V)与实际吸合点不匹配，
 * 仅作日志参考。保持电压直接取[释放,吸合]区间双帧发布。
 */
static uint8_t app_relay_test_run_step_voltage(
    const app_relay_test_request_t *request,
    uint8_t capture_ready)
{
    int32_t pickup_uv = 0;
    int32_t release_uv = 0;
    uint8_t pickup_valid = 0U;
    uint8_t release_valid = 0U;
    uint8_t group_mask;
    uint8_t ph13_watch_level = 0U;
    uint8_t ph13_current_high;
    uint8_t sequence_done = 0U;
    uint32_t start_mv = (uint32_t)s_test_config.start_voltage_mv;
    uint32_t maximum_mv = (uint32_t)s_test_config.max_voltage_mv;
    uint32_t step_mv = (uint32_t)s_test_config.step_voltage_mv;
    uint32_t timeout_ms = s_test_config.action_timeout_ms;
    uint32_t point_count;
    TickType_t sequence_deadline;
    TickType_t release_deadline;
    TickType_t now;

    /* 触点稳态经GPIO直读，模式1不依赖边沿捕获初始化结果。 */
    (void)capture_ready;
    if(step_mv == 0U) {
        app_relay_test_log("[步进试验] 步长为0，无法执行\r\n");
        goto publish_results;
    }
    /* 扫描期间不使用25ms时间捕获窗口，触点稳态判沿全部由轮询完成。 */
    if(bsp_edge_capture_is_active() != 0U) {
        bsp_edge_capture_stop();
    }

    (void)bsp_relay_control_set_nmos(BSP_RELAY_OUTPUT_CLOSED);
    app_relay_test_log(
        "[步进试验] Qt主控扫描开始：%lumV -> %lumV，步长=%lumV，NMOS闭合"
        "（四组全NO稳态=吸合、四组全NC稳态=释放，PH13仅参考）\r\n",
        (unsigned long)start_mv, (unsigned long)maximum_mv,
        (unsigned long)step_mv);

    /*
     * Note 247: 全序列预算=点数×(到压超时+稳定时间+3s余量)+释放沿等待，
     * 覆盖Qt逐点升压、末点驻留与降0V回落斜坡；超时按ACTION_TIMEOUT终止。
     */
    point_count = ((maximum_mv > start_mv)
                   ? ((maximum_mv - start_mv) / step_mv) : 0U) + 1U;
    sequence_deadline = xTaskGetTickCount()
        + pdMS_TO_TICKS((point_count * (timeout_ms
                                        + s_test_config.stable_time_ms + 3000U))
                        + timeout_ms + 3000U);

    while((sequence_done == 0U) && (s_stop_requested == 0U)) {
        now = xTaskGetTickCount();
        if((int32_t)(now - sequence_deadline) >= 0) {
            app_relay_test_log(
                "[步进试验] 扫描序列超时：Qt未在预算内完成并发送结束通知\r\n");
            s_stop_requested = 1U;
            s_stop_reason = BUS_RELAY_STOP_ACTION_TIMEOUT;
            break;
        }
        if(pickup_valid == 0U) {
            group_mask = app_relay_test_closed_group_mask(
                bsp_edge_capture_read_state(), 1U);
            if(group_mask == APP_RELAY_TEST_ALL_CONTACT_GROUPS_MASK) {
                /* Note 248: 5ms后二次确认，混合电平过渡态不得当作吸合沿。 */
                if(app_relay_test_wait_interruptible(
                       APP_RELAY_TEST_STEP_CONTACT_CONFIRM_MS) == 0U) {
                    break;
                }
                if(app_relay_test_closed_group_mask(
                       bsp_edge_capture_read_state(), 1U)
                   == APP_RELAY_TEST_ALL_CONTACT_GROUPS_MASK) {
                    app_relay_test_record_contact_edge(group_mask,
                                                       &pickup_uv,
                                                       &pickup_valid);
                    /*
                     * Note 250: 吸合确认后PH13下降沿为释放判据；
                     * 此刻先记基线，基线为高时等待下沿，为低时转兜底判据。
                     */
                    ph13_watch_level = app_relay_test_ph13_high();
                    app_relay_test_log(
                        "[步进试验] 吸合后PH13基线=%s（下降沿=释放，"
                        "基线为低时用四组NC稳态兜底）\r\n",
                        (ph13_watch_level != 0U) ? "高" : "低");
                }
            }
        } else if(release_valid == 0U) {
            ph13_current_high = app_relay_test_ph13_high();
            if((ph13_watch_level != 0U) && (ph13_current_high == 0U)) {
                /* PH13下降沿（高→低）=线圈释放（用户指定判据）。 */
                app_relay_test_record_ph13_release(&release_uv,
                                                   &release_valid);
            } else {
                if(ph13_current_high > ph13_watch_level) {
                    /* PH13上升沿不作释放判据，仅推进基线等待其后下沿。 */
                    app_relay_test_log(
                        "[步进试验] PH13上升沿（非释放判据），基线推进为高\r\n");
                }
                ph13_watch_level = ph13_current_high;
                /*
                 * Note 251: 四组全NC稳态与PH13下降沿并行监视——本板
                 * PH13在降压段可能只出现上升沿而无下沿，只盯PH13会漏掉
                 * 触点真实恢复时刻。取值用窗口最小值剔除释放反峰伪样本。
                 */
                group_mask = app_relay_test_closed_group_mask(
                    bsp_edge_capture_read_state(), 0U);
                if(group_mask == APP_RELAY_TEST_ALL_CONTACT_GROUPS_MASK) {
                    if(app_relay_test_wait_interruptible(
                           APP_RELAY_TEST_STEP_CONTACT_CONFIRM_MS) == 0U) {
                        break;
                    }
                    if(app_relay_test_closed_group_mask(
                           bsp_edge_capture_read_state(), 0U)
                       == APP_RELAY_TEST_ALL_CONTACT_GROUPS_MASK) {
                        app_relay_test_take_ch1_snapshot(NULL, &release_uv,
                                                         &release_valid);
                        app_relay_test_log(
                            "[步进试验][释放] 四组NC稳态（与PH13并行判据，"
                            "窗口最小值剔反峰） 掩码=0x%X CH1=%lduV valid=%u\r\n",
                            (unsigned int)group_mask,
                            (long)release_uv,
                            (unsigned int)release_valid);
                    }
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(APP_RELAY_TEST_STEP_POLL_MS));
        taskENTER_CRITICAL();
        sequence_done = s_sequence_end_requested;
        taskEXIT_CRITICAL();
    }

    /*
     * Note 249: 序列结束通知已到但尚未见释放沿时补等（上限为单动作超时）；
     * 若此刻四组仍全部NO吸合（Qt流程无降压段，继电器被末点电压保持），
     * 释放沿不可能出现，直接跳过补等立即收尾发布。
     */
    if((release_valid == 0U) && (sequence_done != 0U)
       && (s_stop_requested == 0U)) {
        if(pickup_valid != 0U) {
            if(app_relay_test_closed_group_mask(bsp_edge_capture_read_state(),
                                                1U)
               == APP_RELAY_TEST_ALL_CONTACT_GROUPS_MASK) {
                app_relay_test_log(
                    "[步进试验] 序列结束时四组仍全NO吸合（无降压释放段），"
                    "释放电压valid=0，立即收尾\r\n");
                goto skip_release_wait;
            }
        }
        release_deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);
        while(release_valid == 0U) {
            now = xTaskGetTickCount();
            if((int32_t)(now - release_deadline) >= 0) {
                break;
            }
            ph13_current_high = app_relay_test_ph13_high();
            if((ph13_watch_level != 0U) && (ph13_current_high == 0U)) {
                app_relay_test_record_ph13_release(&release_uv,
                                                   &release_valid);
                break;
            }
            ph13_watch_level = ph13_current_high;
            group_mask = app_relay_test_closed_group_mask(
                bsp_edge_capture_read_state(), 0U);
            if(group_mask == APP_RELAY_TEST_ALL_CONTACT_GROUPS_MASK) {
                if(app_relay_test_wait_interruptible(
                       APP_RELAY_TEST_STEP_CONTACT_CONFIRM_MS) == 0U) {
                    break;
                }
                if(app_relay_test_closed_group_mask(
                       bsp_edge_capture_read_state(), 0U)
                   == APP_RELAY_TEST_ALL_CONTACT_GROUPS_MASK) {
                    app_relay_test_take_ch1_snapshot(NULL, &release_uv,
                                                     &release_valid);
                    app_relay_test_log(
                        "[步进试验][释放] 序列结束后四组NC稳态兜底 掩码=0x%X "
                        "CH1=%lduV valid=%u\r\n",
                        (unsigned int)group_mask,
                        (long)release_uv,
                        (unsigned int)release_valid);
                }
            }
            if(app_relay_test_wait_interruptible(
                   APP_RELAY_TEST_STEP_POLL_MS) == 0U) {
                break;
            }
        }
    }
skip_release_wait:
    if(release_valid == 0U) {
        app_relay_test_log(
            "[步进试验] 未捕获释放沿（PH13下降沿与四组NC稳态均未出现），"
            "释放电压valid=0\r\n");
    }
    if(pickup_valid == 0U) {
        /* 诊断：指名未到位的触点组与末次比较器原始电平，区分单组卡滞。 */
        app_relay_test_log(
            "[步进试验] 扫描结束仍未确认四组全部吸合："
            "稳定NC掩码=0x%X 稳定NO掩码=0x%X 当前电平=0x%08lX "
            "(稳态约定：各组L/H双低=闭合、双高=断开，逐组G1..G4每4位)\r\n",
            (unsigned int)app_relay_test_closed_group_mask(
                bsp_edge_capture_read_state(), 0U),
            (unsigned int)app_relay_test_closed_group_mask(
                bsp_edge_capture_read_state(), 1U),
            (unsigned long)bsp_edge_capture_read_state());
    }
    /* 保持电压=吸合电压到释放电压的区间，直接取两值，不单独计算。 */
    if((pickup_valid != 0U) && (release_valid != 0U)) {
        app_relay_test_log(
            "[步进试验][保持] 吸合~释放区间=[%lduV, %lduV]（直接取值）\r\n",
            (long)release_uv, (long)pickup_uv);
    }
    /* Note 196: 带电取值完成后才断开NMOS。 */
    (void)bsp_relay_control_set_nmos(BSP_RELAY_OUTPUT_OPEN);
    if(s_stop_requested != 0U) {
        /* 停止/超时路径不发布半程指标，由统一安全收尾上报故障。 */
        return 0U;
    }

publish_results:
    app_relay_test_publish_result(request, 1U,
                                  APP_RELAY_METRIC_PICKUP_VOLTAGE,
                                  APP_RELAY_RESULT_CHANNEL_GLOBAL,
                                  APP_RELAY_UNIT_UV, pickup_valid,
                                  pickup_uv, 0U);
    /* Note 214: 发布释放电压，物理单位为uV。 */
    app_relay_test_publish_result(request, 1U,
                                  APP_RELAY_METRIC_RELEASE_VOLTAGE,
                                  APP_RELAY_RESULT_CHANNEL_GLOBAL,
                                  APP_RELAY_UNIT_UV, release_valid,
                                  release_uv, 0U);
    /*
     * Note 245: 保持电压为[释放,吸合]区间，拆两帧发布：
     * 通道0xFE=区间低值(释放电压)，通道0xFD=区间高值(吸合电压)。
     * 区间有效性要求两端实测都有效。
     */
    app_relay_test_publish_result(request, 1U,
                                  APP_RELAY_METRIC_HOLD_VOLTAGE,
                                  BUS_RELAY_RESULT_CHANNEL_RANGE_LOW,
                                  APP_RELAY_UNIT_UV,
                                  (uint8_t)(pickup_valid & release_valid),
                                  release_uv, 0U);
    app_relay_test_publish_result(request, 1U,
                                  APP_RELAY_METRIC_HOLD_VOLTAGE,
                                  BUS_RELAY_RESULT_CHANNEL_RANGE_HIGH,
                                  APP_RELAY_UNIT_UV,
                                  (uint8_t)(pickup_valid & release_valid),
                                  pickup_uv, 0U);
    return 1U;
}

/**
 * @brief 解释已冻结计划并调用三种模式现有的原子测量算法。
 *
 * 计划决定动作顺序和模式入口；NMOS边沿及指标采集仍封装在原子算法内，避免
 * 将“闭合—捕获—计算”拆散后引入不可控调度延迟。
 */
static uint8_t app_relay_test_execute_plan(
    const app_relay_test_request_t *request,
    uint8_t capture_ready,
    app_relay_test_statistics_t *statistics,
    uint16_t *completed_cycles,
    uint16_t *fault_code)
{
    uint32_t index;
    /* Note 275: XML允许65535轮；本地循环变量用32位，避免末轮自增回绕。 */
    uint32_t cycle;
    uint32_t cycle_delay_ms;
    uint8_t mode_executed = 0U;
    bsp_relay_control_status_t control_status;

    for(index = 0U; index < s_test_plan.step_count; index++) {
        const app_relay_test_plan_step_t *step = &s_test_plan.steps[index];
        /* 先打印冻结计划中的外层步骤，再执行对应硬件动作或原子测量流程。 */
        app_relay_test_log(
            "[计划步骤][任务%lu][%lu/%u] order=%u action=%u(%s) state=%d arg0=%ld arg1=%ld\r\n",
            (unsigned long)request->task_id,
            (unsigned long)(index + 1U),
            (unsigned int)s_test_plan.step_count,
            (unsigned int)step->order,
            (unsigned int)step->action,
            app_relay_test_action_name(step->action),
            (int)step->state,
            (long)step->argument0,
            (long)step->argument1);
        app_relay_test_emit_state(request, BUS_RELAY_STATE_RUN_TEST,
                                  step->order, *completed_cycles,
                                  (uint16_t)(200U +
                                  ((700U * (index + 1U)) /
                                   s_test_plan.step_count)));
        if(app_relay_test_wait_interruptible(1U) == 0U) {
            return 0U;
        }

        switch(step->action) {
        case BUS_RELAY_ACTION_SET_POWER:
            /* 初始电压由Qt在启动前预置；运行期步进请求由步进原子算法发起。 */
            app_relay_test_log(
                "[计划执行][任务%lu] 程控电源由Qt确认，MCU不重复设置\r\n",
                (unsigned long)request->task_id);
            break;
        case BUS_RELAY_ACTION_SET_K0:
            app_relay_test_log(
                "[计划执行][任务%lu] 下发K0%s命令，动作前K0=%u NMOS=%u\r\n",
                (unsigned long)request->task_id,
                (step->state != 0) ? "闭合" : "断开",
                (unsigned int)bsp_relay_control_get_k0(),
                (unsigned int)bsp_relay_control_get_nmos());
            control_status = bsp_relay_control_set_k0(
                (step->state != 0) ? BSP_RELAY_OUTPUT_CLOSED
                                   : BSP_RELAY_OUTPUT_OPEN);
            if(control_status != BSP_RELAY_CONTROL_OK) {
                app_relay_test_log(
                    "[计划执行][任务%lu] K0命令失败，返回=%d，K0=%u NMOS=%u\r\n",
                    (unsigned long)request->task_id,
                    (int)control_status,
                    (unsigned int)bsp_relay_control_get_k0(),
                    (unsigned int)bsp_relay_control_get_nmos());
                *fault_code = BUS_RELAY_FAULT_K0;
                return 0U;
            }
            app_relay_test_log(
                "[计划执行][任务%lu] K0=%s，PG10锁存=%u\r\n",
                (unsigned long)request->task_id,
                (step->state != 0) ? "闭合" : "断开",
                (unsigned int)bsp_relay_control_get_k0());
            app_relay_test_log("[流程][任务%lu] K0%s，PG10=%u\r\n",
                               (unsigned long)request->task_id,
                               (step->state != 0) ? "闭合" : "断开",
                               (unsigned int)bsp_relay_control_get_k0());
            break;
        case BUS_RELAY_ACTION_SET_NMOS:
            /* NMOS计划声明由后续原子测量流程执行，避免动作与统一时间戳分离。 */
            app_relay_test_log(
                "[计划执行][任务%lu] NMOS动作由本轮测量原子流程按顺序执行\r\n",
                (unsigned long)request->task_id);
            break;
        case BUS_RELAY_ACTION_LOOP_STEP_VOLTAGE:
            if((request->mode != APP_RELAY_TEST_MODE_STEP_VOLTAGE)
               || (mode_executed != 0U)
               || (app_relay_test_run_step_voltage(request, capture_ready) == 0U)) {
                if((s_stop_requested == 0U) && (*fault_code == BUS_RELAY_FAULT_NONE)) {
                    *fault_code = BUS_RELAY_FAULT_POWER_FAILED;
                }
                return 0U;
            }
            *completed_cycles = 1U;
            mode_executed = 1U;
            break;
        case BUS_RELAY_ACTION_MEASURE_PICKUP:
            if((request->mode != APP_RELAY_TEST_MODE_RATED)
               || (mode_executed != 0U)
               || (app_relay_test_run_cycle(request, 1U, capture_ready, NULL) == 0U)) {
                if((s_stop_requested == 0U) && (*fault_code == BUS_RELAY_FAULT_NONE)) {
                    *fault_code = BUS_RELAY_FAULT_INTERNAL;
                }
                return 0U;
            }
            *completed_cycles = 1U;
            mode_executed = 1U;
            break;
        case BUS_RELAY_ACTION_MEASURE_METRICS:
            if((request->mode != APP_RELAY_TEST_MODE_AGING)
               || (mode_executed != 0U)) {
                *fault_code = BUS_RELAY_FAULT_PLAN;
                return 0U;
            }
            /* 轮询间隔来自SET_TEST_CONFIG下发的cycle_delay_ms；0兜底为500ms缺省。 */
            cycle_delay_ms = s_test_config.cycle_delay_ms;
            if(cycle_delay_ms == 0U) {
                cycle_delay_ms = APP_RELAY_TEST_AGING_CYCLE_DELAY_MS;
            }
            app_relay_test_log(
                "[流程][任务%lu] 老化总轮次=%u 轮次间隔=%ums\r\n",
                (unsigned long)request->task_id,
                (unsigned int)s_test_plan.cycle_count,
                (unsigned int)cycle_delay_ms);
            for(cycle = 1U; cycle <= s_test_plan.cycle_count; cycle++) {
                if(app_relay_test_run_cycle(request, (uint16_t)cycle, capture_ready,
                                             statistics) == 0U) {
                    if((s_stop_requested == 0U)
                       && (*fault_code == BUS_RELAY_FAULT_NONE)) {
                        *fault_code = BUS_RELAY_FAULT_INTERNAL;
                    }
                    return 0U;
                }
                *completed_cycles = (uint16_t)cycle;
                /* 老化循环属于同一个计划步骤，逐轮上报已完成轮次供工作台更新。 */
                app_relay_test_emit_state(request, BUS_RELAY_STATE_RUN_TEST,
                                          step->order, *completed_cycles,
                                          (uint16_t)(200U +
                                          ((700U * (index + 1U)) /
                                           s_test_plan.step_count)));
                /*
                 * Note 216: 每轮NMOS闭合、指标计算和NMOS断开全部结束后，
                 * 按下发间隔等待。最后一轮直接进入安全收尾，不增加无意义等待。
                 */
                if(cycle < s_test_plan.cycle_count) {
                    app_relay_test_log(
                        "[执行步骤][任务%lu][第%u轮] 本轮结束，等待%ums后开始第%u轮\r\n",
                        (unsigned long)request->task_id,
                        (unsigned int)cycle,
                        (unsigned int)cycle_delay_ms,
                        (unsigned int)(cycle + 1U));
                    app_relay_test_log(
                        "[流程][第%u轮] 等待%ums → 第%u轮\r\n",
                        (unsigned int)cycle,
                        (unsigned int)cycle_delay_ms,
                        (unsigned int)(cycle + 1U));
                    if(app_relay_test_wait_interruptible(
                           cycle_delay_ms) == 0U) {
                        return 0U;
                    }
                }
            }
            mode_executed = 1U;
            break;
        case BUS_RELAY_ACTION_SAFE_FINISH:
            app_relay_test_log(
                "[计划执行][任务%lu] 进入安全收尾，随后断开NMOS和K0\r\n",
                (unsigned long)request->task_id);
            return mode_executed;
        default:
            /* SAFE_CHECK、ARM、SET_NMOS和结果动作由校验或原子算法实现。 */
            break;
        }
    }
    return mode_executed;
}

/** @brief 调度三种模式并保证所有退出路径执行NMOS、K0安全关断。 */
static void app_relay_test_execute(const app_relay_test_request_t *request)
{
    /* Note 216: measurement用于确认AMC131M02已经产生有效线圈采样。 */
    app_coil_measurement_t measurement;
    /* Note 217: statistics仅在老化模式中累计功率和阻抗趋势。 */
    app_relay_test_statistics_t statistics = {0};
    /* Note 218: capture_status决定时间类指标是否具备硬件捕获条件。 */
    bsp_edge_capture_status_t capture_status;
    uint16_t completed_cycles = 0U;
    uint16_t fault_code = BUS_RELAY_FAULT_NONE;
    uint8_t finish_result = BUS_RELAY_METRIC_RESULT_PASS;

    /*
     * Note 219: 本日志是START_TEST请求出队后的第一个执行证据。如果Qt已经收到
     * START_TEST_ACK但串口没有出现本行，说明请求仍未被试验任务消费，问题位于
     * 任务创建、调度或请求队列，而不是K0、NMOS、ADC和计划步骤。
     */
    app_relay_test_log(
        "[任务执行][任务%lu][阶段01] 已进入试验执行函数\r\n",
        (unsigned long)request->task_id);

    /* Note 220: 每项试验入口先强制断开K0和NMOS，建立确定的安全初态。 */
    bsp_relay_control_safe_off();
    app_relay_test_log(
        "[任务执行][任务%lu][阶段02] 安全初态完成，K0=%u NMOS=%u\r\n",
        (unsigned long)request->task_id,
        (unsigned int)bsp_relay_control_get_k0(),
        (unsigned int)bsp_relay_control_get_nmos());
    taskENTER_CRITICAL();
    s_stop_requested = 0U;
    s_stop_reason = 0U;
    s_sequence_end_requested = 0U;
    s_test_task_handle = xTaskGetCurrentTaskHandle();
    taskEXIT_CRITICAL();
    /* Note 221: 初始电压已由Qt在START_TEST前确认到位，固件不再使用固定等待模拟。 */
    app_relay_test_log("[继电器试验] task=%lu mode=%u开始，配置与计划已综合校验\r\n",
                       (unsigned long)request->task_id,
                       (unsigned int)request->mode);
    app_relay_test_emit_state(request, BUS_RELAY_STATE_LOAD_CONFIG, 1U, 0U, 0U);
    app_relay_test_emit_state(request, BUS_RELAY_STATE_SAFETY_CHECK, 3U, 0U, 100U);
    /* Note 223: 线圈ADC没有有效数据时禁止闭合K0。 */
    app_relay_test_log(
        "[任务执行][任务%lu][阶段03] 开始读取AMC131M02业务快照\r\n",
        (unsigned long)request->task_id);
    if(app_relay_test_wait_coil_measurement(&measurement) == 0U) {
        /* Note 224: 记录终止原因后跳转统一清理出口。 */
        app_relay_test_log("[继电器试验] AMC131M02无有效采样，任务中止\r\n");
        fault_code = BUS_RELAY_FAULT_ADC;
        goto cleanup;
    }
    app_relay_test_log(
        "[任务执行][任务%lu][阶段04] AMC快照有效，线圈=%lduV 电流=%lduA\r\n",
        (unsigned long)request->task_id,
        (long)measurement.coil_voltage_uv,
        (long)measurement.current_ua);
    /* Note 227: DMA联调期间可关闭比较器捕获，隔离高频定时器中断。 */
#if (APP_RELAY_TEST_TIMING_CAPTURE_ENABLE != 0U)
    app_relay_test_log(
        "[任务执行][任务%lu][阶段05] 开始初始化16路比较器边沿捕获\r\n",
        (unsigned long)request->task_id);
    capture_status = bsp_edge_capture_init();
    /* Note 228: 捕获不可用时仍允许非时间指标测试，但时间结果会标为无效。 */
    if(capture_status != BSP_EDGE_CAPTURE_OK) {
        app_relay_test_log("[继电器试验] 比较器捕获未启用，状态=%d，时间类指标无效\r\n",
                           (int)capture_status);
    }
#else
    capture_status = BSP_EDGE_CAPTURE_ERROR_NOT_INITIALIZED;
    app_relay_test_log(
        "[任务执行][任务%lu][阶段05] ADS1278 DMA隔离验证："
        "比较器捕获和时间指标已临时关闭\r\n",
        (unsigned long)request->task_id);
#endif
    app_relay_test_log(
        "[任务执行][任务%lu][阶段06] 比较器初始化完成，状态=%d，进入%u步计划\r\n",
        (unsigned long)request->task_id,
        (int)capture_status,
        (unsigned int)s_test_plan.step_count);
    if(app_relay_test_execute_plan(
           request, (uint8_t)(capture_status == BSP_EDGE_CAPTURE_OK),
           &statistics, &completed_cycles, &fault_code) == 0U) {
        if((s_stop_requested == 0U) && (fault_code == BUS_RELAY_FAULT_NONE)) {
            fault_code = BUS_RELAY_FAULT_PLAN;
        }
        goto cleanup;
    }

    /* 老化完成后输出统计摘要；逐轮原始指标已经分别上报Qt。 */
    if((request->mode == APP_RELAY_TEST_MODE_AGING)
       && (statistics.valid_count != 0U)) {
#if (APP_RELAY_TEST_TIMING_DEBUG_LOG_ENABLE == 0U)
        app_relay_test_log(
            "[老化汇总] task=%lu "
            "P[min/avg/max]=%lu/%lu/%lumW R[min/avg/max]=%lu/%lu/%lumOhm\r\n",
            (unsigned long)request->task_id,
            (unsigned long)statistics.power_min_mw,
            (unsigned long)(statistics.power_sum_mw / statistics.valid_count),
            (unsigned long)statistics.power_max_mw,
            (unsigned long)statistics.resistance_min_milliohm,
            (unsigned long)(statistics.resistance_sum_milliohm / statistics.valid_count),
            (unsigned long)statistics.resistance_max_milliohm);
#endif
    }

cleanup:
    app_relay_test_log(
        "[任务执行][任务%lu][阶段07] 进入统一安全收尾，故障码=0x%04X 完成轮次=%u\r\n",
        (unsigned long)request->task_id,
        (unsigned int)fault_code,
        (unsigned int)completed_cycles);
    app_relay_test_emit_state(request, BUS_RELAY_STATE_FINALIZE, 8U,
                              completed_cycles, 800U);
    /* Note 236: 无论正常结束还是goto异常退出，都先停止比较器捕获。 */
    if(bsp_edge_capture_is_active() != 0U) {
        bsp_edge_capture_stop();
    }
    /* Note 237: 最终强制断开NMOS和K0，防止任务退出后线圈持续带电。 */
    bsp_relay_control_safe_off();
    app_relay_test_log(
        "[任务执行][任务%lu][阶段08] 安全关断完成，K0=%u NMOS=%u\r\n",
        (unsigned long)request->task_id,
        (unsigned int)bsp_relay_control_get_k0(),
        (unsigned int)bsp_relay_control_get_nmos());
    if(s_stop_requested != 0U) {
        finish_result = BUS_RELAY_METRIC_RESULT_ABORTED;
        switch(s_stop_reason) {
        case BUS_RELAY_STOP_DISCONNECT:
            fault_code = BUS_RELAY_FAULT_DISCONNECTED;
            break;
        case BUS_RELAY_STOP_POWER_FAILED:
            fault_code = BUS_RELAY_FAULT_POWER_FAILED;
            break;
        case BUS_RELAY_STOP_ACTION_TIMEOUT:
            fault_code = BUS_RELAY_FAULT_POWER_TIMEOUT;
            break;
        case BUS_RELAY_STOP_USER:
            fault_code = BUS_RELAY_FAULT_USER_STOP;
            break;
        default:
            fault_code = BUS_RELAY_FAULT_INTERNAL;
            break;
        }
    } else if(fault_code != BUS_RELAY_FAULT_NONE) {
        finish_result = BUS_RELAY_METRIC_RESULT_FAULT;
    }
    /* Note 238: 输出任务终点和安全状态确认。 */
    app_relay_test_log("[继电器试验] 任务=%lu 结束 完成=%u轮 K0=%u NMOS=%u\r\n",
                       (unsigned long)request->task_id, (unsigned int)completed_cycles,
                       (unsigned int)bsp_relay_control_get_k0(),
                       (unsigned int)bsp_relay_control_get_nmos());
    if(fault_code != BUS_RELAY_FAULT_NONE) {
        app_relay_test_log("[继电器试验] 任务=%lu 终止 故障=0x%04X\r\n",
                           (unsigned long)request->task_id, (unsigned int)fault_code);
    }
    if(finish_result == BUS_RELAY_METRIC_RESULT_PASS) {
        app_relay_test_emit_state(request, BUS_RELAY_STATE_COMPLETED, 9U,
                                  completed_cycles, 1000U);
        /* 正常完成只表示执行闭环结束，指标通过/失败位图必须固定为0并由Qt判定。 */
        app_relay_test_emit_finished(request, BUS_RELAY_METRIC_RESULT_PASS,
                                     BUS_RELAY_STATE_COMPLETED, completed_cycles,
                                     0U, 0U, BUS_RELAY_FAULT_NONE);
    } else {
        app_relay_test_emit_state(request, BUS_RELAY_STATE_FAULT, 9U,
                                  completed_cycles, 1000U);
        app_relay_test_emit_fault(request, fault_code, fault_code,
                                  completed_cycles, BUS_RELAY_SEVERITY_ABORT);
        app_relay_test_emit_finished(request, finish_result,
                                     BUS_RELAY_STATE_FAULT, completed_cycles,
                                     0U, 0U, fault_code);
    }
    taskENTER_CRITICAL();
    s_test_task_handle = NULL;
    taskEXIT_CRITICAL();
}

uint8_t app_relay_test_init(void)
{
    /* Note 239: 队列只创建一次，防止重复初始化造成FreeRTOS堆泄漏。 */
    if(s_request_queue == NULL) {
        /* Note 240: 深度2允许短时缓存任务请求，元素类型为内部请求结构体。 */
        s_request_queue = xQueueCreate(2U, sizeof(app_relay_test_request_t));
    }
    /* Note 241: 初始化时没有正在执行的任务。 */
    s_active_task_id = 0U;
    /* Note 242: 初始化时没有已完成任务，可接受任意非零task_id。 */
    s_last_task_id = 0U;
    /* Note 243: 默认把结果输出到USB虚拟串口，便于上板联调。 */
    s_result_handler = app_relay_test_serial_result_handler;
    /* Note 244: 默认串口处理器不需要用户上下文。 */
    s_result_context = NULL;
    /* 默认不注册状态/完成回调，由网络层按需接管。 */
    s_state_handler = NULL;
    s_state_context = NULL;
    s_finished_handler = NULL;
    s_finished_context = NULL;
    s_fault_handler = NULL;
    s_fault_context = NULL;
    s_test_task_handle = NULL;
    s_stop_requested = 0U;
    s_stop_reason = 0U;
    s_power_request_id = 0U;
    s_sequence_end_requested = 0U;
    (void)memset(&s_status, 0, sizeof(s_status));
    /* 启动时没有Qt配置和计划快照，正式任务必须先完整下发。 */
    (void)memset(&s_test_config, 0, sizeof(s_test_config));
    s_test_config_valid = 0U;
    (void)memset(&s_test_plan, 0, sizeof(s_test_plan));
    s_test_plan_valid = 0U;
    s_test_plan_invalid = 0U;
    /* Note 245: 只有队列创建成功，业务任务才具备接收开始指令的条件。 */
    return (s_request_queue != NULL) ? 1U : 0U;
}

uint8_t app_relay_test_set_config(const app_relay_test_config_t *config)
{
    uint32_t index;

    /* 配置必须绑定非零任务，并严格使用三种已定义试验模式。 */
    if((config == NULL) || (s_active_task_id != 0U) ||
       (config->task_id == 0U) ||
       (config->test_mode < APP_RELAY_TEST_MODE_STEP_VOLTAGE) ||
       (config->test_mode > APP_RELAY_TEST_MODE_AGING) ||
       (config->contact_groups != APP_RELAY_TEST_CONTACT_GROUP_COUNT) ||
       (config->metric_count > 16U) || (config->config_crc32 == 0U) ||
       (config->cycle_count == 0U) || (config->action_timeout_ms == 0U) ||
       ((config->test_mode == APP_RELAY_TEST_MODE_STEP_VOLTAGE) &&
        ((config->max_voltage_mv < config->start_voltage_mv) ||
         (config->step_voltage_mv <= 0)))) {
        return 0U;
    }
    /* 每条规则必须使用已登记指标和定点单位，且上下限次序合法。 */
    for(index = 0U; index < config->metric_count; index++) {
        const app_relay_test_metric_rule_t *rule = &config->rules[index];
        if((rule->item_bit > APP_RELAY_METRIC_RELEASE_BOUNCE) ||
           (rule->unit < APP_RELAY_UNIT_UV) ||
           (rule->unit > APP_RELAY_UNIT_US) ||
           ((rule->flags & ~(BUS_RELAY_METRIC_FLAG_HAS_MIN |
                             BUS_RELAY_METRIC_FLAG_HAS_MAX |
                             BUS_RELAY_METRIC_FLAG_REQUIRED)) != 0U) ||
           (((rule->flags & BUS_RELAY_METRIC_FLAG_HAS_MIN) != 0U) &&
            ((rule->flags & BUS_RELAY_METRIC_FLAG_HAS_MAX) != 0U) &&
            (rule->min_value > rule->max_value))) {
            return 0U;
        }
    }
    /* 复制期间短暂关闭调度，防止开始命令看到半更新快照。 */
    taskENTER_CRITICAL();
    s_test_config = *config;
    s_test_config_valid = 1U;
    /* 新配置到达后旧计划立即失效，禁止不同任务快照交叉配对。 */
    s_test_plan_valid = 0U;
    s_test_plan_invalid = 0U;
    taskEXIT_CRITICAL();
    return 1U;
}

uint8_t app_relay_test_set_plan(const app_relay_test_plan_t *plan)
{
    uint32_t index;
    uint16_t action_mask = 0U;
    if((plan == NULL) || (s_active_task_id != 0U)
       || (plan->task_id == 0U) || (plan->plan_crc32 == 0U)
       || (plan->plan_version != 1U)
       || (plan->safety_finalize_version != 1U)
       || (plan->step_count == 0U)
       || (plan->step_count > BUS_RELAY_PLAN_MAX_STEP_COUNT)
       || (plan->cycle_count == 0U)
       || (plan->test_mode < APP_RELAY_TEST_MODE_STEP_VOLTAGE)
       || (plan->test_mode > APP_RELAY_TEST_MODE_AGING)) {
        return 0U;
    }
    for(index = 0U; index < plan->step_count; index++) {
        const app_relay_test_plan_step_t *step = &plan->steps[index];
        if((step->order != (uint8_t)(index + 1U))
           || (step->action < BUS_RELAY_ACTION_SAFE_CHECK)
           || (step->action > BUS_RELAY_ACTION_SAFE_FINISH)
           || (step->owner < 1U) || (step->owner > 3U)
           || ((step->flags & ~0x03U) != 0U)
           || (((step->flags & 0x02U) != 0U)
               && (step->state != 0) && (step->state != 1))) {
            return 0U;
        }
        action_mask |= (uint16_t)(1UL << (step->action - 1U));
    }
    if(plan->steps[plan->step_count - 1U].action
       != BUS_RELAY_ACTION_SAFE_FINISH) {
        return 0U;
    }
    if(((plan->cycle_first_order == 0U) != (plan->cycle_last_order == 0U))
       || ((plan->cycle_first_order != 0U)
           && ((plan->cycle_first_order > plan->cycle_last_order)
               || (plan->cycle_last_order > plan->step_count)))) {
        return 0U;
    }
    if(((action_mask & (uint16_t)(1UL << (BUS_RELAY_ACTION_SET_K0 - 1U))) == 0U)
       || ((action_mask & (uint16_t)(1UL << (BUS_RELAY_ACTION_SAFE_FINISH - 1U))) == 0U)) {
        return 0U;
    }
    if((plan->test_mode == APP_RELAY_TEST_MODE_STEP_VOLTAGE)
       && (((action_mask & (uint16_t)(1UL << (BUS_RELAY_ACTION_LOOP_STEP_VOLTAGE - 1U))) == 0U)
           || ((action_mask & (uint16_t)(1UL << (BUS_RELAY_ACTION_CAPTURE_PICKUP_VOLTAGE - 1U))) == 0U)
           || ((action_mask & (uint16_t)(1UL << (BUS_RELAY_ACTION_CAPTURE_RELEASE_VOLTAGE - 1U))) == 0U)
           || ((action_mask & (uint16_t)(1UL << (BUS_RELAY_ACTION_CALCULATE_HOLD_VOLTAGE - 1U))) == 0U))) {
        return 0U;
    }
    if((plan->test_mode == APP_RELAY_TEST_MODE_RATED)
       && (((action_mask & (uint16_t)(1UL << (BUS_RELAY_ACTION_MEASURE_PICKUP - 1U))) == 0U)
           || ((action_mask & (uint16_t)(1UL << (BUS_RELAY_ACTION_MEASURE_RELEASE - 1U))) == 0U))) {
        return 0U;
    }
    if((plan->test_mode == APP_RELAY_TEST_MODE_AGING)
       && (((action_mask & (uint16_t)(1UL << (BUS_RELAY_ACTION_MEASURE_METRICS - 1U))) == 0U)
           || (plan->cycle_first_order == 0U)
           || ((uint8_t)(plan->cycle_last_order - plan->cycle_first_order + 1U) != 3U))) {
        return 0U;
    }
    taskENTER_CRITICAL();
    s_test_plan = *plan;
    s_test_plan_valid = 1U;
    s_test_plan_invalid = 0U;
    taskEXIT_CRITICAL();
    return 1U;
}

void app_relay_test_mark_plan_invalid(void)
{
    taskENTER_CRITICAL();
    s_test_plan_valid = 0U;
    s_test_plan_invalid = 1U;
    taskEXIT_CRITICAL();
}

uint8_t app_relay_test_validate(uint32_t task_id,
                                uint32_t config_crc32,
                                uint16_t *error_code,
                                uint32_t *detail)
{
    app_coil_measurement_t measurement;
    bsp_edge_capture_status_t capture_status;
    uint16_t error = BUS_RELAY_VALIDATE_OK;
    uint32_t error_detail = 0U;

    if(s_active_task_id != 0U) {
        error = BUS_RELAY_VALIDATE_BUSY;
        error_detail = s_active_task_id;
    } else if(s_test_config_valid == 0U) {
        error = BUS_RELAY_VALIDATE_CONFIG_MISSING;
    } else if(s_test_config.config_crc32 != config_crc32) {
        error = BUS_RELAY_VALIDATE_CONFIG_CRC;
        error_detail = s_test_config.config_crc32;
    } else if(s_test_plan_invalid != 0U) {
        error = BUS_RELAY_VALIDATE_PLAN_FORMAT;
    } else if(s_test_plan_valid == 0U) {
        error = BUS_RELAY_VALIDATE_PLAN_MISSING;
    } else if((s_test_config.task_id != task_id)
              || (s_test_plan.task_id != task_id)
              || (s_test_plan.test_mode != s_test_config.test_mode)
              || (s_test_plan.cycle_count != s_test_config.cycle_count)) {
        error = BUS_RELAY_VALIDATE_TASK_MODE;
    } else if(s_request_queue == NULL) {
        error = BUS_RELAY_VALIDATE_HARDWARE;
        error_detail = BUS_RELAY_HARDWARE_DETAIL_REQUEST_QUEUE;
    } else if(app_coil_measure_get_latest(&measurement) == 0U) {
        error = BUS_RELAY_VALIDATE_HARDWARE;
        error_detail = BUS_RELAY_HARDWARE_DETAIL_COIL_MEASUREMENT;
#if (APP_RELAY_TEST_TIMING_CAPTURE_ENABLE != 0U)
    } else if((capture_status = bsp_edge_capture_init())
              != BSP_EDGE_CAPTURE_OK) {
        error = BUS_RELAY_VALIDATE_HARDWARE;
        error_detail = BUS_RELAY_HARDWARE_DETAIL_EDGE_CAPTURE_BASE
                     | (uint32_t)(uint16_t)(int16_t)capture_status;
#endif
    } else if((bsp_relay_control_get_k0() != BSP_RELAY_OUTPUT_OPEN)
              || (bsp_relay_control_get_nmos() != BSP_RELAY_OUTPUT_OPEN)) {
        bsp_edge_capture_stop();
        error = BUS_RELAY_VALIDATE_UNSAFE_OUTPUT;
        error_detail = ((uint32_t)bsp_relay_control_get_k0() << 8U)
                     | (uint32_t)bsp_relay_control_get_nmos();
    }
    /* 综合校验只确认比较器和时间基准可初始化，不开启捕获窗口。 */
    if((APP_RELAY_TEST_TIMING_CAPTURE_ENABLE != 0U) &&
       (error == BUS_RELAY_VALIDATE_OK)) {
        bsp_edge_capture_stop();
    }
    if(error_code != NULL) {
        *error_code = error;
    }
    if(detail != NULL) {
        *detail = error_detail;
    }
    return (error == BUS_RELAY_VALIDATE_OK) ? 1U : 0U;
}

uint8_t app_relay_test_request_stop(uint32_t task_id, uint8_t reason)
{
    TaskHandle_t task_handle;
    if((reason < BUS_RELAY_STOP_USER) || (reason > BUS_RELAY_STOP_HARDWARE_FAULT)) {
        return 0U;
    }
    taskENTER_CRITICAL();
    if((s_active_task_id == 0U)
       || ((task_id != 0U) && (task_id != s_active_task_id))) {
        taskEXIT_CRITICAL();
        return (task_id == s_last_task_id) ? 1U : 0U;
    }
    s_stop_requested = 1U;
    s_stop_reason = reason;
    task_handle = s_test_task_handle;
    taskEXIT_CRITICAL();
    if(task_handle != NULL) {
        (void)xTaskNotify(task_handle, APP_RELAY_NOTIFY_STOP, eSetBits);
    }
    return 1U;
}

uint8_t app_relay_test_apply_power(uint32_t task_id,
                                   uint32_t request_id,
                                   int32_t target_voltage_mv,
                                   int32_t actual_voltage_mv,
                                   uint8_t applied)
{
    TaskHandle_t task_handle;
    taskENTER_CRITICAL();
    if((task_id != s_active_task_id)
       || (request_id == 0U)
       || (request_id != s_pending_power_request_id)
       || (target_voltage_mv != s_pending_power_target_mv)
       || (s_power_response_ready != 0U)) {
        taskEXIT_CRITICAL();
        return 0U;
    }
    s_power_actual_mv = actual_voltage_mv;
    s_power_response_applied = (applied != 0U) ? 1U : 0U;
    s_power_response_ready = 1U;
    task_handle = s_test_task_handle;
    taskEXIT_CRITICAL();
    if(task_handle != NULL) {
        (void)xTaskNotify(task_handle, APP_RELAY_NOTIFY_POWER, eSetBits);
    }
    return 1U;
}

uint8_t app_relay_test_notify_sequence_end(uint32_t task_id)
{
    taskENTER_CRITICAL();
    /* 只接受当前活动任务的序列结束通知，重复或过期帧被忽略。 */
    if((s_active_task_id == 0U) || (task_id != s_active_task_id)) {
        taskEXIT_CRITICAL();
        return 0U;
    }
    s_sequence_end_requested = 1U;
    taskEXIT_CRITICAL();
    return 1U;
}

void app_relay_test_get_status(app_relay_test_status_t *status)
{
    if(status == NULL) {
        return;
    }
    taskENTER_CRITICAL();
    *status = s_status;
    if(s_active_task_id == 0U) {
        /* 查询时没有运行任务必须返回明确空闲快照，不遗留上一个任务号。 */
        (void)memset(status, 0, sizeof(*status));
        status->state = BUS_RELAY_STATE_IDLE;
    }
    taskEXIT_CRITICAL();
}

uint8_t app_relay_test_begin_maintenance(void)
{
    uint8_t acquired = 0U;
    taskENTER_CRITICAL();
    if(s_active_task_id == 0U && s_maintenance_active == 0U) {
        s_maintenance_active = 1U;
        acquired = 1U;
    }
    taskEXIT_CRITICAL();
    return acquired;
}

void app_relay_test_end_maintenance(void)
{
    taskENTER_CRITICAL();
    s_maintenance_active = 0U;
    taskEXIT_CRITICAL();
}

void app_relay_test_set_result_handler(app_relay_test_result_handler_t handler,
                                       void *user_context)
{
    /* Note 246: 更新函数指针期间进入临界区，避免发布任务读到不一致指针。 */
    taskENTER_CRITICAL();
    /* Note 247: 传入NULL时恢复默认串口输出，防止后续发布调用空指针。 */
    s_result_handler = (handler != NULL) ? handler : app_relay_test_serial_result_handler;
    /* Note 248: 保存协议层或测试层提供的透明上下文。 */
    s_result_context = user_context;
    /* Note 249: 指针和上下文均写入完成后退出临界区。 */
    taskEXIT_CRITICAL();
}

void app_relay_test_set_state_handler(app_relay_test_state_handler_t handler,
                                      void *user_context)
{
    taskENTER_CRITICAL();
    s_state_handler = handler;
    s_state_context = user_context;
    taskEXIT_CRITICAL();
}

void app_relay_test_set_finished_handler(
    app_relay_test_finished_handler_t handler,
    void *user_context)
{
    taskENTER_CRITICAL();
    s_finished_handler = handler;
    s_finished_context = user_context;
    taskEXIT_CRITICAL();
}

void app_relay_test_set_fault_handler(app_relay_test_fault_handler_t handler,
                                      void *user_context)
{
    taskENTER_CRITICAL();
    s_fault_handler = handler;
    s_fault_context = user_context;
    taskEXIT_CRITICAL();
}

app_relay_test_submit_status_t app_relay_test_submit_start(uint32_t task_id,
                                                           uint32_t config_crc32,
                                                           uint8_t mode)
{
    /* Note 250: request是写入FreeRTOS队列的最小内部任务描述。 */
    app_relay_test_request_t request;

    /* Note 251: task_id必须非零，mode必须位于三种协议模式范围内。 */
    if((task_id == 0U) || (mode < APP_RELAY_TEST_MODE_STEP_VOLTAGE) ||
       (mode > APP_RELAY_TEST_MODE_AGING)) {
        return APP_RELAY_TEST_SUBMIT_ERROR_ARGUMENT;
    }
    /* START_TEST只能使用已综合校验过的非零配置CRC和同任务计划，不保留联调旁路。 */
    if((config_crc32 == 0U) || (s_test_config_valid == 0U) ||
       (s_test_plan_valid == 0U) ||
       (s_test_config.task_id != task_id) ||
       (s_test_plan.task_id != task_id) ||
       (s_test_config.test_mode != mode) ||
       (s_test_plan.test_mode != mode) ||
       (s_test_config.config_crc32 != config_crc32)) {
        return APP_RELAY_TEST_SUBMIT_ERROR_CONFIG;
    }
    /* Note 253: 初始化未创建队列时拒绝开始任务。 */
    if(s_request_queue == NULL) {
        return APP_RELAY_TEST_SUBMIT_ERROR_NOT_READY;
    }

    /* Note 254: 任务号查重和忙状态判断必须作为原子操作执行。 */
    taskENTER_CRITICAL();
    /* Note 255: 正在执行或刚完成的相同task_id视为重复命令。 */
    if((s_active_task_id == task_id) || (s_last_task_id == task_id)) {
        taskEXIT_CRITICAL();
        return APP_RELAY_TEST_SUBMIT_DUPLICATE;
    }
    /* Note 256: 当前只允许单任务串行执行。 */
    if(s_active_task_id != 0U || s_maintenance_active != 0U) {
        taskEXIT_CRITICAL();
        return APP_RELAY_TEST_SUBMIT_ERROR_BUSY;
    }
    /* Note 257: 入队前先预占活动任务号，关闭并发提交窗口。 */
    s_active_task_id = task_id;
    /* Note 258: 活动任务状态更新完成后退出临界区。 */
    taskEXIT_CRITICAL();

    /* Note 259: 复制Qt下发的任务流水号。 */
    request.task_id = task_id;
    /* Note 260: 复制Qt下发的三种测试模式。 */
    request.mode = mode;
    /* Note 261: 使用零等待入队，避免TCP接收任务被业务队列长期阻塞。 */
    if(xQueueSend(s_request_queue, &request, 0U) != pdPASS) {
        /* Note 262: 入队失败时回滚此前预占的活动任务号。 */
        taskENTER_CRITICAL();
        s_active_task_id = 0U;
        taskEXIT_CRITICAL();
        return APP_RELAY_TEST_SUBMIT_ERROR_QUEUE;
    }
    /* Note 263: 入队成功仅表示已接受，实际执行由业务任务异步完成。 */
    return APP_RELAY_TEST_SUBMIT_OK;
}

void app_relay_test_task(void *argument)
{
    /* Note 264: request保存从队列取出的当前任务请求。 */
    app_relay_test_request_t request;
    /* Note 265: 当前任务不使用FreeRTOS入口参数。 */
    (void)argument;
    /* Note 266: 业务任务常驻运行，逐个串行消费开始请求。 */
    while(1) {
        /* Note 267: portMAX_DELAY让无请求时任务阻塞，不占用CPU。 */
        if(xQueueReceive(s_request_queue, &request, portMAX_DELAY) == pdPASS) {
            /*
             * Note 267.1: 该日志证明START_TEST请求已经越过网络任务和队列边界，
             * 后续若停止输出，可依据app_relay_test_execute中的阶段号定位硬件入口。
             */
            app_relay_test_log(
                "[任务调度][任务%lu] START_TEST请求已出队，模式=%u\r\n",
                (unsigned long)request.task_id,
                (unsigned int)request.mode);
            /* Note 268: 在独立业务任务上下文中执行完整继电器试验。 */
            app_relay_test_execute(&request);
            /* Note 269: 完成状态的两个任务号必须原子更新。 */
            taskENTER_CRITICAL();
            /* Note 270: 保存最后完成任务号，用于TCP重发命令幂等去重。 */
            s_last_task_id = request.task_id;
            /* Note 271: 清空活动任务号，允许下一项任务提交。 */
            s_active_task_id = 0U;
            /* Note 272: 任务状态更新完毕后恢复调度。 */
            taskEXIT_CRITICAL();
        }
    }
}
