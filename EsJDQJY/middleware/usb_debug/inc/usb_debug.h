#ifndef USB_DEBUG_H                                                                   /* 定义 USB 调试模块头文件的防重复包含宏。 */
#define USB_DEBUG_H                                                                   /* 打开 USB 调试模块头文件的防重复包含宏。 */

#include "drv_usb_core.h"                                                             /* 引入 USB 核心驱动类型定义。 */
#include "gd32h7xx.h"                                                                 /* 引入芯片寄存器定义。 */
#include <stdint.h>                                                                   /* 引入标准整型定义。 */

extern usb_core_driver g_usb_cdc_dev;                                                 /* 声明全局 USB CDC 设备驱动对象。 */

/* 函数说明：完成 USB 虚拟串口底层时钟、GPIO、中断和 CDC 类初始化。 */                 /* 用中文说明初始化函数职责。 */
/* 入参：无。 */                                                                      /* 说明无输入参数。 */
/* 出参：无。 */                                                                      /* 说明无输出参数。 */
/* 返回值：无；初始化结果通过 USB 设备枚举状态体现。 */                               /* 说明结果不靠返回值。 */
void usb_debug_init(void);                                                            /* 声明 USB 调试口初始化函数。 */

/* 函数说明：在主循环或任务中周期调用，维护 CDC 接收端点武装状态。 */                  /* 用中文说明轮询函数用途。 */
/* 入参：无。 */                                                                      /* 说明无输入参数。 */
/* 出参：无。 */                                                                      /* 说明无输出参数。 */
/* 返回值：无。 */                                                                    /* 说明无返回值。 */
void usb_debug_poll(void);                                                            /* 声明 USB 调试口轮询服务函数。 */
/** @brief 注册 USB 轮询任务中的接收回调，回调不得阻塞。 */
void usb_debug_set_receiver(void (*receiver)(const uint8_t *, uint16_t));
/** @brief 将完整协议帧加入日志发送队列，空间不足时不写入。 */
uint16_t usb_debug_write_frame(const uint8_t *data, uint16_t length);

/* 函数说明：向 PC 端虚拟串口发送一段数据。 */                                         /* 用中文说明发送接口用途。 */
/* 入参 `data`：指向待发送数据缓冲区首地址，函数不会修改该缓冲区内容。 */              /* 说明数据指针用途。 */
/* 入参 `length`：希望发送的字节数，单位为字节。 */                                   /* 说明发送长度单位。 */
/* 出参：无。 */                                                                      /* 说明无单独输出参数。 */
/* 返回值：返回本次成功提交给 USB 库的字节数；返回 `0` 表示 USB 尚未就绪或发送忙。 */  /* 说明返回值语义。 */
uint16_t usb_debug_write(const uint8_t *data, uint16_t length);                       /* 声明 USB 调试口发送函数。 */

/*
 * HardFault专用单包输出。该接口不使用FreeRTOS、printf和普通发送环形缓冲，
 * 仅用于异常处理器发送CFSR/HFSR/BFAR/PC，长度固定在一个CDC端点包内。
 */
void usb_debug_fault_report(uint32_t cfsr,
                            uint32_t hfsr,
                            uint32_t bfar,
                            uint32_t pc);

/* 函数说明：判断 USB 虚拟串口是否已经完成枚举并具备收发能力。 */                     /* 用中文说明状态查询接口用途。 */
/* 入参：无。 */                                                                      /* 说明无输入参数。 */
/* 出参：无。 */                                                                      /* 说明无输出参数。 */
/* 返回值：返回 `1` 表示 USB CDC 已经配置完成，返回 `0` 表示尚未就绪。 */              /* 说明返回值语义。 */
uint8_t usb_debug_ready(void);                                                        /* 声明 USB 调试口就绪状态查询函数。 */

/* 函数说明：供 `USBHS0_IRQHandler` 调用的中断转发封装。 */                            /* 用中文说明中断封装用途。 */
/* 入参：无。 */                                                                      /* 说明无输入参数。 */
/* 出参：无。 */                                                                      /* 说明无输出参数。 */
/* 返回值：无；中断处理结果由 USB 库内部状态机维护。 */                               /* 说明结果存储位置。 */
void usb_debug_irq_handler(void);                                                     /* 声明 USB 中断服务封装函数。 */

#endif                                                                               /* 结束 USB 调试模块头文件的防重复包含保护。 */
