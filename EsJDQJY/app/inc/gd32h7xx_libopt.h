#ifndef GD32H7XX_LIBOPT_H                                                            /* 定义 GD32H7xx 外设可选库聚合头文件防重复包含宏。 */
#define GD32H7XX_LIBOPT_H                                                            /* 打开 GD32H7xx 外设可选库聚合头文件防重复包含宏。 */

#include "gd32h7xx_adc.h"                                                            /* 引入 ADC 外设驱动头文件。 */
#include "gd32h7xx_axiim.h"                                                          /* 引入 AXIIM 外设驱动头文件。 */
#include "gd32h7xx_can.h"                                                            /* 引入 CAN 外设驱动头文件。 */
#include "gd32h7xx_cau.h"                                                            /* 引入 CAU 加密外设驱动头文件。 */
#include "gd32h7xx_cmp.h"                                                            /* 引入 CMP 比较器外设驱动头文件。 */
#include "gd32h7xx_cpdm.h"                                                           /* 引入 CPDM 外设驱动头文件。 */
#include "gd32h7xx_crc.h"                                                            /* 引入 CRC 外设驱动头文件。 */
#include "gd32h7xx_ctc.h"                                                            /* 引入 CTC 时钟修正外设驱动头文件。 */
#include "gd32h7xx_dac.h"                                                            /* 引入 DAC 外设驱动头文件。 */
#include "gd32h7xx_dbg.h"                                                            /* 引入 DBG 调试外设驱动头文件。 */
#include "gd32h7xx_dci.h"                                                            /* 引入 DCI 摄像头接口外设驱动头文件。 */
#include "gd32h7xx_dma.h"                                                            /* 引入 DMA 外设驱动头文件。 */
#include "gd32h7xx_edout.h"                                                          /* 引入 EDOUT 外设驱动头文件。 */
#include "gd32h7xx_efuse.h"                                                          /* 引入 EFUSE 外设驱动头文件。 */
#include "gd32h7xx_enet.h"                                                           /* 引入 ENET 外设驱动头文件。 */
#include "gd32h7xx_exmc.h"                                                           /* 引入 EXMC 外设驱动头文件。 */
#include "gd32h7xx_exti.h"                                                           /* 引入 EXTI 外部中断外设驱动头文件。 */
#include "gd32h7xx_fac.h"                                                            /* 引入 FAC 外设驱动头文件。 */
#include "gd32h7xx_fmc.h"                                                            /* 引入 FMC Flash 控制器驱动头文件。 */
#include "gd32h7xx_fwdgt.h"                                                          /* 引入 FWDGT 看门狗外设驱动头文件。 */
#include "gd32h7xx_gpio.h"                                                           /* 引入 GPIO 外设驱动头文件。 */
#include "gd32h7xx_hau.h"                                                            /* 引入 HAU 哈希外设驱动头文件。 */
#include "gd32h7xx_hpdf.h"                                                           /* 引入 HPDF 外设驱动头文件。 */
#include "gd32h7xx_hwsem.h"                                                          /* 引入硬件信号量外设驱动头文件。 */
#include "gd32h7xx_i2c.h"                                                            /* 引入 I2C 外设驱动头文件。 */
#include "gd32h7xx_ipa.h"                                                            /* 引入 IPA 图像处理外设驱动头文件。 */
#include "gd32h7xx_lpdts.h"                                                          /* 引入 LPDTS 外设驱动头文件。 */
#include "gd32h7xx_mdio.h"                                                           /* 引入 MDIO 外设驱动头文件。 */
#include "gd32h7xx_mdma.h"                                                           /* 引入 MDMA 外设驱动头文件。 */
#include "gd32h7xx_misc.h"                                                           /* 引入 MISC 中断辅助驱动头文件。 */
#include "gd32h7xx_ospi.h"                                                           /* 引入 OSPI 外设驱动头文件。 */
#include "gd32h7xx_ospim.h"                                                          /* 引入 OSPIM 外设驱动头文件。 */
#include "gd32h7xx_pmu.h"                                                            /* 引入 PMU 电源管理外设驱动头文件。 */
#include "gd32h7xx_rameccmu.h"                                                       /* 引入 RAMECCMU 外设驱动头文件。 */
#include "gd32h7xx_rcu.h"                                                            /* 引入 RCU 时钟复位外设驱动头文件。 */
#include "gd32h7xx_rspdif.h"                                                         /* 引入 RSPDIF 外设驱动头文件。 */
#include "gd32h7xx_rtc.h"                                                            /* 引入 RTC 外设驱动头文件。 */
#include "gd32h7xx_rtdec.h"                                                          /* 引入 RTDEC 外设驱动头文件。 */
#include "gd32h7xx_sai.h"                                                            /* 引入 SAI 外设驱动头文件。 */
#include "gd32h7xx_sdio.h"                                                           /* 引入 SDIO 外设驱动头文件。 */
#include "gd32h7xx_spi.h"                                                            /* 引入 SPI 外设驱动头文件。 */
#include "gd32h7xx_syscfg.h"                                                         /* 引入 SYSCFG 系统配置外设驱动头文件。 */
#include "gd32h7xx_timer.h"                                                          /* 引入 TIMER 定时器外设驱动头文件。 */
#include "gd32h7xx_tli.h"                                                            /* 引入 TLI 显示外设驱动头文件。 */
#include "gd32h7xx_tmu.h"                                                            /* 引入 TMU 外设驱动头文件。 */
#include "gd32h7xx_trigsel.h"                                                        /* 引入 TRIGSEL 触发选择外设驱动头文件。 */
#include "gd32h7xx_trng.h"                                                           /* 引入 TRNG 真随机数外设驱动头文件。 */
#include "gd32h7xx_usart.h"                                                          /* 引入 USART 外设驱动头文件。 */
#include "gd32h7xx_vref.h"                                                           /* 引入 VREF 外设驱动头文件。 */
#include "gd32h7xx_wwdgt.h"                                                          /* 引入 WWDGT 窗口看门狗外设驱动头文件。 */

#endif                                                                               /* 结束 GD32H7xx 外设可选库聚合头文件防重复包含保护。 */
