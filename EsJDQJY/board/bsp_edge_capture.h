#ifndef BSP_EDGE_CAPTURE_H
#define BSP_EDGE_CAPTURE_H

/*
 * 16路触点比较器同步边沿捕获驱动。
 *
 * 由于多路GPIO复用相同EXTI线号，无法为16路信号分别配置独立EXTI。本驱动
 * 使用TIMER1产生100kHz采样节拍，仅在模式2/模式3的动态动作窗口内同步读取
 * 所有比较器GPIO。检测到变化时，将时间戳和变化位图写入单生产者/单消费者
 * 环形缓冲；未变化的采样点不占用缓冲空间。10us时间分辨率能够覆盖继电器
 * 毫秒级动作和回跳测量，并避免原1MHz GPIO轮询中断饿死FreeRTOS系统tick。
 */

#include "gd32h7xx.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * 原理图H1后的U32/U33使用RS0108完成AVDD5V_2到IOVDD3V3电平转换，MCU侧
 * 为3.3V安全逻辑，因此允许初始化比较器GPIO。上板仍需用逻辑分析仪核对极性。
 */
#define BSP_EDGE_CAPTURE_CONFIG_INPUT_LEVEL_CONFIRMED  1U

/* TIMER1当前未被其他模块使用，固定作为比较器同步采样定时器。 */
#define BSP_EDGE_CAPTURE_CONFIG_TIMER                  TIMER1
#define BSP_EDGE_CAPTURE_CONFIG_TIMER_CLOCK            RCU_TIMER1
#define BSP_EDGE_CAPTURE_CONFIG_TIMER_IRQn             TIMER1_IRQn
#define BSP_EDGE_CAPTURE_CONFIG_TIMER_INPUT_HZ         300000000U
#define BSP_EDGE_CAPTURE_CONFIG_COUNTER_HZ             10000000U
#define BSP_EDGE_CAPTURE_CONFIG_SAMPLE_HZ              100000U
#define BSP_EDGE_CAPTURE_CONFIG_SAMPLE_PERIOD_US       \
    (1000000U / BSP_EDGE_CAPTURE_CONFIG_SAMPLE_HZ)
#define BSP_EDGE_CAPTURE_CONFIG_IRQ_PRIORITY           5U

/* 环形缓冲长度必须为2的整数次幂；实际可保存255条边沿事件。 */
#define BSP_EDGE_CAPTURE_EVENT_BUFFER_SIZE             256U
#define BSP_EDGE_CAPTURE_EVENT_BUFFER_MASK             (BSP_EDGE_CAPTURE_EVENT_BUFFER_SIZE - 1U)

/* 16路比较器的统一逻辑位，顺序严格对应原理图IDET_CMP1_1~IDET_CMP4_4。 */
#define BSP_EDGE_CAPTURE_CMP1_1_BIT                    (1UL << 0U)
#define BSP_EDGE_CAPTURE_CMP1_2_BIT                    (1UL << 1U)
#define BSP_EDGE_CAPTURE_CMP1_3_BIT                    (1UL << 2U)
#define BSP_EDGE_CAPTURE_CMP1_4_BIT                    (1UL << 3U)
#define BSP_EDGE_CAPTURE_CMP2_1_BIT                    (1UL << 4U)
#define BSP_EDGE_CAPTURE_CMP2_2_BIT                    (1UL << 5U)
#define BSP_EDGE_CAPTURE_CMP2_3_BIT                    (1UL << 6U)
#define BSP_EDGE_CAPTURE_CMP2_4_BIT                    (1UL << 7U)
#define BSP_EDGE_CAPTURE_CMP3_1_BIT                    (1UL << 8U)
#define BSP_EDGE_CAPTURE_CMP3_2_BIT                    (1UL << 9U)
#define BSP_EDGE_CAPTURE_CMP3_3_BIT                    (1UL << 10U)
#define BSP_EDGE_CAPTURE_CMP3_4_BIT                    (1UL << 11U)
#define BSP_EDGE_CAPTURE_CMP4_1_BIT                    (1UL << 12U)
#define BSP_EDGE_CAPTURE_CMP4_2_BIT                    (1UL << 13U)
#define BSP_EDGE_CAPTURE_CMP4_3_BIT                    (1UL << 14U)
#define BSP_EDGE_CAPTURE_CMP4_4_BIT                    (1UL << 15U)

