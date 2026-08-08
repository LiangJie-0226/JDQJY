#include "gd32h7xx.h"
#include "main.h"
#include "systick.h"
#include "bsp_core_board.h"
#include "bsp_led.h"
#include "bsp_relay_control.h"
#include "usb_debug.h"
#include "app_task.h"
#include "FreeRTOS.h"
#include "task.h"

__IO uint32_t g_localtime = 0U;
int errno = 0;

int main(void)
{
    /* 核心板固定初始化由board层统一管理，产品项目不再复制MPU、Cache和存储初始化。 */
    bsp_core_board_early_init();
    systick_init();
    bsp_core_board_init();

    /*
     * 不在main()中无条件初始化产品功能外设。ADS1278由对应应用任务
     * 启动时初始化，当前网络隔离测试不创建ADC任务，因此不会修改
     * SPI1、PLL1或ADC GPIO状态。
     */
    usb_debug_init();

    app_tasks_create();
    vTaskStartScheduler();
    while(1) { }
}

void time_update(void)
{
    g_localtime += 1U;
}

void delay_10ms(uint32_t ncount)
{
    systick_delay_ms(ncount * 10U);
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    (void)pcTaskName;
    __disable_irq();
    /* 栈溢出时调度器已不可信，先把继电器功率回路恢复为安全状态。 */
    bsp_relay_control_safe_off();
    bsp_led_run_off();
    while(1) {
        /* 栈溢出固定闪6次后停顿，与CPU异常的1~5次报码区分。 */
        for(uint32_t blink = 0U; blink < 6U; blink++) {
            bsp_led_error_on();
            for(volatile uint32_t i = 0U; i < 18000000U; i++) {
            }
            bsp_led_error_off();
            for(volatile uint32_t i = 0U; i < 18000000U; i++) {
            }
        }
        for(volatile uint32_t i = 0U; i < 90000000U; i++) {
        }
    }
}
