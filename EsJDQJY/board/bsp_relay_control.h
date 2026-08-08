#ifndef BSP_RELAY_CONTROL_H
#define BSP_RELAY_CONTROL_H

/*
 * 继电器测试功率回路板级控制驱动。
 *
 * 原理图固定连接：
 * - PG10：MCU_RELAY_PG10，控制程控电源双刀双掷继电器K0；
 * - PG9 ：MCU_NMOS_PG9，控制被测继电器线圈回路NMOS。
 *
 * 两路信号均以低电平作为上电和故障安全状态。驱动对外只暴露“断开/闭合”
 * 语义，应用层不得直接操作PG9、PG10，避免业务代码依赖具体电平和引脚。
 */

#include "gd32h7xx.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 功能板固定引脚配置。该资源不属于可复用核心板，因此不放入bsp_core_board.h。 */
#define BSP_RELAY_CONTROL_GPIO_PORT             GPIOG
#define BSP_RELAY_CONTROL_GPIO_CLOCK            RCU_GPIOG
#define BSP_RELAY_CONTROL_K0_PIN                GPIO_PIN_10
#define BSP_RELAY_CONTROL_NMOS_PIN              GPIO_PIN_9

/* 原理图已确认：输出高电平闭合，输出低电平断开。 */
#define BSP_RELAY_CONTROL_ACTIVE_LEVEL          SET
#define BSP_RELAY_CONTROL_SAFE_LEVEL            RESET

typedef enum
{
    BSP_RELAY_OUTPUT_OPEN = 0,                  /* 功率器件断开，安全状态。 */
    BSP_RELAY_OUTPUT_CLOSED = 1                 /* 功率器件闭合，回路允许导通。 */
} bsp_relay_output_t;

typedef enum
{
    BSP_RELAY_CONTROL_OK = 0,
    BSP_RELAY_CONTROL_ERROR_ARGUMENT = -1,
    BSP_RELAY_CONTROL_ERROR_NOT_INITIALIZED = -2,
    BSP_RELAY_CONTROL_ERROR_SEQUENCE = -3       /* K0未闭合时禁止闭合NMOS。 */
} bsp_relay_control_status_t;

/**
 * @brief 初始化继电器功率回路控制GPIO。
 *
 * @details 初始化PG10(K0)和PG9(NMOS)，并在切换为输出模式前预装安全
 *          低电平，防止初始化瞬间产生高脉冲。本函数允许重复调用，每次
 *          调用都会将K0和NMOS恢复为断开状态。
 */
void bsp_relay_control_init(void);

/**
 * @brief 设置程控电源双刀双掷继电器K0的状态。
 *
 * @param state 目标状态，只允许传入BSP_RELAY_OUTPUT_OPEN或
 *              BSP_RELAY_OUTPUT_CLOSED。
 * @return BSP_RELAY_CONTROL_OK 设置成功。
 * @return BSP_RELAY_CONTROL_ERROR_ARGUMENT 参数非法。
 * @return BSP_RELAY_CONTROL_ERROR_NOT_INITIALIZED 驱动尚未初始化。
 *
 * @details 请求断开K0时，驱动会先断开NMOS，再断开K0，防止线圈仍导通时
 *          直接切换程控电源继电器。
 */
bsp_relay_control_status_t bsp_relay_control_set_k0(bsp_relay_output_t state);

/**
 * @brief 设置被测继电器线圈回路NMOS的状态。
 *
 * @param state 目标状态，只允许传入BSP_RELAY_OUTPUT_OPEN或
 *              BSP_RELAY_OUTPUT_CLOSED。
 * @return BSP_RELAY_CONTROL_OK 设置成功。
 * @return BSP_RELAY_CONTROL_ERROR_ARGUMENT 参数非法。
 * @return BSP_RELAY_CONTROL_ERROR_NOT_INITIALIZED 驱动尚未初始化。
 * @return BSP_RELAY_CONTROL_ERROR_SEQUENCE K0未闭合，拒绝闭合NMOS。
 *
 * @details 只有K0已经闭合时才允许闭合NMOS。顺序不满足时保持NMOS断开，
 *          防止日后闭合K0时线圈意外突然上电。
 */
bsp_relay_control_status_t bsp_relay_control_set_nmos(bsp_relay_output_t state);

/**
 * @brief 无条件关闭继电器测试功率回路。
 *
 * @details 固定按“NMOS断开、K0断开”的顺序执行。本接口允许在CPU异常、
 *          栈溢出和调度器不可用时调用，不使用延时、动态内存或RTOS接口；
 *          若GPIO尚未初始化，本函数会先完成安全GPIO初始化。
 */
void bsp_relay_control_safe_off(void);

/**
 * @brief 获取K0当前输出状态。
 *
 * @return BSP_RELAY_OUTPUT_OPEN K0断开或驱动尚未初始化。
 * @return BSP_RELAY_OUTPUT_CLOSED K0闭合。
 */
bsp_relay_output_t bsp_relay_control_get_k0(void);

/**
 * @brief 获取NMOS当前输出状态。
 *
 * @return BSP_RELAY_OUTPUT_OPEN NMOS断开或驱动尚未初始化。
 * @return BSP_RELAY_OUTPUT_CLOSED NMOS闭合。
 */
bsp_relay_output_t bsp_relay_control_get_nmos(void);

/**
 * @brief 查询继电器控制GPIO是否已经完成安全初始化。
 *
 * @return 0 GPIO尚未初始化。
 * @return 1 GPIO已经初始化，K0/NMOS接口可以使用。
 */
uint8_t bsp_relay_control_is_initialized(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_RELAY_CONTROL_H */
