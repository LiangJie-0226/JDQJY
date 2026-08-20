#ifndef BSP_ENET_CONFIG_H
#define BSP_ENET_CONFIG_H

/*
 * 核心板ENET0/RMII编译配置。
 * 这里只保存MAC实例、PHY接口模式和默认本地MAC地址；IP、网关、远端服务器等
 * 产品网络策略仍由app_net.h维护。
 */

#include "bsp_core_board.h"
#include "bsp_clock.h"

/*
 * 当前核心板只连接ENET0 RMII。这里保留编译期互锁而不提供ENET1运行路径，
 * 防止后续工程宏误配置后再次占用PH9等与ADS1278共用的板级资源。
 */
#ifdef USE_ENET1
#error "Current hardware is wired to ENET0 RMII; USE_ENET1 is forbidden"
#endif

/* 当前原理图连接的是ENET0 RMII。 */
#ifndef USE_ENET0
#define USE_ENET0
#endif
#ifndef RMII_MODE
#define RMII_MODE
#endif

/*
 * 阶段1/2联调期间保持0，使用netconf_poll()轮询收包。
 * 后续只能在DMA描述符链建立完成后启用中断，禁止在enet_system_setup()中提前启用。
 */
#define BSP_ENET_INTERRUPT_ENABLE               0U
#if (BSP_ENET_INTERRUPT_ENABLE != 0U)
#define USE_ENET_INTERRUPT
#endif

/*
 * 按GD32参考工程执行完整初始化顺序：先通过enet_deinit()进行RCU硬复位，
 * 再执行enet_software_reset()复位MAC/DMA内部状态。此前跳过软件复位是
 * 调试错误ENET1路径时的临时措施，当前恢复原理图对应的ENET0后不再保留。
 */
#define BSP_ENET_SKIP_SOFTWARE_RESET            0U

/* 应用和板级代码统一通过该宏访问固定的ENET0 MAC。 */
#define BSP_ENET_INSTANCE                       ENET0

/* 本地管理MAC。批量产品应由唯一序列号派生或从生产数据区读取。 */
#define BSP_ENET_MAC0                           0x02U
#define BSP_ENET_MAC1                           0x12U
#define BSP_ENET_MAC2                           0x34U
#define BSP_ENET_MAC3                           0x56U
#define BSP_ENET_MAC4                           0x78U
#define BSP_ENET_MAC5                           0x9AU

#endif /* BSP_ENET_CONFIG_H */
