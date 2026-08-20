#include "bsp_led.h"                                                                  /* 引入 LED 板级驱动头文件。 */
#include "bsp_core_board.h"                                                          /* 引入核心板固定资源定义。 */
#include "gd32h7xx.h"                                                                 /* 引入 GD32H7xx 芯片寄存器定义。 */

static void bsp_led_write(uint32_t gpio_port, uint32_t gpio_pin, bit_status level)
{
    gpio_bit_write(gpio_port, gpio_pin, level);
}

void bsp_led_init(void)
{
    rcu_periph_clock_enable(BSP_CORE_BOARD_RUN_LED_CLOCK);
    rcu_periph_clock_enable(BSP_CORE_BOARD_ERROR_LED_CLOCK);

    gpio_mode_set(BSP_CORE_BOARD_RUN_LED_PORT, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE, BSP_CORE_BOARD_RUN_LED_PIN);
    gpio_output_options_set(BSP_CORE_BOARD_RUN_LED_PORT, GPIO_OTYPE_PP, GPIO_OSPEED_60MHZ, BSP_CORE_BOARD_RUN_LED_PIN);
    gpio_mode_set(BSP_CORE_BOARD_ERROR_LED_PORT, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE, BSP_CORE_BOARD_ERROR_LED_PIN);
    gpio_output_options_set(BSP_CORE_BOARD_ERROR_LED_PORT, GPIO_OTYPE_PP, GPIO_OSPEED_60MHZ, BSP_CORE_BOARD_ERROR_LED_PIN);

    bsp_led_run_off();
    bsp_led_error_off();
}

void bsp_led_run_on(void)
{
    bsp_led_write(BSP_CORE_BOARD_RUN_LED_PORT, BSP_CORE_BOARD_RUN_LED_PIN, BSP_CORE_BOARD_LED_ACTIVE_LEVEL);
}

void bsp_led_run_off(void)
{
    bsp_led_write(BSP_CORE_BOARD_RUN_LED_PORT, BSP_CORE_BOARD_RUN_LED_PIN, BSP_CORE_BOARD_LED_INACTIVE_LEVEL);
}

void bsp_led_run_toggle(void)
{
    gpio_bit_toggle(BSP_CORE_BOARD_RUN_LED_PORT, BSP_CORE_BOARD_RUN_LED_PIN);
}

uint8_t bsp_led_run_level(void)
{
    /* 读取PD6输入数据寄存器，确认任务执行后的真实管脚电平是否发生变化。 */
    return (gpio_input_bit_get(BSP_CORE_BOARD_RUN_LED_PORT,
                               BSP_CORE_BOARD_RUN_LED_PIN) != RESET) ? 1U : 0U;
}

void bsp_led_error_on(void)
{
    bsp_led_write(BSP_CORE_BOARD_ERROR_LED_PORT, BSP_CORE_BOARD_ERROR_LED_PIN, BSP_CORE_BOARD_LED_ACTIVE_LEVEL);
}

void bsp_led_error_off(void)
{
    bsp_led_write(BSP_CORE_BOARD_ERROR_LED_PORT, BSP_CORE_BOARD_ERROR_LED_PIN, BSP_CORE_BOARD_LED_INACTIVE_LEVEL);
}

void bsp_led_error_toggle(void)
{
    gpio_bit_toggle(BSP_CORE_BOARD_ERROR_LED_PORT, BSP_CORE_BOARD_ERROR_LED_PIN);
}
