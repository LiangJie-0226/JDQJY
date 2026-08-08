#ifndef SYSTICK_H                                                                     /* 定义系统节拍头文件的防重复包含宏。 */
#define SYSTICK_H                                                                     /* 打开系统节拍头文件的防重复包含宏。 */

#include <stdint.h>                                                                   /* 引入标准整型定义。 */

void systick_init(void);                                                              /* 声明系统节拍初始化函数。 */
uint32_t systick_get_ms(void);                                                        /* 声明读取毫秒节拍计数的函数。 */
void systick_delay_ms(uint32_t ms);                                                   /* 声明毫秒级忙等待延时函数。 */
void systick_increment(void);                                                         /* 声明在 SysTick 中断中调用的节拍累加函数。 */

/* 操作系统友好的延时：若 FreeRTOS 调度器已运行则调用 vTaskDelay 主动放弃 CPU；
   否则退化为 systick_delay_ms 忙等待。供驱动初始化代码统一使用。 */
void os_delay_ms(uint32_t ms);

#endif                                                                               /* 结束系统节拍头文件的防重复包含保护。 */
