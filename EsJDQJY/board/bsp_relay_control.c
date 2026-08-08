#include "bsp_relay_control.h"

/*
 * 初始化标志只表示GPIO已经配置完成，不表示当前允许开始测试。测试权限、
 * 电源稳定确认和故障状态均由后续app_test_flow状态机负责判断。
 */
static volatile uint8_t s_relay_control_initialized;

/**
 * @brief 将功率器件业务状态转换为原理图对应的GPIO电平。
 *
 * @param state 功率器件目标状态。
 * @return BSP_RELAY_CONTROL_ACTIVE_LEVEL 目标状态为闭合。
 * @return BSP_RELAY_CONTROL_SAFE_LEVEL 目标状态为断开。
 */
static bit_status bsp_relay_control_state_to_level(bsp_relay_output_t state)
{
    return (BSP_RELAY_OUTPUT_CLOSED == state) ?
           BSP_RELAY_CONTROL_ACTIVE_LEVEL : BSP_RELAY_CONTROL_SAFE_LEVEL;
}

/**
 * @brief 完成PG9和PG10的底层GPIO安全配置。
 *
 * @details 配置GPIO前先写复位寄存器，把输出锁存器预置为低电平，随后再
 *          切换为推挽输出，避免GPIO从复位输入态切换到输出态时出现不可控
 *          的短高脉冲。本函数只配置硬件，不修改初始化标志。
 */
static void bsp_relay_control_gpio_init(void)
{
    rcu_periph_clock_enable(BSP_RELAY_CONTROL_GPIO_CLOCK);

    gpio_bit_reset(BSP_RELAY_CONTROL_GPIO_PORT,
                   BSP_RELAY_CONTROL_K0_PIN | BSP_RELAY_CONTROL_NMOS_PIN);
    gpio_mode_set(BSP_RELAY_CONTROL_GPIO_PORT,
                  GPIO_MODE_OUTPUT,
                  GPIO_PUPD_NONE,
                  BSP_RELAY_CONTROL_K0_PIN | BSP_RELAY_CONTROL_NMOS_PIN);
    gpio_output_options_set(BSP_RELAY_CONTROL_GPIO_PORT,
                            GPIO_OTYPE_PP,
                            GPIO_OSPEED_60MHZ,
                            BSP_RELAY_CONTROL_K0_PIN | BSP_RELAY_CONTROL_NMOS_PIN);
}

/**
 * @brief 初始化继电器功率回路控制驱动并恢复安全状态。
 *
 * @details 初始化完成后PG10和PG9均输出低电平，即K0断开、NMOS断开。
 *          本函数可重复调用，重复调用同样会强制恢复安全状态。
 */
void bsp_relay_control_init(void)
{
    bsp_relay_control_gpio_init();
    s_relay_control_initialized = 1U;
    bsp_relay_control_safe_off();
}

/**
 * @brief 无条件执行继电器功率回路安全关断。
 *
 * @details 固定先断开NMOS，再断开K0。若驱动尚未初始化，本函数会先完成
 *          GPIO安全配置，因此可在CPU异常和FreeRTOS故障路径中直接调用。
 */
void bsp_relay_control_safe_off(void)
{
    /*
     * 异常可能发生在正常初始化之前，因此本接口自行保证GPIO可安全写入。这里
     * 不调用bsp_relay_control_init()，避免初始化函数与安全关断相互递归。
     */
    if(0U == s_relay_control_initialized) {
        bsp_relay_control_gpio_init();
        s_relay_control_initialized = 1U;
    }

    /* 固定先断开线圈NMOS，再断开连接程控电源的K0。 */
    gpio_bit_write(BSP_RELAY_CONTROL_GPIO_PORT,
                   BSP_RELAY_CONTROL_NMOS_PIN,
                   BSP_RELAY_CONTROL_SAFE_LEVEL);
    gpio_bit_write(BSP_RELAY_CONTROL_GPIO_PORT,
                   BSP_RELAY_CONTROL_K0_PIN,
                   BSP_RELAY_CONTROL_SAFE_LEVEL);
}

/**
 * @brief 设置K0闭合或断开。
 *
 * @param state K0目标状态。
 * @return BSP_RELAY_CONTROL_OK 设置成功。
 * @return BSP_RELAY_CONTROL_ERROR_ARGUMENT 参数不是有效的断开/闭合状态。
 * @return BSP_RELAY_CONTROL_ERROR_NOT_INITIALIZED 驱动尚未初始化。
 *
 * @details 断开K0时先强制断开NMOS，以保证功率回路符合固定安全顺序。
 */
