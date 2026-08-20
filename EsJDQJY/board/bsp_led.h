#ifndef BSP_LED_H                                                                     /* 定义 LED 板级驱动头文件的防重复包含宏。 */
#define BSP_LED_H                                                                     /* 打开 LED 板级驱动头文件的防重复包含宏。 */

#include <stdint.h>                                                                   /* 引入固定宽度整数类型，供灯电平查询接口使用。 */

void bsp_led_init(void);                                                              /* 初始化运行灯和错误灯。 */
void bsp_led_run_on(void);                                                            /* 点亮运行灯。 */
void bsp_led_run_off(void);                                                           /* 熄灭运行灯。 */
void bsp_led_run_toggle(void);                                                        /* 翻转运行灯。 */
uint8_t bsp_led_run_level(void);                                                      /* 读取PD6运行灯引脚的当前实际电平：0=低，1=高。 */
void bsp_led_error_on(void);                                                          /* 点亮错误灯。 */
void bsp_led_error_off(void);                                                         /* 熄灭错误灯。 */
void bsp_led_error_toggle(void);                                                      /* 翻转错误灯。 */

#endif                                                                               /* 结束 LED 板级驱动头文件的防重复包含保护。 */
