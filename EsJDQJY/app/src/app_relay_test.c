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
 * 二、模式1：单向步进升压测试
 * Note 12: 1. K0闭合后启动比较器边沿捕获。
 * Note 13: 2. 闭合线圈NMOS，后续整个升压阶段NMOS始终保持导通。
 * Note 14: 3. 低电压时继电器处于释放态，NC闭合、NO断开。
 * Note 15: 4. Qt应按start/step/max逐级设置程控电源；当前固件只打印模拟目标值。
 * Note 16: 5. 每步等待稳定时间，并持续读取比较器边沿与AMC131M02线圈电压。
 * Note 17: 6. 首次检测到NC向NO切换时，记录实际线圈电压为吸合电压。
 * Note 18: 7. 捕获吸合后停止继续升压，不执行步进降压。
 * Note 19: 8. 重新启动释放边沿捕获，然后直接断开线圈NMOS。
 * Note 20: 9. 在线圈电压自然衰减期间，检测NO向NC恢复的触点边沿。
 * Note 21: 10. 记录恢复边沿对应的实际线圈电压为释放电压。
 * Note 22: 11. 保持电压按吸合电压与释放电压的算术中值计算。
 * Note 23: 12. 任一边沿或采样缺失时，对应指标valid置0，禁止伪造数值。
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
 * Note 41: ADS1278-1 CH1/3/5/7依次为NO1~NO4触点压降。
 * Note 42: ADS1278-1 CH2/4/6/8依次为NC1~NC4触点压降。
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
#define APP_RELAY_TEST_POWER_DELAY_MS             1000U  /* Qt电源到位协议接入前的临时等待。 */
#define APP_RELAY_TEST_ACTION_ON_MS               500U   /* NMOS闭合后等待机械触点稳定。 */
#define APP_RELAY_TEST_ACTION_OFF_MS              300U   /* NMOS断开后等待触点完成释放。 */
#define APP_RELAY_TEST_AGING_CYCLES                5U     /* 当前串口联调仅执行5轮老化。 */
#define APP_RELAY_TEST_STEP_START_MV               0U     /* 步进测试起始目标电压。 */
#define APP_RELAY_TEST_STEP_MAX_MV                 24000U /* 步进测试最高目标电压。 */
#define APP_RELAY_TEST_STEP_MV                     1000U  /* 相邻两个目标点间隔1V。 */
#define APP_RELAY_TEST_STEP_STABLE_MS              100U   /* 每个目标点的临时稳定等待。 */

/*
 * 恒流源原理图参数：每路使用4.7Ω采样电阻。监测前端先由100k/100k
 * 分压为1/2，再由THS4551的2k/1k网络放大2倍，总差分增益约为1倍。
 * ADS1278测得的监测差分电压满足：Vadc = I × 4.7Ω。
 * 使用千分数保存参数，避免在固件业务计算中引入浮点数。
 */
#define APP_RELAY_TEST_CURRENT_SHUNT_MILLIOHM      4700U
#define APP_RELAY_TEST_CURRENT_MONITOR_GAIN_X1000  1000U
#define APP_RELAY_TEST_MIN_CONTACT_CURRENT_UA      1000U

/** @brief ADS1278不可用或还没有完整帧。 */
#define APP_RELAY_TEST_FAULT_ADS1278               (1UL << 0)
/** @brief 恒流监测值过低，不能可靠计算接触电阻。 */
#define APP_RELAY_TEST_FAULT_CONTACT_CURRENT       (1UL << 1)
/** @brief 触点换算失败、极性异常或ADC接近满量程。 */
#define APP_RELAY_TEST_FAULT_CONTACT_CONVERSION    (1UL << 2)
/** @brief 比较器边沿环形缓冲发生溢出，时间序列不完整。 */
#define APP_RELAY_TEST_FAULT_EDGE_OVERFLOW          (1UL << 3)
/** @brief NMOS动作前NC/NO初始状态不符合当前阶段要求。 */
#define APP_RELAY_TEST_FAULT_CONTACT_INITIAL_STATE  (1UL << 4)
/** @brief 捕获结束时目标触点没有稳定保持闭合。 */
#define APP_RELAY_TEST_FAULT_CONTACT_NOT_STABLE     (1UL << 5)
/** @brief 目标触点闭合早于原触点断开，触点转换顺序异常。 */
#define APP_RELAY_TEST_FAULT_CONTACT_SEQUENCE       (1UL << 6)
/** @brief 比较器捕获驱动未启用，所有时间指标无效。 */
#define APP_RELAY_TEST_FAULT_CAPTURE_UNAVAILABLE    (1UL << 7)
/** @brief 本轮未取得AMC131M02线圈电压/电流有效快照。 */
#define APP_RELAY_TEST_FAULT_COIL_SAMPLE            (1UL << 8)

/*
 * 通道排列严格依据两张原理图和bsp_ads1278_channel_t：
 * ADS1278-1：CH1/3/5/7为NO1~NO4，CH2/4/6/8为NC1~NC4；
 * ADS1278-2：CH8/7/6/5依次为恒流源1~4监测。
 */
static const bsp_ads1278_channel_t s_contact_no_channels[4] = {
    BSP_ADS1278_CHANNEL_CONTACT1_NO, /* Note 54: 组1常开触点位于ADC1-CH1。 */
    BSP_ADS1278_CHANNEL_CONTACT2_NO, /* Note 55: 组2常开触点位于ADC1-CH3。 */
    BSP_ADS1278_CHANNEL_CONTACT3_NO, /* Note 56: 组3常开触点位于ADC1-CH5。 */
    BSP_ADS1278_CHANNEL_CONTACT4_NO  /* Note 57: 组4常开触点位于ADC1-CH7。 */
};

