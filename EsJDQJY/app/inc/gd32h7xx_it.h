#ifndef GD32H7XX_IT_H                                                                 /* 定义中断头文件的防重复包含宏。 */
#define GD32H7XX_IT_H                                                                 /* 打开中断头文件的防重复包含宏。 */

void NMI_Handler(void);                                                               /* 声明不可屏蔽中断处理函数。 */
void HardFault_Handler(void);                                                         /* 声明硬件错误中断处理函数。 */
void MemManage_Handler(void);                                                         /* 声明存储器管理错误中断处理函数。 */
void BusFault_Handler(void);                                                          /* 声明总线错误中断处理函数。 */
void UsageFault_Handler(void);                                                        /* 声明用法错误中断处理函数。 */
void SVC_Handler(void);                                                               /* 声明 SVC 中断处理函数。 */
void DebugMon_Handler(void);                                                          /* 声明调试监控中断处理函数。 */
void PendSV_Handler(void);                                                            /* 声明 PendSV 中断处理函数。 */
void SysTick_Handler(void);                                                           /* 声明 SysTick 中断处理函数。 */
void USBHS0_IRQHandler(void);                                                         /* 声明 USBHS0 全局中断处理函数。 */
void EXTI10_15_IRQHandler(void);                                                      /* 声明PE15/DRDY外部中断处理函数。 */
void DMA0_Channel3_IRQHandler(void);                                                  /* 声明SPI1 RX DMA完成中断处理函数。 */
void EXTI4_IRQHandler(void);                                                          /* 声明PD4/AMC131M02 DRDY中断。 */
void DMA1_Channel1_IRQHandler(void);                                                  /* 声明SPI0 RX DMA完成中断。 */
void TIMER0_Channel_IRQHandler(void);                                                /* 声明TIMER0比较器输入捕获中断。 */
void TIMER2_IRQHandler(void);                                                        /* 声明TIMER2比较器输入捕获中断。 */
void TIMER4_IRQHandler(void);                                                        /* 声明TIMER4比较器输入捕获中断。 */
void TIMER7_Channel_IRQHandler(void);                                                /* 声明TIMER7比较器与线圈输入捕获中断。 */
void TIMER30_IRQHandler(void);                                                       /* 声明TIMER30比较器输入捕获中断。 */
void TIMER41_IRQHandler(void);                                                       /* 声明TIMER41比较器输入捕获中断。 */
void TIMER42_IRQHandler(void);                                                       /* 声明TIMER42比较器输入捕获中断。 */
void ENET0_IRQHandler(void);                                                          /* 声明 ENET0 全局中断处理函数。 */

#endif                                                                               /* 结束中断头文件的防重复包含保护。 */
