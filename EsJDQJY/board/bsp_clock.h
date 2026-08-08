#ifndef BSP_CLOCK_H
#define BSP_CLOCK_H

/*
 * 核心板固定时钟参数。
 * 主晶振、低速晶振和RMII参考时钟均由核心板原理图决定，不属于产品应用配置。
 */

#include <stdint.h>

#define BSP_CLOCK_HXTAL_VALUE                   ((uint32_t)25000000U)
#define BSP_CLOCK_LXTAL_VALUE                   ((uint32_t)32768U)
#define BSP_CLOCK_SYSTEM_CORE_HZ                ((uint32_t)600000000U)
#define BSP_CLOCK_AHB_HZ                        ((uint32_t)300000000U)
#define BSP_CLOCK_SYSTEM_SELECT_PLL0_HXTAL_600M 1U

/* 在芯片头文件定义默认值之前覆盖晶振参数。 */
#ifndef HXTAL_VALUE
#define HXTAL_VALUE                             BSP_CLOCK_HXTAL_VALUE
#endif
#ifndef LXTAL_VALUE
#define LXTAL_VALUE                             BSP_CLOCK_LXTAL_VALUE
#endif

#define BSP_CLOCK_RMII_PHY_ADDRESS              ((uint16_t)0U)
#define BSP_CLOCK_RMII_PHY_PROVIDES_REF_CLK     1U
#define BSP_CLOCK_RMII_MCU_OUTPUT_REF_CLK       0U
#define BSP_CLOCK_RMII_REF_CLK_HZ               ((uint32_t)50000000U)
#define BSP_CLOCK_RMII_MCU_REF_CLK_SOURCE       RCU_CKOUT0SRC_PLL0P
#define BSP_CLOCK_RMII_MCU_REF_CLK_DIV          RCU_CKOUT0_DIV12

#endif /* BSP_CLOCK_H */