typedef enum
{
    BSP_EDGE_CAPTURE_OK = 0,
    BSP_EDGE_CAPTURE_ERROR_ARGUMENT = -1,
    BSP_EDGE_CAPTURE_ERROR_NOT_INITIALIZED = -2,
    BSP_EDGE_CAPTURE_ERROR_ACTIVE = -3,
    BSP_EDGE_CAPTURE_ERROR_EMPTY = -4,
    BSP_EDGE_CAPTURE_ERROR_INPUT_LEVEL = -5,
    BSP_EDGE_CAPTURE_ERROR_CLOCK = -6
} bsp_edge_capture_status_t;

/** 单次GPIO状态变化事件；所有时间字段单位均为微秒。 */
typedef struct
{
    uint32_t timestamp_us;                     /* 从本次捕获启动开始累计的时间。 */
    uint16_t state_mask;                       /* 边沿发生后16路GPIO的完整状态。 */
    uint16_t changed_mask;                     /* 本采样点发生变化的通道。 */
    uint16_t rising_mask;                      /* 本采样点低电平变高电平的通道。 */
    uint16_t falling_mask;                     /* 本采样点高电平变低电平的通道。 */
} bsp_edge_capture_event_t;

/**
 * @brief 初始化16路比较器GPIO、TIMER1和边沿环形缓冲。
 *
 * @return BSP_EDGE_CAPTURE_OK 初始化成功。
 * @return BSP_EDGE_CAPTURE_ERROR_INPUT_LEVEL 比较器输入电平尚未确认。
 * @return BSP_EDGE_CAPTURE_ERROR_CLOCK 定时器时钟不能整分频为目标采样率。
 */
bsp_edge_capture_status_t bsp_edge_capture_init(void);

/**
 * @brief 开始一次新的动态边沿捕获窗口。
 *
 * @return BSP_EDGE_CAPTURE_OK 捕获已经启动。
 * @return BSP_EDGE_CAPTURE_ERROR_NOT_INITIALIZED 驱动尚未初始化。
 * @return BSP_EDGE_CAPTURE_ERROR_ACTIVE 上一次捕获仍在运行。
 *
 * @details 本函数清空旧事件、读取初始GPIO状态并把时间基准归零。调用方应在
 *          闭合或断开NMOS之前调用，以免遗漏第一个触点边沿。
 */
bsp_edge_capture_status_t bsp_edge_capture_start(void);

/**
 * @brief 停止当前动态边沿捕获窗口。
 *
 * @details 停止后缓冲中的已有事件仍可继续读取，不会被自动清除。
 */
void bsp_edge_capture_stop(void);

/**
 * @brief 清空边沿缓冲、溢出计数和微秒时间戳。
 *
 * @return BSP_EDGE_CAPTURE_OK 清空成功。
 * @return BSP_EDGE_CAPTURE_ERROR_ACTIVE 捕获运行中，拒绝清空。
 */
bsp_edge_capture_status_t bsp_edge_capture_reset(void);

/**
 * @brief 从环形缓冲读取最早的一条边沿事件。
 *
 * @param event 用于接收事件的非空指针。
 * @return BSP_EDGE_CAPTURE_OK 成功读取一条事件。
 * @return BSP_EDGE_CAPTURE_ERROR_ARGUMENT event为空。
 * @return BSP_EDGE_CAPTURE_ERROR_EMPTY 当前没有未读事件。
 */
bsp_edge_capture_status_t bsp_edge_capture_pop(bsp_edge_capture_event_t *event);

/**
 * @brief 读取当前16路比较器原始GPIO状态。
 *
 * @return 16位原始状态掩码；位定义为BSP_EDGE_CAPTURE_CMPx_x_BIT。
 */
uint16_t bsp_edge_capture_read_state(void);

/** @brief 返回环形缓冲中尚未读取的边沿事件数量。 */
uint16_t bsp_edge_capture_event_count(void);

/** @brief 返回本次捕获因缓冲已满而丢弃的事件数量。 */
uint32_t bsp_edge_capture_overflow_count(void);

/** @brief 返回从本次捕获启动开始累计的微秒时间。 */
uint32_t bsp_edge_capture_timestamp_us(void);

/** @brief 返回捕获窗口是否正在运行，1表示运行，0表示停止。 */
uint8_t bsp_edge_capture_is_active(void);

/**
 * @brief TIMER1中断的BSP处理入口。
 *
 * @details 由TIMER1_IRQHandler调用；只完成GPIO快照、变化检测和环形缓冲
 *          写入，不调用RTOS、日志、浮点和存储接口。
 */
void bsp_edge_capture_timer_irq_handler(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_EDGE_CAPTURE_H */
