#include "systick.h"                                                                  /* 引入系统节拍头文件。 */
#include "main.h"                                                                     /* 引入兼容官方例程的主头文件。 */
#include "gd32h7xx.h"                                                                 /* 引入芯片系统与寄存器定义。 */
#include "FreeRTOS.h"                                                                 /* 引入 FreeRTOS 核心头文件以检测调度器状态。 */
#include "task.h"                                                                     /* 引入 FreeRTOS 任务接口以使用 vTaskDelay。 */

static volatile uint32_t g_systick_ms = 0U;                                           /* 定义全局毫秒节拍计数变量。 */

void systick_init(void)                                                               /* 实现系统节拍初始化函数。 */
{                                                                                    /* 打开系统节拍初始化函数体。 */
    SysTick_Config(SystemCoreClock / 1000U);                                          /* 配置 SysTick 每 1ms 产生一次中断。 */
}                                                                                    /* 结束系统节拍初始化函数体。 */

uint32_t systick_get_ms(void)                                                         /* 实现读取毫秒节拍计数的函数。 */
{                                                                                    /* 打开读取毫秒节拍计数函数体。 */
    return g_systick_ms;                                                              /* 返回当前累计的毫秒节拍值。 */
}                                                                                    /* 结束读取毫秒节拍计数函数体。 */

void systick_delay_ms(uint32_t ms)                                                    /* 实现毫秒级忙等待延时函数。 */
{                                                                                    /* 打开毫秒级忙等待延时函数体。 */
    uint32_t start = systick_get_ms();                                                /* 记录延时起始时刻的毫秒节拍。 */
    while((systick_get_ms() - start) < ms)                                            /* 持续等待直到目标毫秒数到达。 */
    {                                                                                /* 打开忙等待循环体。 */
    }                                                                                /* 结束忙等待循环体。 */
}                                                                                    /* 结束毫秒级忙等待延时函数体。 */

void systick_increment(void)                                                          /* 实现在 SysTick 中断中调用的节拍累加函数。 */
{                                                                                    /* 打开节拍累加函数体。 */
    g_systick_ms++;                                                                   /* 将全局毫秒节拍计数加 1。 */
    time_update();                                                                    /* 同步调用兼容官方示例的时间更新接口。 */
}                                                                                    /* 结束节拍累加函数体。 */

void os_delay_ms(uint32_t ms)                                                         /* 实现操作系统友好的毫秒延时函数。 */
{                                                                                    /* 打开操作系统友好延时函数体。 */
    if(xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)                             /* 判断 FreeRTOS 调度器是否已启动。 */
    {                                                                                /* 打开调度器已运行分支。 */
        vTaskDelay(pdMS_TO_TICKS(ms));                                                /* 使用 FreeRTOS 阻塞延时主动放弃 CPU。 */
    }                                                                                 /* 结束调度器已运行分支。 */
    else                                                                              /* 调度器尚未启动或已挂起。 */
    {                                                                                /* 打开调度器未运行分支。 */
        systick_delay_ms(ms);                                                         /* 退化为忙等待延时。 */
    }                                                                                 /* 结束调度器未运行分支。 */
}                                                                                    /* 结束操作系统友好延时函数体。 */
