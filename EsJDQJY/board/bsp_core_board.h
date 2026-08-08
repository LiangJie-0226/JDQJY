#ifndef BSP_CORE_BOARD_H
#define BSP_CORE_BOARD_H

/*
 * GD32H759核心板固定资源定义与统一初始化接口。
 *
 * 本文件只描述在不同产品项目中保持不变的核心板资源：运行/错误指示灯、
 * USB虚拟串口引脚、板载YT8512H复位脚以及板载存储器启动策略。ADS1278、
 * AMC131M02、继电器控制等功能板资源不得加入本文件。
 *
 * 依赖规则：应用层可以包含本文件；board层不得包含任何app_*头文件。
 */

#include "gd32h7xx.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 状态指示灯：原理图中PD6/PD7经限流电阻和LED接地，高电平点亮。 */
#define BSP_CORE_BOARD_RUN_LED_PORT             GPIOD
#define BSP_CORE_BOARD_RUN_LED_PIN              GPIO_PIN_6
#define BSP_CORE_BOARD_RUN_LED_CLOCK            RCU_GPIOD
#define BSP_CORE_BOARD_ERROR_LED_PORT           GPIOD
#define BSP_CORE_BOARD_ERROR_LED_PIN            GPIO_PIN_7
#define BSP_CORE_BOARD_ERROR_LED_CLOCK          RCU_GPIOD
#define BSP_CORE_BOARD_LED_ACTIVE_LEVEL         SET
#define BSP_CORE_BOARD_LED_INACTIVE_LEVEL       RESET

/* USBHS0虚拟串口固定引脚。 */
#define BSP_CORE_BOARD_USB_DM_PORT              GPIOB
#define BSP_CORE_BOARD_USB_DM_PIN               GPIO_PIN_14
#define BSP_CORE_BOARD_USB_DP_PORT              GPIOB
#define BSP_CORE_BOARD_USB_DP_PIN               GPIO_PIN_15
#define BSP_CORE_BOARD_USB_GPIO_AF              GPIO_AF_10

/* 板载RMII PHY复位脚：YT8512H PHYRSTB连接PA3。 */
#define BSP_CORE_BOARD_PHY_RESET_PORT           GPIOA
#define BSP_CORE_BOARD_PHY_RESET_PIN            GPIO_PIN_3
#define BSP_CORE_BOARD_PHY_RESET_CLOCK          RCU_GPIOA

/* PHY型号标识。核心板硬件固定使用YT8512H。 */
#define BSP_CORE_BOARD_PHY_DP83848              0U
#define BSP_CORE_BOARD_PHY_LAN8720              1U
#define BSP_CORE_BOARD_PHY_RTL8211              2U
#define BSP_CORE_BOARD_PHY_IP101G               3U
#define BSP_CORE_BOARD_PHY_FORCE_100M_FULL      4U
#define BSP_CORE_BOARD_PHY_KSZ8873              5U
#define BSP_CORE_BOARD_PHY_YT8512H              6U
#define BSP_CORE_BOARD_PHY_MODEL                BSP_CORE_BOARD_PHY_YT8512H

/*
 * 启动功能开关。默认初始化全部板载存储器；新项目如暂不使用某个器件，可在
 * Keil工程预定义宏中覆盖为0，无需修改核心板源码或main.c。
 */
#ifndef BSP_CORE_BOARD_CODE_FLASH_INIT_ENABLE
#define BSP_CORE_BOARD_CODE_FLASH_INIT_ENABLE   1U
#endif
#ifndef BSP_CORE_BOARD_DATA_FLASH_INIT_ENABLE
#define BSP_CORE_BOARD_DATA_FLASH_INIT_ENABLE   1U
#endif
#ifndef BSP_CORE_BOARD_SDRAM_INIT_ENABLE
#define BSP_CORE_BOARD_SDRAM_INIT_ENABLE        1U
#endif

#define BSP_ARRAY_SIZE(array_)                  (sizeof(array_) / sizeof((array_)[0]))

/* 在开启Cache前配置固定MPU区域，然后开启I-Cache、D-Cache和FPU访问。 */
void bsp_core_board_early_init(void);

/* 初始化LED、SDRAM、Code Flash和Data Flash；单个器件失败不阻塞系统启动。 */
void bsp_core_board_init(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_CORE_BOARD_H */