bsp_relay_control_status_t bsp_relay_control_set_k0(bsp_relay_output_t state)
{
    if((BSP_RELAY_OUTPUT_OPEN != state) &&
       (BSP_RELAY_OUTPUT_CLOSED != state)) {
        return BSP_RELAY_CONTROL_ERROR_ARGUMENT;
    }
    if(0U == s_relay_control_initialized) {
        return BSP_RELAY_CONTROL_ERROR_NOT_INITIALIZED;
    }

    if(BSP_RELAY_OUTPUT_OPEN == state) {
        /* K0断开前强制切断NMOS，保证所有调用路径遵守安全顺序。 */
        gpio_bit_write(BSP_RELAY_CONTROL_GPIO_PORT,
                       BSP_RELAY_CONTROL_NMOS_PIN,
                       BSP_RELAY_CONTROL_SAFE_LEVEL);
    }
    gpio_bit_write(BSP_RELAY_CONTROL_GPIO_PORT,
                   BSP_RELAY_CONTROL_K0_PIN,
                   bsp_relay_control_state_to_level(state));
    return BSP_RELAY_CONTROL_OK;
}

/**
 * @brief 设置线圈回路NMOS闭合或断开。
 *
 * @param state NMOS目标状态。
 * @return BSP_RELAY_CONTROL_OK 设置成功。
 * @return BSP_RELAY_CONTROL_ERROR_ARGUMENT 参数不是有效的断开/闭合状态。
 * @return BSP_RELAY_CONTROL_ERROR_NOT_INITIALIZED 驱动尚未初始化。
 * @return BSP_RELAY_CONTROL_ERROR_SEQUENCE K0尚未闭合，拒绝闭合NMOS。
 */
bsp_relay_control_status_t bsp_relay_control_set_nmos(bsp_relay_output_t state)
{
    if((BSP_RELAY_OUTPUT_OPEN != state) &&
       (BSP_RELAY_OUTPUT_CLOSED != state)) {
        return BSP_RELAY_CONTROL_ERROR_ARGUMENT;
    }
    if(0U == s_relay_control_initialized) {
        return BSP_RELAY_CONTROL_ERROR_NOT_INITIALIZED;
    }

    if((BSP_RELAY_OUTPUT_CLOSED == state) &&
       (BSP_RELAY_OUTPUT_CLOSED != bsp_relay_control_get_k0())) {
        gpio_bit_write(BSP_RELAY_CONTROL_GPIO_PORT,
                       BSP_RELAY_CONTROL_NMOS_PIN,
                       BSP_RELAY_CONTROL_SAFE_LEVEL);
        return BSP_RELAY_CONTROL_ERROR_SEQUENCE;
    }

    gpio_bit_write(BSP_RELAY_CONTROL_GPIO_PORT,
                   BSP_RELAY_CONTROL_NMOS_PIN,
                   bsp_relay_control_state_to_level(state));
    return BSP_RELAY_CONTROL_OK;
}

/**
 * @brief 读取K0的GPIO输出锁存状态。
 *
 * @return BSP_RELAY_OUTPUT_OPEN K0断开，或驱动尚未初始化。
 * @return BSP_RELAY_OUTPUT_CLOSED K0闭合。
 */
bsp_relay_output_t bsp_relay_control_get_k0(void)
{
    FlagStatus level;

    if(0U == s_relay_control_initialized) {
        return BSP_RELAY_OUTPUT_OPEN;
    }
    level = gpio_output_bit_get(BSP_RELAY_CONTROL_GPIO_PORT,
                                BSP_RELAY_CONTROL_K0_PIN);
    return (BSP_RELAY_CONTROL_ACTIVE_LEVEL == level) ?
           BSP_RELAY_OUTPUT_CLOSED : BSP_RELAY_OUTPUT_OPEN;
}

/**
 * @brief 读取NMOS的GPIO输出锁存状态。
 *
 * @return BSP_RELAY_OUTPUT_OPEN NMOS断开，或驱动尚未初始化。
 * @return BSP_RELAY_OUTPUT_CLOSED NMOS闭合。
 */
bsp_relay_output_t bsp_relay_control_get_nmos(void)
{
    FlagStatus level;

    if(0U == s_relay_control_initialized) {
        return BSP_RELAY_OUTPUT_OPEN;
    }
    level = gpio_output_bit_get(BSP_RELAY_CONTROL_GPIO_PORT,
                                BSP_RELAY_CONTROL_NMOS_PIN);
    return (BSP_RELAY_CONTROL_ACTIVE_LEVEL == level) ?
           BSP_RELAY_OUTPUT_CLOSED : BSP_RELAY_OUTPUT_OPEN;
}

/**
 * @brief 查询继电器控制GPIO是否已完成初始化。
 *
 * @return 0 尚未初始化。
 * @return 1 已完成初始化。
 */
uint8_t bsp_relay_control_is_initialized(void)
{
    return s_relay_control_initialized;
}
