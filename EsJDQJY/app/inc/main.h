#ifndef APP_MAIN_H                                                                   /* 定义应用主头文件的防重复包含宏。 */
#define APP_MAIN_H                                                                   /* 打开应用主头文件的防重复包含宏。 */

#include <stdint.h>                                                                   /* 引入固定宽度整数类型。 */

void time_update(void);                                                              /* 声明系统时基更新函数供底层与协议栈调用。 */
void delay_10ms(uint32_t ncount);                                                    /* 声明兼容官方例程的 10ms 延时函数。 */

#endif                                                                               /* 结束应用主头文件的防重复包含保护。 */
