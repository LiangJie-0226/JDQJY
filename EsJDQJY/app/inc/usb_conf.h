#ifndef USB_CONF_H                                                                    /* 定义 USB 配置头文件的防重复包含宏。 */
#define USB_CONF_H                                                                    /* 打开 USB 配置头文件的防重复包含宏。 */

#include "bsp_core_board.h"                                                         /* 引入核心板USB固定引脚配置。 */

#define USBD_CFG_MAX_NUM                 1U                                           /* 指定 USB 设备配置描述符数量为 1。 */
#define USBD_ITF_MAX_NUM                 1U                                           /* 指定 USB 设备接口数量为 1 组 CDC。 */
#define RX_FIFO_SIZE                     128U                                         /* 指定 USB 接收 FIFO 大小。 */
#define TX0_FIFO_SIZE                    64U                                          /* 指定端点 0 发送 FIFO 大小。 */
#define TX1_FIFO_SIZE                    64U                                          /* 指定数据 IN 端点发送 FIFO 大小。 */
#define TX2_FIFO_SIZE                    16U                                          /* 指定命令端点发送 FIFO 大小。 */
#define TX3_FIFO_SIZE                    0U                                           /* 保留未使用端点 3 发送 FIFO 大小。 */
#define TX4_FIFO_SIZE                    0U                                           /* 保留未使用端点 4 发送 FIFO 大小。 */
#define TX5_FIFO_SIZE                    0U                                           /* 保留未使用端点 5 发送 FIFO 大小。 */
#define TX6_FIFO_SIZE                    0U                                           /* 保留未使用端点 6 发送 FIFO 大小。 */
#define TX7_FIFO_SIZE                    0U                                           /* 保留未使用端点 7 发送 FIFO 大小。 */
#define USB_SOF_OUTPUT                   0U                                           /* 关闭 SOF 输出引脚功能。 */
#define USB_LOW_POWER                    0U                                           /* 关闭 USB 低功耗模式。 */
#define LPM_ENABLED                      0U                                           /* 关闭 USB LPM 支持。 */
#define CDC_DATA_IN_EP                   0x81U                                        /* 指定 CDC 数据上行端点地址。 */
#define CDC_DATA_OUT_EP                  0x01U                                        /* 指定 CDC 数据下行端点地址。 */
#define CDC_CMD_EP                       0x82U                                        /* 指定 CDC 命令端点地址。 */
#define CDC_COM_INTERFACE                0U                                           /* 指定 CDC 控制接口编号。 */
#define CDC_DATA_INTERFACE               1U                                           /* 指定 CDC 数据接口编号。 */
#define USB_CDC_CMD_PACKET_SIZE          8U                                           /* 指定 CDC 命令包长度。 */
#define USB_CDC_DATA_PACKET_SIZE         64U                                          /* 指定 CDC 数据包长度。 */
#define USBHS0_DM_GPIO_PORT              BSP_CORE_BOARD_USB_DM_PORT                         /* 将 USB DM 端口映射到核心板配置。 */
#define USBHS0_DM_GPIO_PIN               BSP_CORE_BOARD_USB_DM_PIN                          /* 将 USB DM 引脚映射到核心板配置。 */
#define USBHS0_DP_GPIO_PORT              BSP_CORE_BOARD_USB_DP_PORT                         /* 将 USB DP 端口映射到核心板配置。 */
#define USBHS0_DP_GPIO_PIN               BSP_CORE_BOARD_USB_DP_PIN                          /* 将 USB DP 引脚映射到核心板配置。 */
#define USBHS0_GPIO_AF                   BSP_CORE_BOARD_USB_GPIO_AF                          /* 将 USB 引脚复用编号映射到核心板配置。 */

#ifndef __packed                                                                     /* 如果编译器未定义 __packed 则进行补充。 */
#define __packed __attribute__((__packed__))                                         /* 为 GCC/ARMCLANG 定义紧凑结构体属性。 */
#endif                                                                               /* 结束 __packed 宏补充判断。 */

#ifndef __ALIGN_END                                                                  /* 如果编译器未定义 USB 库使用的尾部对齐宏则补充。 */
#define __ALIGN_END __attribute__((aligned(4U)))                                     /* 为 ARMCLANG 指定 4 字节尾部对齐属性。 */
#endif                                                                               /* 结束 __ALIGN_END 宏补充判断。 */

#ifndef __ALIGN_BEGIN                                                                /* 如果编译器未定义 USB 库使用的头部对齐宏则补充。 */
#define __ALIGN_BEGIN                                                                 /* 对 ARMCLANG 保持空定义即可满足库接口要求。 */
#endif                                                                               /* 结束 __ALIGN_BEGIN 宏补充判断。 */

#endif                                                                               /* 结束 USB 配置头文件的防重复包含保护。 */
