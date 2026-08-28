#ifndef BSP_EDGE_CAPTURE_H
#define BSP_EDGE_CAPTURE_H

/*
 * 文件名称：bsp_edge_capture.h
 * 模块名称：继电器比较器硬件时间捕获驱动
 * 版本：V2.0
 * 说明：使用TIMER5同步启动7个2MHz捕获定时器，硬件记录16路触点比较器
 *       和1路线圈比较器边沿。三根已确认飞线将PH7、PB12、PD2分别并接至
 *       PH6、PH8、PG7，使原理图信号进入具备定时器输入捕获功能的引脚；
 *       原始三脚保持无上下拉高阻输入，避免输出争用。
 */

#include "gd32h7xx.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 已确认比较器电平及三根飞线，可启用硬件输入捕获。 */
#define BSP_EDGE_CAPTURE_CONFIG_INPUT_LEVEL_CONFIRMED  1U
/** @brief 当前600MHz系统时钟配置下，APB1/APB2定时器时钟均为300MHz。 */
#define BSP_EDGE_CAPTURE_CONFIG_TIMER_INPUT_HZ         300000000U
/** @brief 捕获计数频率2MHz，每个计数为0.5us。 */
#define BSP_EDGE_CAPTURE_CONFIG_COUNTER_HZ             2000000U
/** @brief 25ms动作窗口，小于16位计数器32.768ms回绕周期。
 *  2026-08-27由15ms加长：实测24V/605Ω大继电器吸合11.8ms+弹跳至约
 *  14ms，叠加1ms稳定确认后15ms窗口贴边，导致稳定组被判0x20未稳定。
 */
#define BSP_EDGE_CAPTURE_CONFIG_WINDOW_US              25000U
/** @brief 捕获中断优先级；捕获ISR不调用FreeRTOS接口。 */
#define BSP_EDGE_CAPTURE_CONFIG_IRQ_PRIORITY           5U
/** @brief 环形缓冲长度必须为2的整数次幂，实际最多保存255条事件。 */
#define BSP_EDGE_CAPTURE_EVENT_BUFFER_SIZE             256U
#define BSP_EDGE_CAPTURE_EVENT_BUFFER_MASK             \
    (BSP_EDGE_CAPTURE_EVENT_BUFFER_SIZE - 1U)

/** @brief 16路比较器逻辑位，顺序对应IDET_CMP1_1至IDET_CMP4_4。 */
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
/** @brief PH13线圈比较器诊断位，不作为正式动作时间零点。 */
#define BSP_EDGE_CAPTURE_COIL_CMP_BIT                  (1UL << 16U)

/** @brief 比较器硬件捕获接口返回状态。 */
typedef enum
{
    BSP_EDGE_CAPTURE_OK = 0,
    BSP_EDGE_CAPTURE_ERROR_ARGUMENT = -1,
    BSP_EDGE_CAPTURE_ERROR_NOT_INITIALIZED = -2,
    BSP_EDGE_CAPTURE_ERROR_ACTIVE = -3,
    BSP_EDGE_CAPTURE_ERROR_EMPTY = -4,
    BSP_EDGE_CAPTURE_ERROR_INPUT_LEVEL = -5,
    BSP_EDGE_CAPTURE_ERROR_CLOCK = -6,
    BSP_EDGE_CAPTURE_ERROR_MCH_CONFIG = -7
} bsp_edge_capture_status_t;

/** @brief 单次硬件边沿事件，时间统一换算为整数微秒。 */
typedef struct
{
    uint32_t timestamp_us;                     /**< 同步窗口起点后的边沿时刻。 */
    uint32_t timestamp_count;                  /**< CCR原始0.5us计数，用于跨Timer排序。 */
    uint32_t state_mask;                       /**< 边沿发生后的17路逻辑状态。 */
    uint32_t changed_mask;                     /**< 本事件对应的信号位。 */
    uint32_t rising_mask;                      /**< 低到高变化的信号位。 */
    uint32_t falling_mask;                     /**< 高到低变化的信号位。 */
} bsp_edge_capture_event_t;

/**
 * @brief 初始化17路GPIO、7个捕获定时器、TIMER5主定时器和TRIGSEL路由。
 * @return BSP_EDGE_CAPTURE_OK 初始化成功，其余值表示硬件配置失败。
 */
bsp_edge_capture_status_t bsp_edge_capture_init(void);

/**
 * @brief 清空旧事件并由TIMER5同步启动一次15ms硬件捕获窗口。
 * @return BSP_EDGE_CAPTURE_OK 启动成功；ACTIVE表示上个窗口尚未停止。
 */
bsp_edge_capture_status_t bsp_edge_capture_start(void);

/** @brief 停止7个捕获定时器，保留已经记录的事件。 */
void bsp_edge_capture_stop(void);

/**
 * @brief 在停止状态清空事件、时间戳和溢出诊断。
 * @return BSP_EDGE_CAPTURE_OK 清空成功；ACTIVE表示当前仍在捕获。
 */
bsp_edge_capture_status_t bsp_edge_capture_reset(void);

/**
 * @brief 读取最早的一条硬件边沿事件。
 * @param event 非空的事件接收地址。
 * @return BSP_EDGE_CAPTURE_OK 成功；EMPTY表示当前无事件。
 */
bsp_edge_capture_status_t bsp_edge_capture_pop(bsp_edge_capture_event_t *event);

/** @brief 读取17路比较器的当前逻辑状态位图。 */
uint32_t bsp_edge_capture_read_state(void);
/** @brief 返回尚未读取的事件数量。 */
uint16_t bsp_edge_capture_event_count(void);
/** @brief 返回环形缓冲溢出和定时器过捕获的累计次数。 */
uint32_t bsp_edge_capture_overflow_count(void);
/** @brief 返回同步窗口内当前时间；运行时读取TIMER0，停止后返回冻结值。 */
uint32_t bsp_edge_capture_timestamp_us(void);
/** @brief 返回捕获状态，1为运行，0为停止。 */
uint8_t bsp_edge_capture_is_active(void);

/**
 * @brief 处理指定捕获定时器的通道中断。
 * @param timer_periph TIMER0/2/4/7/30/41/42之一。
 * @details 仅读取捕获寄存器并写静态环形缓冲，不调用RTOS、日志或浮点接口。
 */
void bsp_edge_capture_timer_irq_handler(uint32_t timer_periph);

#ifdef __cplusplus
}
#endif

#endif /* BSP_EDGE_CAPTURE_H */