static const bsp_ads1278_channel_t s_contact_nc_channels[4] = {
    BSP_ADS1278_CHANNEL_CONTACT1_NC, /* Note 58: 组1常闭触点位于ADC1-CH2。 */
    BSP_ADS1278_CHANNEL_CONTACT2_NC, /* Note 59: 组2常闭触点位于ADC1-CH4。 */
    BSP_ADS1278_CHANNEL_CONTACT3_NC, /* Note 60: 组3常闭触点位于ADC1-CH6。 */
    BSP_ADS1278_CHANNEL_CONTACT4_NC  /* Note 61: 组4常闭触点位于ADC1-CH8。 */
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

/** @brief 双阈值比较器组合转换后的触点语义状态。 */
typedef enum
{
    APP_RELAY_CONTACT_STATE_TRANSITION = 0, /* 两路比较器处于阈值过渡区。 */
    APP_RELAY_CONTACT_STATE_CLOSED,         /* 两路比较器组合确认触点闭合。 */
    APP_RELAY_CONTACT_STATE_OPEN            /* 两路比较器组合确认触点断开。 */
} app_relay_contact_state_t;

/** @brief 单组触点在一次吸合或释放窗口内的三项时间。 */
typedef struct
{
    uint32_t break_us;              /* NMOS动作到原闭合触点首次断开的时间。 */
    uint32_t action_us;             /* NMOS动作到目标触点首次可靠闭合的时间。 */
    uint32_t bounce_us;             /* 目标触点首次闭合到最终稳定闭合的时间。 */
    uint32_t first_target_us;       /* 目标触点首次确认闭合的绝对窗口时间戳。 */
    uint32_t final_target_us;       /* 目标触点最后一次确认闭合的绝对窗口时间戳。 */
    uint32_t fault_flags;           /* 本组初态、顺序、稳定性和缓冲故障。 */
    uint8_t break_valid;            /* 原闭合触点已经确认断开。 */
    uint8_t action_valid;           /* 目标触点已经确认稳定闭合。 */
    uint8_t bounce_valid;           /* 已经形成可计算的首次和最终闭合时间。 */
} app_relay_test_group_timing_t;

/** @brief 一次吸合或释放窗口内4组触点的独立计算结果。 */
typedef struct
{
    app_relay_test_group_timing_t group[APP_RELAY_TEST_CONTACT_GROUP_COUNT];
    uint16_t initial_state_mask;    /* NMOS动作前16路比较器的同步初始状态。 */
    uint32_t command_us;            /* NMOS GPIO实际动作后的同源计数器时间。 */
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
static volatile uint32_t s_last_task_id; /* 保存最近完成任务号用于幂等应答。 */
static app_relay_test_result_handler_t s_result_handler; /* 当前指标输出回调。 */
static void *s_result_context; /* 注册回调时由使用方提供的透明上下文。 */
static app_relay_test_state_handler_t s_state_handler; /* 试验状态事件回调。 */
static void *s_state_context;
static app_relay_test_finished_handler_t s_finished_handler; /* 完成事件回调。 */
static void *s_finished_context;
static app_relay_test_config_t s_test_config; /* Qt最近一次完整下发的不可变配置快照。 */
static uint8_t s_test_config_valid; /* 1表示s_test_config已经完成结构校验。 */

/** @brief 多任务安全地把一条流程日志追加到USB虚拟串口。 */
static void app_relay_test_log(const char *format, ...)
{
    char line[256];      /* Note 70: 栈上定长缓冲限制单条日志最大长度。 */
    va_list arguments;   /* Note 71: 保存可变参数遍历状态。 */
    int length;          /* Note 72: 保存格式化所需或实际写入字符数。 */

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

/** @brief 返回指标中文名称，供当前串口接收器显示。 */
static const char *app_relay_test_metric_name(uint8_t item_bit)
{
    /* Note 79: 数组下标与协议itemBit保持一致，禁止在中间插入新指标。 */
    static const char *names[12] = {
        /* Note 80: bit0~bit4依次对应线圈功率、阻抗及三项步进电压。 */
        "线圈功率", "线圈阻抗", "吸合电压", "保持电压", "释放电压",
        /* Note 81: bit5~bit11依次对应接触电阻和六项动作时间。 */
        "接触电阻", "吸合时间", "释放时间", "吸合回跳", "吸合断开",
        "释放断开", "释放回跳"
    };
    /* Note 82: 非法位号返回固定文本，避免越界访问名称数组。 */
    return (item_bit < 12U) ? names[item_bit] : "未知指标";
}

/**
 * @brief 判断当前结果是否属于比较器边沿产生的时间指标。
 * @param item_bit app_relay_test_metric_t定义的指标位号。
 * @return 属于六项时间指标返回1，否则返回0。
 *
 * 时间指标会在app_relay_test_emit_timing()中按“每组一行”的格式统一打印。
 * 默认结果接收器不再重复打印单项时间结果，但注册给BACP的结果回调仍可收到
 * 每一组及四组最大值的完整结构化结果。
 */
static uint8_t app_relay_test_is_timing_metric(uint8_t item_bit)
{
    /* bit6~bit11连续对应吸合/释放时间、回跳和断开时间。 */
    return (uint8_t)((item_bit >= APP_RELAY_METRIC_PICKUP_TIME) &&
                     (item_bit <= APP_RELAY_METRIC_RELEASE_BOUNCE));
}

/**
 * @brief 把时间捕获故障位图转换为便于上板定位的中文摘要。
 * @param fault_flags 当前触点组累积的故障位图。
 * @return 固定生命周期的只读中文字符串。
 *
 * 一个触点组可能同时具有多个故障位。串口摘要显示优先级最高的原因，完整
 * 位图仍随日志和结构化结果输出，后续BACP上位机可逐位解析全部原因。
 */
static const char *app_relay_test_timing_fault_name(uint32_t fault_flags)
{
    /* 捕获模块不可用时，本轮没有可参与计算的边沿数据。 */
    if((fault_flags & APP_RELAY_TEST_FAULT_CAPTURE_UNAVAILABLE) != 0U) {
        return "捕获不可用";
    }
    /* 环形缓冲溢出意味着边沿序列不完整，所有时间均不可信。 */
    if((fault_flags & APP_RELAY_TEST_FAULT_EDGE_OVERFLOW) != 0U) {
        return "边沿缓冲溢出";
    }
    /* 动作前NC/NO状态与吸合或释放阶段预期不一致。 */
    if((fault_flags & APP_RELAY_TEST_FAULT_CONTACT_INITIAL_STATE) != 0U) {
        return "初始触点异常";
    }
    /* 捕获窗口结束时目标触点未持续稳定闭合。 */
    if((fault_flags & APP_RELAY_TEST_FAULT_CONTACT_NOT_STABLE) != 0U) {
        return "目标触点未稳定";
    }
    /* 目标触点先闭合、原触点后断开，不符合转换触点正常动作顺序。 */
    if((fault_flags & APP_RELAY_TEST_FAULT_CONTACT_SEQUENCE) != 0U) {
        return "触点时序异常";
    }
    /* 没有时间捕获故障。 */
    return "正常";
}

/** @brief 默认结果接收器：仅负责串口格式化，不参与任何指标计算。 */
static void app_relay_test_serial_result_handler(
    const app_relay_test_result_t *result,
    void *user_context)
{
    /* Note 83: 当前默认接收器不使用调用方上下文，显式转换用于消除告警。 */
    (void)user_context;
    /* 六项时间已按触点组组合打印，避免同一结果重复输出三次。 */
    if(app_relay_test_is_timing_metric(result->item_bit) != 0U) {
        return;
    }
    /* Note 84: 所有结果统一从此处格式化，后续切换BACP不会侵入计算函数。 */
    app_relay_test_log(
        "[试验指标] task=%lu mode=%u cycle=%u itemBit=%u(%s) channel=%u "
        "value=%ld unit=%u valid=%u fault=0x%08lX\r\n",
        (unsigned long)result->task_id,       /* Note 85: 输出任务流水号。 */
        (unsigned int)result->mode,
        (unsigned int)result->cycle_index,
        (unsigned int)result->item_bit,
        app_relay_test_metric_name(result->item_bit),
        (unsigned int)result->channel,
        (long)result->value,
        (unsigned int)result->unit,
        (unsigned int)result->valid,
        (unsigned long)result->fault_flags);  /* Note 86: 输出本指标故障位图。 */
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
    /* Note 87: 结果对象放在当前任务栈中，回调必须在返回前完成读取或复制。 */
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
    /* Note 97: 通过注册回调发布，算法层不感知串口和BACP传输细节。 */
    s_result_handler(&result, s_result_context);
}

/** @brief 统一发布试验状态事件；未注册回调时静默。 */
static void app_relay_test_emit_state(const app_relay_test_request_t *request,
                                      uint8_t state,
                                      uint8_t step_order,
                                      uint16_t cycle_index,
                                      uint16_t progress_permille)
{
    if(s_state_handler != NULL) {
        s_state_handler(request->task_id, request->mode, state, step_order,
                        cycle_index, progress_permille, s_state_context);
    }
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
        /* Note 102: 主动让出CPU，避免等待ADC时阻塞USB和网络任务。 */
        vTaskDelay(pdMS_TO_TICKS(100U));
    }
    /* Note 103: 超过等待上限后由上层执行安全关断。 */
    return 0U;
}

/** @brief 把一对高/低阈值比较器输出转换为触点语义状态。 */
static app_relay_contact_state_t app_relay_test_decode_contact_state(
    uint16_t state_mask,
    uint8_t first_bit)
{
    uint8_t pair_value = (uint8_t)((state_mask >> first_bit) & 0x3U);

    if(pair_value == APP_RELAY_TEST_CMP_PAIR_CLOSED_VALUE) {
        return APP_RELAY_CONTACT_STATE_CLOSED;
    }
    if(pair_value == APP_RELAY_TEST_CMP_PAIR_OPEN_VALUE) {
        return APP_RELAY_CONTACT_STATE_OPEN;
    }
    return APP_RELAY_CONTACT_STATE_TRANSITION;
}

/** @brief 返回某组NC或NO双比较器在16位状态中的掩码。 */
static uint16_t app_relay_test_pair_mask(uint32_t group, uint8_t select_no)
{
    uint8_t first_bit = (uint8_t)(group * 4U + ((select_no != 0U) ? 2U : 0U));
    return (uint16_t)(0x3UL << first_bit);
}

/** @brief 返回某组NC或NO双比较器的第一个逻辑位号。 */
static uint8_t app_relay_test_pair_first_bit(uint32_t group, uint8_t select_no)
{
    return (uint8_t)(group * 4U + ((select_no != 0U) ? 2U : 0U));
}

/**
 * @brief 停止捕获并按4组NC/NO状态机计算本阶段时间。
 * @param timing 本窗口计算结果和启动时保存的初态、命令时间。
 * @param is_pickup 非0表示吸合阶段；0表示释放阶段。
 */
static void app_relay_test_collect_capture(
    app_relay_test_timing_window_t *timing,
    uint8_t is_pickup)
{
    bsp_edge_capture_event_t event;
    uint16_t current_state = timing->initial_state_mask;
    uint32_t group;

    timing->end_us = bsp_edge_capture_timestamp_us();
    bsp_edge_capture_stop();
    timing->overflow_count = bsp_edge_capture_overflow_count();

    for(group = 0U; group < APP_RELAY_TEST_CONTACT_GROUP_COUNT; group++) {
        uint8_t source_is_no = (uint8_t)(is_pickup == 0U);
        uint8_t target_is_no = (uint8_t)(is_pickup != 0U);
        app_relay_contact_state_t source_state = app_relay_test_decode_contact_state(
            current_state, app_relay_test_pair_first_bit(group, source_is_no));
        app_relay_contact_state_t target_state = app_relay_test_decode_contact_state(
            current_state, app_relay_test_pair_first_bit(group, target_is_no));

        if((source_state != APP_RELAY_CONTACT_STATE_CLOSED) ||
           (target_state != APP_RELAY_CONTACT_STATE_OPEN)) {
            timing->group[group].fault_flags |=
                APP_RELAY_TEST_FAULT_CONTACT_INITIAL_STATE;
        }
        if(timing->overflow_count != 0U) {
            timing->group[group].fault_flags |= APP_RELAY_TEST_FAULT_EDGE_OVERFLOW;
        }
    }

    while(bsp_edge_capture_pop(&event) == BSP_EDGE_CAPTURE_OK) {
        if(event.timestamp_us < timing->command_us) {
            continue;
        }
        current_state = event.state_mask;
        for(group = 0U; group < APP_RELAY_TEST_CONTACT_GROUP_COUNT; group++) {
            uint8_t source_is_no = (uint8_t)(is_pickup == 0U);
            uint8_t target_is_no = (uint8_t)(is_pickup != 0U);
            uint16_t source_mask = app_relay_test_pair_mask(group, source_is_no);
            uint16_t target_mask = app_relay_test_pair_mask(group, target_is_no);
            app_relay_test_group_timing_t *group_timing = &timing->group[group];

            if((event.changed_mask & source_mask) != 0U) {
                app_relay_contact_state_t source_state =
                    app_relay_test_decode_contact_state(
                        event.state_mask,
                        app_relay_test_pair_first_bit(group, source_is_no));
                if((source_state == APP_RELAY_CONTACT_STATE_OPEN) &&
                   (group_timing->break_valid == 0U)) {
                    group_timing->break_us =
                        event.timestamp_us - timing->command_us;
                    group_timing->break_valid = 1U;
                }
            }

            if((event.changed_mask & target_mask) != 0U) {
                app_relay_contact_state_t target_state =
                    app_relay_test_decode_contact_state(
                        event.state_mask,
                        app_relay_test_pair_first_bit(group, target_is_no));
                if(target_state == APP_RELAY_CONTACT_STATE_CLOSED) {
                    if(group_timing->first_target_us == 0U) {
                        group_timing->first_target_us = event.timestamp_us;
                    }
                    group_timing->final_target_us = event.timestamp_us;
                }
            }
        }
    }

    for(group = 0U; group < APP_RELAY_TEST_CONTACT_GROUP_COUNT; group++) {
        uint8_t target_is_no = (uint8_t)(is_pickup != 0U);
        app_relay_test_group_timing_t *group_timing = &timing->group[group];
        app_relay_contact_state_t final_target_state =
            app_relay_test_decode_contact_state(
                current_state,
                app_relay_test_pair_first_bit(group, target_is_no));

        if((group_timing->final_target_us != 0U) &&
           (final_target_state == APP_RELAY_CONTACT_STATE_CLOSED) &&
           ((timing->end_us - group_timing->final_target_us) >=
            APP_RELAY_TEST_CONTACT_STABLE_US)) {
            /* 动作时间截止到目标触点首次闭合，不包含后续触点回跳。 */
            group_timing->action_us =
                group_timing->first_target_us - timing->command_us;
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
            (timing->command_us + group_timing->break_us))) {
            group_timing->fault_flags |= APP_RELAY_TEST_FAULT_CONTACT_SEQUENCE;
        }

        /* 捕获序列不完整、初态错误、未稳定或先合后断时，整组时间不得参与判定。 */
        if((group_timing->fault_flags &
            (APP_RELAY_TEST_FAULT_EDGE_OVERFLOW |
             APP_RELAY_TEST_FAULT_CONTACT_INITIAL_STATE |
             APP_RELAY_TEST_FAULT_CONTACT_NOT_STABLE |
             APP_RELAY_TEST_FAULT_CONTACT_SEQUENCE)) != 0U) {
            group_timing->break_valid = 0U;
            group_timing->action_valid = 0U;
            group_timing->bounce_valid = 0U;
        }
    }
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

        /*
         * 每组时间定义：
         * 1. 断开时间 = 原闭合触点首次确认断开时刻 - NMOS命令时刻；
         * 2. 动作时间 = 目标触点首次确认闭合时刻 - NMOS命令时刻；
         * 3. 回跳时间 = 目标触点最终稳定闭合时刻 - 首次闭合时刻。
         *
         * 日志同时保留us原始精度和xxx.xxx ms可读值。valid按“断开/动作/回跳”
         * 顺序显示，任一项为0时不得把对应时间零值用于合格判定。
         */
        app_relay_test_log(
            "[时间指标][%s][第%lu组] 断开=%luus(%lu.%03lums) "
            "动作=%luus(%lu.%03lums) 回跳=%luus(%lu.%03lums) "
            "有效=%u/%u/%u 故障=0x%08lX(%s)\r\n",
            (is_pickup != 0U) ? "吸合" : "释放",
            (unsigned long)(group + 1U),
            (unsigned long)group_timing->break_us,
            (unsigned long)(group_timing->break_us / 1000U),
            (unsigned long)(group_timing->break_us % 1000U),
            (unsigned long)group_timing->action_us,
            (unsigned long)(group_timing->action_us / 1000U),
            (unsigned long)(group_timing->action_us % 1000U),
            (unsigned long)group_timing->bounce_us,
            (unsigned long)(group_timing->bounce_us / 1000U),
            (unsigned long)(group_timing->bounce_us % 1000U),
            (unsigned int)group_timing->break_valid,
            (unsigned int)group_timing->action_valid,
            (unsigned int)group_timing->bounce_valid,
            (unsigned long)faults,
            app_relay_test_timing_fault_name(faults));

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

    /*
     * 整机统计采用四组最大值：任何一组动作偏慢都能反映在汇总值中。
     * 三个有效位只有在四组对应指标全部有效时才为1。
     */
    app_relay_test_log(
        "[时间汇总][%s][四组最大值] 断开=%luus(%lu.%03lums) "
        "动作=%luus(%lu.%03lums) 回跳=%luus(%lu.%03lums) "
        "有效=%u/%u/%u 故障=0x%08lX(%s)\r\n",
        (is_pickup != 0U) ? "吸合" : "释放",
        (unsigned long)break_max_us,
        (unsigned long)(break_max_us / 1000U),
        (unsigned long)(break_max_us % 1000U),
        (unsigned long)action_max_us,
        (unsigned long)(action_max_us / 1000U),
        (unsigned long)(action_max_us % 1000U),
        (unsigned long)bounce_max_us,
        (unsigned long)(bounce_max_us / 1000U),
        (unsigned long)(bounce_max_us % 1000U),
        (unsigned int)all_break_valid,
        (unsigned int)all_action_valid,
        (unsigned int)all_bounce_valid,
        (unsigned long)aggregate_faults,
        app_relay_test_timing_fault_name(aggregate_faults));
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

/**
 * @brief 同步读取4组当前闭合触点的压降和实际恒流，并发布接触电阻。
 * @param request 当前试验请求。
 * @param cycle 当前额定测试或老化轮次。
 * @param measure_no 0测量NC1~NC4，非0测量NO1~NO4。
 *
 * 本函数只计算当前机械状态下应闭合的一侧。断开侧不能把开路电压换算成
 * 接触电阻。通道映射直接使用bsp_ads1278_channel_t，避免手写CH编号倒序。
 */
static void app_relay_test_measure_contact_set(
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

    /* Note 143: 若没有ADS1278有效帧，四组结果全部标记为无效。 */
    if(bsp_ads1278_get_latest_frame(&frame) != BSP_ADS1278_OK) {
        /* Note 144: 逐组上报错误，使Qt能明确知道缺失的是哪些通道。 */
        for(group = 0U; group < 4U; group++) {
            app_relay_test_publish_result(
                request, cycle, APP_RELAY_METRIC_CONTACT_RESISTANCE,
                (uint8_t)contact_channels[group], APP_RELAY_UNIT_MILLIOHM,
                0U, 0, APP_RELAY_TEST_FAULT_ADS1278);
        }
        /* Note 145: 无采样帧时不能继续进行除法换算。 */
        return;
    }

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
        app_contact_measurement_t contact;
        /* Note 153: status保存接触电阻计算函数的返回状态。 */
        app_contact_status_t status;
        /* Note 154: fault_flags累积本组触点测量的故障原因。 */
        uint32_t fault_flags = 0U;
        /* Note 155: 默认结果无效，完整通过检查后才置1。 */
        uint8_t valid = 0U;
        /* Note 156: 对外发布单位为mΩ，初始值设为0。 */
        int32_t resistance_milliohm = 0;

        /* Note 157: 电流过小通常表示恒流源未接通，此时禁止计算接触电阻。 */
        if(current_ua < APP_RELAY_TEST_MIN_CONTACT_CURRENT_UA) {
            /* Note 158: 记录实际测试电流不足故障。 */
            fault_flags |= APP_RELAY_TEST_FAULT_CONTACT_CURRENT;
        } else {
            /* Note 159: 使用R=U/I计算接触电阻，内部精度为uΩ。 */
            status = app_contact_calculate((uint32_t)contact_channel,
                                           contact_adc_uv,
                                           current_ua,
                                           &contact);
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

        /* Note 164: 每组触点独立发布，channel明确指出NC/NO实际ADS通道。 */
        app_relay_test_publish_result(
            request, cycle, APP_RELAY_METRIC_CONTACT_RESISTANCE,
            (uint8_t)contact_channel, APP_RELAY_UNIT_MILLIOHM,
            valid, resistance_milliohm, fault_flags);
    }
}

/**
 * @brief 在同一微秒计数器时基内操作NMOS并保存命令时间。
 *
 * 短临界区保证读取时间戳与GPIO写入之间不会插入TIMER1采样中断，因此下一次
 * 记录到的比较器边沿必定位于命令时间之后。该临界区只包含寄存器访问，不包含
 * 延时、日志或队列操作。
 */
static bsp_relay_control_status_t app_relay_test_set_nmos_timed(
    bsp_relay_output_t state,
    app_relay_test_timing_window_t *timing,
    uint8_t capture_active)
{
    bsp_relay_control_status_t status;

    if(capture_active == 0U) {
        return bsp_relay_control_set_nmos(state);
    }

    taskENTER_CRITICAL();
    timing->command_us = bsp_edge_capture_timestamp_us();
    status = bsp_relay_control_set_nmos(state);
    taskEXIT_CRITICAL();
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

    /* 线圈未上电时继电器处于释放态，只测4组闭合的NC触点。 */
    if(bsp_relay_control_set_nmos(BSP_RELAY_OUTPUT_OPEN) != BSP_RELAY_CONTROL_OK) {
        /* Note 168: 无法确认线圈断电状态时终止本轮，避免误测NC。 */
        return 0U;
    }
    /* Note 169: 释放态的4组NC应闭合，此时读取NC接触电阻。 */
    app_relay_test_measure_contact_set(request, cycle, 0U);

    /* Note 170: 比较器可用时，在NMOS闭合之前开启吸合时间窗口。 */
    if(capture_ready != 0U) {
        if(bsp_edge_capture_start() == BSP_EDGE_CAPTURE_OK) {
            pickup.initial_state_mask = bsp_edge_capture_read_state();
            pickup_capture_active = 1U;
        }
    }
    /* Note 171: 闭合NMOS给线圈上电，继电器应从NC切换到NO。 */
    if(app_relay_test_set_nmos_timed(BSP_RELAY_OUTPUT_CLOSED,
                                     &pickup,
                                     pickup_capture_active) !=
       BSP_RELAY_CONTROL_OK) {
        /* Note 172: NMOS操作失败时停止已经打开的捕获窗口。 */
        if(bsp_edge_capture_is_active() != 0U) {
            bsp_edge_capture_stop();
        }
        /* Note 173: 返回失败，让老化循环停止并执行统一安全关断。 */
        return 0U;
    }
    /* Note 174: 等待继电器完成吸合和触点回跳。 */
    vTaskDelay(pdMS_TO_TICKS(APP_RELAY_TEST_ACTION_ON_MS));
    /* Note 175: 停止并汇总吸合阶段比较器事件。 */
    if(pickup_capture_active != 0U) {
        app_relay_test_collect_capture(&pickup, 1U);
    }

    /* Note 176: 使用AMC131M02最新有效值计算并发布线圈指标。 */
    if(app_coil_measure_get_latest(&measurement) != 0U) {
        /* Note 177: 发布线圈功率，单位mW。 */
        app_relay_test_publish_result(request, cycle, APP_RELAY_METRIC_COIL_POWER,
                                      APP_RELAY_RESULT_CHANNEL_GLOBAL,
                                      APP_RELAY_UNIT_MW, 1U,
                                      (int32_t)measurement.power_mw,
                                      measurement.fault_flags);
        /* Note 178: 发布线圈阻抗，单位mΩ。 */
        app_relay_test_publish_result(request, cycle,
                                      APP_RELAY_METRIC_COIL_RESISTANCE,
                                      APP_RELAY_RESULT_CHANNEL_GLOBAL,
                                      APP_RELAY_UNIT_MILLIOHM, 1U,
                                      (int32_t)measurement.resistance_milliohm,
                                      measurement.fault_flags);
        /* Note 179: 老化模式传入统计对象，额定模式传入NULL。 */
        if(statistics != NULL) {
            app_relay_test_update_statistics(statistics, &measurement);
        }
    } else {
        /*
         * 本轮线圈ADC没有有效值时仍上传功率和阻抗两项无效结果。
         * 这样Qt可以按cycle_index确认“本轮已执行但采样失败”，而不会把
         * 缺少记录误解为尚未执行或网络漏包。
         */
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
    app_relay_test_emit_timing(request, cycle, &pickup, 1U,
                               pickup_capture_active);

    /* 线圈稳定吸合后只测4组闭合的NO触点；NC此时为开路，不计算电阻。 */
    app_relay_test_measure_contact_set(request, cycle, 1U);

    /* Note 181: 在NMOS断开前打开释放时间捕获窗口。 */
    if(capture_ready != 0U) {
        if(bsp_edge_capture_start() == BSP_EDGE_CAPTURE_OK) {
            release.initial_state_mask = bsp_edge_capture_read_state();
            release_capture_active = 1U;
        }
    }
    /* Note 182: 断开NMOS使线圈掉电，触点应从NO恢复到NC。 */
    (void)app_relay_test_set_nmos_timed(BSP_RELAY_OUTPUT_OPEN,
                                        &release,
                                        release_capture_active);
    /* Note 183: 等待释放动作和触点回跳结束。 */
    vTaskDelay(pdMS_TO_TICKS(APP_RELAY_TEST_ACTION_OFF_MS));
    /* Note 184: 停止并汇总释放阶段比较器事件。 */
    if(release_capture_active != 0U) {
        app_relay_test_collect_capture(&release, 0U);
    }
    /* Note 185: 发布释放断开、释放时间和释放回跳三项时间。 */
    app_relay_test_emit_timing(request, cycle, &release, 0U,
                               release_capture_active);
    /* Note 186: 本轮闭合和断开动作均完成。 */
    return 1U;
}

/**
 * @brief 执行单向步进升压测试并输出吸合、保持、释放电压。
 *
 * NMOS在升压期间始终闭合：低电压时NC闭合，达到吸合阈值后切换为NO。
 * 捕获吸合后不执行步进降压，而是直接断开NMOS，在线圈自然衰减过程中
 * 记录触点恢复到NC时的实际线圈电压作为释放电压。
 */
static void app_relay_test_run_step_voltage(
    const app_relay_test_request_t *request,
    uint8_t capture_ready)
{
    /* Note 187: measurement在捕获到切换边沿时读取实际线圈电压。 */
    app_coil_measurement_t measurement;
    /* Note 188: event保存步进期间捕获到的第一个触点切换边沿。 */
    bsp_edge_capture_event_t event;
    /* Note 189: pickup_uv保存NC切换至NO时的实际线圈电压。 */
    int32_t pickup_uv = 0;
    /* Note 190: release_uv保存NMOS断开后NO恢复至NC时的实际线圈电压。 */
    int32_t release_uv = 0;
    /* Note 191: 默认吸合电压无效，捕获到边沿并读到ADC后才有效。 */
    uint8_t pickup_valid = 0U;
    /* Note 192: 默认释放电压无效，捕获到边沿并读到ADC后才有效。 */
    uint8_t release_valid = 0U;
    /* Note 193: target_mv在升压阶段表示Qt程控电源目标，在释放阶段复用为毫秒计数。 */
    uint32_t target_mv;

    /* Note 194: 在闭合NMOS之前打开吸合边沿捕获窗口。 */
    if(capture_ready != 0U) {
        (void)bsp_edge_capture_start();
    }
    /* Note 195: 步进升压全过程NMOS保持闭合，电压升高后继电器自动吸合。 */
    (void)bsp_relay_control_set_nmos(BSP_RELAY_OUTPUT_CLOSED);
    /* Note 196: 从起始电压到最大电压按固定步长单向升压。 */
    for(target_mv = APP_RELAY_TEST_STEP_START_MV;
        target_mv <= APP_RELAY_TEST_STEP_MAX_MV;
        target_mv += APP_RELAY_TEST_STEP_MV) {
        /* Note 197: 当前版本先打印目标值，后续由BACP通知Qt设置真实程控电源。 */
        app_relay_test_log("[步进试验] 模拟程控电源目标=%lumV\r\n",
                           (unsigned long)target_mv);
        /* Note 198: 每次调压后等待电源和线圈电压稳定。 */
        vTaskDelay(pdMS_TO_TICKS(APP_RELAY_TEST_STEP_STABLE_MS));
        /* Note 199: 首次捕获触点切换且ADC有效时确定吸合电压。 */
        if((capture_ready != 0U) && (pickup_valid == 0U) &&
           (bsp_edge_capture_pop(&event) == BSP_EDGE_CAPTURE_OK) &&
           (app_coil_measure_get_latest(&measurement) != 0U)) {
            /* Note 200: 使用AMC131M02实测线圈电压，不使用电源设定值代替。 */
            pickup_uv = measurement.coil_voltage_uv;
            /* Note 201: 标记吸合电压有效。 */
            pickup_valid = 1U;
            /* Note 202: 已完成吸合判定，退出单向升压循环。 */
            break;
        }
    }
    /* Note 203: 无论是否捕获吸合边沿，都关闭本阶段捕获窗口。 */
    if(bsp_edge_capture_is_active() != 0U) {
        bsp_edge_capture_stop();
    }

    /* NMOS断开后轮询释放边沿；该阶段不再向Qt请求任何降压步进。 */
    /* Note 204: 在NMOS断开之前打开释放边沿捕获窗口。 */
    if(capture_ready != 0U) {
        (void)bsp_edge_capture_start();
    }
    /* Note 205: 断开NMOS后线圈自然退磁，触点由NO恢复到NC。 */
    (void)bsp_relay_control_set_nmos(BSP_RELAY_OUTPUT_OPEN);
    /* Note 206: 最长按ACTION_OFF_MS逐毫秒等待释放边沿。 */
    for(target_mv = 0U; target_mv < APP_RELAY_TEST_ACTION_OFF_MS; target_mv++) {
        /* Note 207: 捕获释放边沿并取得同阶段最新线圈电压。 */
        if((capture_ready != 0U) &&
           (bsp_edge_capture_pop(&event) == BSP_EDGE_CAPTURE_OK) &&
           (app_coil_measure_get_latest(&measurement) != 0U)) {
            /* Note 208: 保存触点复位瞬间的实测线圈电压。 */
            release_uv = measurement.coil_voltage_uv;
            /* Note 209: 标记释放电压有效。 */
            release_valid = 1U;
            /* Note 210: 释放判定完成后提前结束等待。 */
            break;
        }
        /* Note 211: 1ms轮询间隔兼顾时间响应和FreeRTOS任务调度。 */
        vTaskDelay(pdMS_TO_TICKS(1U));
    }
    /* Note 212: 释放等待完成后关闭捕获窗口。 */
    if(bsp_edge_capture_is_active() != 0U) {
        bsp_edge_capture_stop();
    }

    /* Note 213: 发布吸合电压，物理单位为uV。 */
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
    /* Note 215: 保持电压按吸合与释放电压的区间中点计算。 */
    app_relay_test_publish_result(request, 1U,
                                  APP_RELAY_METRIC_HOLD_VOLTAGE,
                                  APP_RELAY_RESULT_CHANNEL_GLOBAL,
                                  APP_RELAY_UNIT_UV,
                                  (uint8_t)(pickup_valid && release_valid),
                                  (pickup_uv + release_uv) / 2, 0U);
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
    /* Note 219: cycle保存老化试验当前轮次。 */
    uint16_t cycle;
    uint16_t completed_cycles = 0U;
    /* 正式配置使用Qt案例轮次；单板联调仍使用固件默认5轮。 */
    uint16_t aging_cycles = APP_RELAY_TEST_AGING_CYCLES;

    if((s_test_config_valid != 0U) &&
       (s_test_config.task_id == request->task_id) &&
       (s_test_config.cycle_count != 0U)) {
        aging_cycles = s_test_config.cycle_count;
    }

    /* Note 220: 每项试验入口先强制断开K0和NMOS，建立确定的安全初态。 */
    bsp_relay_control_safe_off();
    /* Note 221: 输出任务起点，便于把后续串口指标关联到同一task_id。 */
    app_relay_test_log("[继电器试验] task=%lu mode=%u开始，程控电源临时等待%ums\r\n",
                       (unsigned long)request->task_id,
                       (unsigned int)request->mode,
                       (unsigned int)APP_RELAY_TEST_POWER_DELAY_MS);
    app_relay_test_emit_state(request, BUS_RELAY_STATE_LOAD_CONFIG, 1U, 0U, 0U);
    /* Note 222: 当前用固定延时模拟Qt将程控电源设置到目标电压并稳定。 */
    vTaskDelay(pdMS_TO_TICKS(APP_RELAY_TEST_POWER_DELAY_MS));
    app_relay_test_emit_state(request, BUS_RELAY_STATE_SAFETY_CHECK, 3U, 0U, 100U);
    /* Note 223: 线圈ADC没有有效数据时禁止闭合K0。 */
    if(app_relay_test_wait_coil_measurement(&measurement) == 0U) {
        /* Note 224: 记录终止原因后跳转统一清理出口。 */
        app_relay_test_log("[继电器试验] AMC131M02无有效采样，任务中止\r\n");
        goto cleanup;
    }
    /* Note 225: 闭合K0，把程控电源接入被测继电器线圈回路。 */
    if(bsp_relay_control_set_k0(BSP_RELAY_OUTPUT_CLOSED) != BSP_RELAY_CONTROL_OK) {
        /* Note 226: K0控制失败时不能继续操作NMOS。 */
        app_relay_test_log("[继电器试验] K0闭合失败，任务中止\r\n");
        goto cleanup;
    }

    /* Note 227: 初始化16路比较器统一时间基准和边沿队列。 */
    capture_status = bsp_edge_capture_init();
    /* Note 228: 捕获不可用时仍允许非时间指标测试，但时间结果会标为无效。 */
    if(capture_status != BSP_EDGE_CAPTURE_OK) {
        app_relay_test_log("[继电器试验] 比较器捕获未启用，状态=%d，时间类指标无效\r\n",
                           (int)capture_status);
    }
    app_relay_test_emit_state(request, BUS_RELAY_STATE_RUN_TEST, 6U, 1U, 300U);

    /* Note 229: 模式1执行NMOS持续闭合的单向步进升压流程。 */
    if(request->mode == APP_RELAY_TEST_MODE_STEP_VOLTAGE) {
        app_relay_test_run_step_voltage(request,
            (uint8_t)(capture_status == BSP_EDGE_CAPTURE_OK));
        completed_cycles = 1U;
    /* Note 230: 模式2在额定电压下仅执行一轮闭合与断开。 */
    } else if(request->mode == APP_RELAY_TEST_MODE_RATED) {
        (void)app_relay_test_run_cycle(request, 1U,
            (uint8_t)(capture_status == BSP_EDGE_CAPTURE_OK), NULL);
        completed_cycles = 1U;
    /* Note 231: 其余合法模式为老化试验，重复执行额定动作循环。 */
    } else {
        /* Note 232: 老化轮次从1开始，便于Qt直接显示当前进度。 */
        for(cycle = 1U; cycle <= aging_cycles; cycle++) {
            /* Note 233: 任一轮硬件操作失败时立即停止后续老化循环。 */
            if(app_relay_test_run_cycle(request, cycle,
                (uint8_t)(capture_status == BSP_EDGE_CAPTURE_OK), &statistics) == 0U) {
                break;
            }
            completed_cycles = cycle;
        }
        /* Note 234: 至少有一轮有效线圈数据时才计算平均值，避免除零。 */
        if(statistics.valid_count != 0U) {
            /* Note 235: 汇总输出最小值、整数平均值、最大值及故障轮次。 */
            app_relay_test_log(
                "[老化汇总] task=%lu 有效=%lu 故障=%lu "
                "P[min/avg/max]=%lu/%lu/%lumW R[min/avg/max]=%lu/%lu/%lumOhm\r\n",
                (unsigned long)request->task_id,
                (unsigned long)statistics.valid_count,
                (unsigned long)statistics.fault_count,
                (unsigned long)statistics.power_min_mw,
                (unsigned long)(statistics.power_sum_mw / statistics.valid_count),
                (unsigned long)statistics.power_max_mw,
                (unsigned long)statistics.resistance_min_milliohm,
                (unsigned long)(statistics.resistance_sum_milliohm / statistics.valid_count),
                (unsigned long)statistics.resistance_max_milliohm);
        }
    }

cleanup:
    app_relay_test_emit_state(request, BUS_RELAY_STATE_FINALIZE, 8U,
                              completed_cycles, 800U);
    /* Note 236: 无论正常结束还是goto异常退出，都先停止比较器捕获。 */
    if(bsp_edge_capture_is_active() != 0U) {
        bsp_edge_capture_stop();
    }
    /* Note 237: 最终强制断开NMOS和K0，防止任务退出后线圈持续带电。 */
    bsp_relay_control_safe_off();
    /* Note 238: 输出任务终点和安全状态确认。 */
    app_relay_test_log("[继电器试验] task=%lu mode=%u结束，NMOS和K0已断开\r\n",
                       (unsigned long)request->task_id,
                       (unsigned int)request->mode);
    app_relay_test_emit_state(request, BUS_RELAY_STATE_COMPLETED, 9U,
                              completed_cycles, 1000U);
    app_relay_test_emit_finished(request, BUS_RELAY_METRIC_RESULT_UNKNOWN,
                                 BUS_RELAY_STATE_COMPLETED, completed_cycles,
                                 0U, 0U, 0U);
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
    /* 启动时没有Qt配置快照；CRC=0仍可用于单板串口联调。 */
    (void)memset(&s_test_config, 0, sizeof(s_test_config));
    s_test_config_valid = 0U;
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
       (config->metric_count > 16U)) {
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
    taskEXIT_CRITICAL();
    return 1U;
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
    /* CRC非0表示正式Qt任务，必须匹配最近一次完整配置快照。 */
    if(config_crc32 != 0U) {
        if((s_test_config_valid == 0U) ||
           (s_test_config.task_id != task_id) ||
           (s_test_config.test_mode != mode) ||
           (s_test_config.config_crc32 != config_crc32)) {
            return APP_RELAY_TEST_SUBMIT_ERROR_CONFIG;
        }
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
    if(s_active_task_id != 0U) {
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
