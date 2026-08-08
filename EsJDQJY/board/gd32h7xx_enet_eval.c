/*!
    \file    gd32h7xx_enet_eval.c
    \brief   ethernet hardware configuration

    \version 2026-02-04, V1.5.0, firmware for GD32H7xx
*/

/*
    Copyright (c) 2026, GigaDevice Semiconductor Inc.

    Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

    1. Redistributions of source code must retain the above copyright notice, this
       list of conditions and the following disclaimer.
    2. Redistributions in binary form must reproduce the above copyright notice,
       this list of conditions and the following disclaimer in the documentation
       and/or other materials provided with the distribution.
    3. Neither the name of the copyright holder nor the names of its contributors
       may be used to endorse or promote products derived from this software without
       specific prior written permission.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT,
INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY
OF SUCH DAMAGE.
*/

#include "gd32h7xx_enet.h"
#include "gd32h7xx_enet_eval.h"
#include "bsp_enet_config.h"

#define PHY_ADDRESS_0                    (BSP_CLOCK_RMII_PHY_ADDRESS)                 /*!< ENET0 PHY address */

/* ==============================================================================
 * PHY 型号兼容层：根据bsp_core_board.h中的BSP_CORE_BOARD_PHY_MODEL覆盖默认PHY_SR定义。
 * 必须在 gd32h7xx_enet.h 之后引入，以覆盖其默认的 PHY_TYPE 相关宏。
 * ============================================================================== */
#if (BSP_CORE_BOARD_PHY_MODEL == BSP_CORE_BOARD_PHY_LAN8720)
#undef PHY_SR
#undef PHY_SPEED_STATUS
#undef PHY_DUPLEX_STATUS
#define PHY_SR                           31U
#define PHY_SPEED_STATUS                 ((uint16_t)0x0004U)   /* 1=10M, 0=100M (LAN8720 特殊，需取反理解) */
#define PHY_DUPLEX_STATUS                ((uint16_t)0x0010U)   /* 1=Full, 0=Half */
#elif (BSP_CORE_BOARD_PHY_MODEL == BSP_CORE_BOARD_PHY_RTL8211)
#undef PHY_SR
#undef PHY_SPEED_STATUS
#undef PHY_DUPLEX_STATUS
#define PHY_SR                           17U                   /* RTL8211F 的 PHYSTS 寄存器 */
#define PHY_SPEED_STATUS                 ((uint16_t)0x2000U)   /* Speed10: bit 13 */
#define PHY_DUPLEX_STATUS                ((uint16_t)0x1000U)   /* Duplex: bit 12 */
#elif (BSP_CORE_BOARD_PHY_MODEL == BSP_CORE_BOARD_PHY_IP101G)
#undef PHY_SR
#undef PHY_SPEED_STATUS
#undef PHY_DUPLEX_STATUS
#define PHY_SR                           16U                   /* IP101G 的 Page0 Reg16 (PHYCR) */
#define PHY_SPEED_STATUS                 ((uint16_t)0x0002U)   /* 与 DP83848 相同 */
#define PHY_DUPLEX_STATUS                ((uint16_t)0x0004U)   /* 与 DP83848 相同 */
#elif (BSP_CORE_BOARD_PHY_MODEL == BSP_CORE_BOARD_PHY_KSZ8873)
#undef PHY_SR
#undef PHY_SPEED_STATUS
#undef PHY_DUPLEX_STATUS
/* KSZ8873FLLI 的 PHY 寄存器 0x1F (Interrupt Control/Status) 包含 Speed/Duplex 状态。
   若此处定义导致ping不通，请临时改用BSP_CORE_BOARD_PHY_FORCE_100M_FULL验证。 */
#define PHY_SR                           31U                   /* KSZ8873 Reg31: Interrupt Control/Status */
#define PHY_SPEED_STATUS                 ((uint16_t)0x0040U)   /* Bit 6: 0=10M, 1=100M */
#define PHY_DUPLEX_STATUS                ((uint16_t)0x0020U)   /* Bit 5: 0=Half, 1=Full */
#elif (BSP_CORE_BOARD_PHY_MODEL == BSP_CORE_BOARD_PHY_YT8512H)
/* YT8512H：参考官方例程，直接固定 100M Full-Duplex，跳过 PHY_SR 读取与自协商结果解析。
   如需读取真实协商结果，YT8512H PHYSTS 寄存器为 0x11，bit14=Speed(1=100M)，bit13=Duplex(1=Full)。 */
#elif (BSP_CORE_BOARD_PHY_MODEL == BSP_CORE_BOARD_PHY_FORCE_100M_FULL)
/* 强制 100M Full-Duplex 模式：不读取 PHY_SR，直接固定参数 */
#endif

/* 仅保留无阻塞阶段码，供HardFault快照记录。 */
volatile uint8_t g_enet_init_stage = 0U;

static void enet_diag_step_set(uint8_t stage)
{
    g_enet_init_stage = stage;
}

const uint8_t gd32_str[] = {"\r\n ############ Welcome GigaDevice ############\r\n"};
__IO uint32_t enet_init_status = 0;
static void enet_gpio_config(void);
static void enet_mac_dma_config(uint32_t enet_periph, uint16_t phy_address);
static ErrStatus enet_mdc_config(uint32_t enet_periph);
static uint8_t enet_ref_clk_ready(void);
static void delay(uint32_t ncount);
static ErrStatus auto_negotiation_result_get(uint32_t enet_periph, uint16_t phy_address);
static ErrStatus phy_reset(uint32_t enet_periph, uint16_t phy_address);
#ifdef USE_ENET_INTERRUPT
static void nvic_configuration(void);
#endif /* USE_ENET_INTERRUPT */

__IO uint32_t spd_dpm = 0U;

/*!
    \brief      setup ethernet system(GPIOs, clocks, MAC, DMA, systick)
    \param[in]  none
    \param[out] none
    \retval     none
*/
void enet_system_setup(void)
{
    enet_diag_step_set(0x01U);                                                       /* 开始配置RMII GPIO。 */
    /* configure the GPIO ports for ethernet pins */
    enet_gpio_config();
    enet_diag_step_set(0x02U);                                                       /* RMII GPIO配置完成。 */

#if defined(RMII_MODE) && (BSP_CLOCK_RMII_PHY_PROVIDES_REF_CLK != 0U)
#if (BSP_CORE_BOARD_PHY_MODEL != BSP_CORE_BOARD_PHY_FORCE_100M_FULL)
    if(enet_ref_clk_ready() == 0U) {
        enet_init_status = 0U;
        enet_diag_step_set(0xE6U);                                                    /* 诊断步进：RMII REF_CLK missing. */
        return;
    }
#endif
#endif
    enet_diag_step_set(0x03U);                                                       /* RMII参考时钟检查完成。 */

    /* 当前核心板原理图仅连接ENET0 RMII。 */
    enet_mac_dma_config(ENET0, PHY_ADDRESS_0);

    if(0 == enet_init_status) {
        /* 保留更细粒度故障码(E2/E3/E4/E5/E6)，仅在无细分信息时回落到 E1。 */
        if(g_enet_init_stage == 0U) {
            g_enet_init_stage = 0xE1U;
        }
        return;
    }

#ifdef USE_ENET_INTERRUPT
    nvic_configuration();
#endif /* USE_ENET_INTERRUPT */

    /* keep system tick ownership in the FreeRTOS port instead of reconfiguring SysTick here */
}

/*!
    \brief      configures the ethernet interface
    \param[in]  none
    \param[out] none
    \retval     none
*/
static void enet_mac_dma_config(uint32_t enet_periph, uint16_t phy_address)
{
#if (BSP_ENET_SKIP_SOFTWARE_RESET == 0U)
    ErrStatus reval_state = ERROR;
#endif
#ifdef CHECKSUM_BY_HARDWARE
    enet_chksumconf_enum checksum = ENET_AUTOCHECKSUM_DROP_FAILFRAMES;
#else
    enet_chksumconf_enum checksum = ENET_NO_AUTOCHECKSUM;
#endif /* CHECKSUM_BY_HARDWARE */

    enet_diag_step_set(0x10U);                                                        /* 诊断步进：开始 ENET MAC/DMA 配置。 */

    /* enable ethernet clock  */
    if(ENET0 == enet_periph) {
        rcu_periph_clock_enable(RCU_ENET0);
        rcu_periph_clock_enable(RCU_ENET0TX);
        rcu_periph_clock_enable(RCU_ENET0RX);
    } else {
        enet_init_status = 0U;
        enet_diag_step_set(0xE7U);                                                   /* 非法MAC实例。 */
        return;
    }
    enet_diag_step_set(0x11U);                                                        /* ENET外设时钟已启用。 */

    /*
     * 按GD32官方初始化顺序，通过RCU复位并立即释放ENET0外设。
     * enet_deinit()只操作RCU_ENET0RST并复位软件参数，不访问MAC/DMA寄存器；
     * 这一步用于保证后续MAC PHY控制寄存器所在时钟域可访问。
     */
    enet_diag_step_set(0x14U);                                                        /* 即将执行ENET RCU硬复位。 */
    enet_deinit(enet_periph);
    enet_diag_step_set(0x15U);                                                        /* ENET RCU硬复位已释放。 */
    enet_diag_step_set(0x12U);                                                        /* ENET初始化参数已复位。 */

    /* 按参考工程复位MAC/DMA内部状态；诊断期间通过独立关卡验证该操作。 */
#if (BSP_ENET_SKIP_SOFTWARE_RESET == 0U)
    enet_diag_step_set(0x13U);                                                        /* 即将执行ENET软件复位。 */
    reval_state = enet_software_reset(enet_periph);
    if(ERROR == reval_state) {
        enet_diag_step_set(0xE2U);                                                    /* 诊断步进：ENET 软件复位失败，直接返回避免卡死系统。 */
        return;
    }
#endif

    /* configure SMI MDC clock frequency division */
    enet_diag_step_set(0x20U);                                                        /* ENET复位默认状态可用，继续配置SMI。 */

#if (BSP_CORE_BOARD_PHY_MODEL == BSP_CORE_BOARD_PHY_FORCE_100M_FULL) || (BSP_CORE_BOARD_PHY_MODEL == BSP_CORE_BOARD_PHY_YT8512H)
    /* Fixed-link fallback：YT8512H / FORCE_100M_FULL 直接固定 100M Full-Duplex，
       跳过 PHY 自协商，但必须先配置 MDC 时钟以保证后续 MDIO 操作正常。 */
    (void)phy_address;
    enet_diag_step_set(0x21U);                                                        /* 即将配置PHY管理接口。 */
    (void)enet_mdc_config(enet_periph);
    spd_dpm = ENET_MODE_FULLDUPLEX | ENET_SPEEDMODE_100M;
    enet_diag_step_set(0x28U);                                                        /* 即将执行enet_init。 */
    enet_init_status = enet_init(enet_periph, (enet_mediamode_enum)spd_dpm, (enet_chksumconf_enum)checksum, ENET_BROADCAST_FRAMES_PASS);
    if(0 != enet_init_status) {
        enet_diag_step_set(0x50U);
    } else {
        enet_diag_step_set(0xE3U);
    }
    return;
#endif

    (void)enet_mdc_config(enet_periph);

    /* reset PHY then initialize ENET */
    if(SUCCESS == phy_reset(enet_periph, phy_address)) {
        g_enet_init_stage = 0x30U;                                                     /* PHY硬复位成功。 */
        /* auto negotiation */
        if(SUCCESS == auto_negotiation_result_get(enet_periph, phy_address)) {
            g_enet_init_stage = 0x40U;                                                 /* PHY自协商成功。 */
            enet_init_status = enet_init(enet_periph, (enet_mediamode_enum)spd_dpm, (enet_chksumconf_enum)checksum, ENET_BROADCAST_FRAMES_PASS);
            if(0 != enet_init_status) {
                g_enet_init_stage = 0x50U;                                             /* enet_init成功。 */
            } else {
                g_enet_init_stage = 0xE3U;                                             /* enet_init返回失败。 */
            }
        } else {
            g_enet_init_stage = 0xE4U;                                                 /* PHY自协商失败。 */
        }
    } else {
        g_enet_init_stage = 0xE5U;                                                     /* PHY硬复位失败。 */
    }
}

#ifdef USE_ENET_INTERRUPT
/*!
    \brief      configures the nested vectored interrupt controller
    \param[in]  none
    \param[out] none
    \retval     none
*/
static void nvic_configuration(void)
{
    nvic_priority_group_set(NVIC_PRIGROUP_PRE4_SUB0);

    nvic_irq_enable(ENET0_IRQn, 5, 0);    /* 优先级必须 >= configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY(5)，
                                             否则 xSemaphoreGiveFromISR 将触发 FreeRTOS 断言。 */
    enet_interrupt_enable(ENET0, ENET_DMA_INT_NIE);
    enet_interrupt_enable(ENET0, ENET_DMA_INT_RIE);

#if SELECT_DESCRIPTORS_ENHANCED_MODE
    enet_desc_select_enhanced_mode(ENET0);
#endif /* SELECT_DESCRIPTORS_ENHANCED_MODE */
}
#endif /* USE_ENET_INTERRUPT */

/*
 * 配置SMI/MDC时钟分频。核心板AHB固定为300MHz，不调用
 * rcu_clock_freq_get()，避免已经实板确认的运行时HardFault。
 */
static ErrStatus enet_mdc_config(uint32_t enet_periph)
{
    uint32_t ahbclk;
    uint32_t reg;

    /* 操作1：读取MAC PHY控制寄存器。若失败，最后日志停在步骤21。 */
    reg = ENET_MAC_PHY_CTL(enet_periph);
    enet_diag_step_set(0x22U);
    reg &= ~ENET_MAC_PHY_CTL_CLR;

    /*
     * 操作2：使用核心板固定AHB时钟。
     * 600MHz系统配置明确设置AHB=SYSCLK/2，即300MHz。实板确认标准库
     * rcu_clock_freq_get(CK_AHB)在网络任务中触发HardFault，因此这里不再
     * 运行时解析PLL寄存器和执行浮点运算。
     */
    ahbclk = BSP_CLOCK_AHB_HZ;
    enet_diag_step_set(0x23U);

    if((ahbclk >= 20000000U) && (ahbclk < 35000000U)) {
        reg |= ENET_MDC_HCLK_DIV16;
    } else if((ahbclk >= 35000000U) && (ahbclk < 60000000U)) {
        reg |= ENET_MDC_HCLK_DIV26;
    } else if((ahbclk >= 60000000U) && (ahbclk < 100000000U)) {
        reg |= ENET_MDC_HCLK_DIV42;
    } else if((ahbclk >= 100000000U) && (ahbclk < 150000000U)) {
        reg |= ENET_MDC_HCLK_DIV62;
    } else if((ahbclk >= 150000000U) && (ahbclk < 250000000U)) {
        reg |= ENET_MDC_HCLK_DIV102;
    } else {
        reg |= ENET_MDC_HCLK_DIV124;
    }

    /* 操作3：写回MDC分频。若失败，最后日志停在步骤24。 */
    enet_diag_step_set(0x24U);
    ENET_MAC_PHY_CTL(enet_periph) = reg;
    enet_diag_step_set(0x25U);

    return SUCCESS;
}

/*!
    \brief      configures the different GPIO ports
    \param[in]  none
    \param[out] none
    \retval     none
*/
/* ========================================================================
 *  表驱动 RMII GPIO 配置结构体与辅助函数
 * ======================================================================== */
typedef struct {
    uint32_t port;
    uint32_t pin;
    uint32_t pupd;
} enet_gpio_cfg_t;

static const enet_gpio_cfg_t g_enet0_rmii_pins[] = {
    {GPIOA, GPIO_PIN_1,  GPIO_PUPD_NONE},     /* PA1  : ETH0_RMII_REF_CLK */
    {GPIOA, GPIO_PIN_2,  GPIO_PUPD_PULLUP},   /* PA2  : ETH0_MDIO         */
    {GPIOA, GPIO_PIN_7,  GPIO_PUPD_NONE},     /* PA7  : ETH0_RMII_CRS_DV  */
    {GPIOC, GPIO_PIN_1,  GPIO_PUPD_NONE},     /* PC1  : ETH0_MDC          */
    {GPIOC, GPIO_PIN_4,  GPIO_PUPD_NONE},     /* PC4  : ETH0_RMII_RXD0    */
    {GPIOC, GPIO_PIN_5,  GPIO_PUPD_NONE},     /* PC5  : ETH0_RMII_RXD1    */
    {GPIOG, GPIO_PIN_11, GPIO_PUPD_NONE},     /* PG11 : ETH0_RMII_TX_EN   */
    {GPIOG, GPIO_PIN_12, GPIO_PUPD_NONE},     /* PG12 : ETH0_RMII_TXD1    */
    {GPIOG, GPIO_PIN_13, GPIO_PUPD_NONE},     /* PG13 : ETH0_RMII_TXD0    */
};

static void enet_rmii_pins_config(const enet_gpio_cfg_t *pins, uint32_t count, uint8_t af)
{
    uint32_t i;
    for (i = 0U; i < count; i++) {
        gpio_mode_set(pins[i].port, GPIO_MODE_AF, pins[i].pupd, pins[i].pin);
        gpio_output_options_set(pins[i].port, GPIO_OTYPE_PP, GPIO_OSPEED_100_220MHZ, pins[i].pin);
        gpio_af_set(pins[i].port, af, pins[i].pin);
    }
}

static void enet_gpio_config(void)
{
    rcu_periph_clock_enable(RCU_GPIOA);
    rcu_periph_clock_enable(RCU_GPIOC);
    rcu_periph_clock_enable(RCU_GPIOG);

#if BSP_CLOCK_RMII_MCU_OUTPUT_REF_CLK
    rcu_periph_clock_enable(RCU_GPIOA);
    gpio_af_set(GPIOA, GPIO_AF_0, GPIO_PIN_8);
    gpio_mode_set(GPIOA, GPIO_MODE_AF, GPIO_PUPD_NONE, GPIO_PIN_8);
    gpio_output_options_set(GPIOA, GPIO_OTYPE_PP, GPIO_OSPEED_100_220MHZ, GPIO_PIN_8);
    rcu_ckout0_config(BSP_CLOCK_RMII_MCU_REF_CLK_SOURCE, BSP_CLOCK_RMII_MCU_REF_CLK_DIV);
#endif

    /* 当前硬件固定使用原理图中的ENET0 RMII。 */
    rcu_periph_clock_enable(RCU_SYSCFG);
    syscfg_enet_phy_interface_config(ENET0, SYSCFG_ENET_PHY_RMII);
    /* ENET0信号使用AF11。 */
    enet_rmii_pins_config(g_enet0_rmii_pins,
                          sizeof(g_enet0_rmii_pins) / sizeof(g_enet0_rmii_pins[0]),
                          GPIO_AF_11);
}

static uint8_t enet_ref_clk_ready(void)
{
#if defined(USE_ENET0) && defined(RMII_MODE)
    uint32_t sample;
    FlagStatus last_state;

    /* Give the external switch/PHY a short settling window before probing REF_CLK. */
    for(sample = 0U; sample < 20000U; sample++) {
        __NOP();
    }

    last_state = gpio_input_bit_get(GPIOA, GPIO_PIN_1);
    for(sample = 0U; sample < 200000U; sample++) {
        FlagStatus current_state = gpio_input_bit_get(GPIOA, GPIO_PIN_1);
        if(current_state != last_state) {
            return 1U;
        }
    }
#endif

    return 0U;
}

/*!
    \brief      reset phy
    \param[in]  phy_address: phy address
    \param[out] none
    \retval     ERROR or SUCCESS
*/
static ErrStatus phy_reset(uint32_t enet_periph, uint16_t phy_address)
{
    ErrStatus state = ERROR;
    uint16_t phy_value;
    uint32_t timeout = 0U;

    /* reset PHY */
    phy_value = PHY_RESET;
    if(SUCCESS == enet_phy_write_read(enet_periph, ENET_PHY_WRITE, phy_address, PHY_REG_BCR, &phy_value)) {
        /* PHY reset need some time */
        delay(ENET_DELAY_TO);

        /* check whether PHY reset is complete */
        if(SUCCESS == enet_phy_write_read(enet_periph, ENET_PHY_READ, phy_address, PHY_REG_BCR, &phy_value)) {
            /* PHY reset complete */
            if(RESET == (phy_value & PHY_RESET)) {
                /* wait for PHY_LINKED_STATUS bit be set */
                do {
                    enet_phy_write_read(enet_periph, ENET_PHY_READ, phy_address, PHY_REG_BSR, &phy_value);
                    phy_value &= PHY_LINKED_STATUS;
                    timeout++;
                } while((RESET == phy_value) && (timeout < PHY_READ_TO));

                /* check for timeout */
                if(PHY_READ_TO != timeout) {
                    /* reset timeout counter */
                    timeout = 0U;
                    state = SUCCESS;
                }
            }
        }
    }
    return state;
}

/*!
    \brief      get auto negotiation result
    \param[in]  phy_address: phy address
    \param[out] none
    \retval     ERROR or SUCCESS
*/
static ErrStatus auto_negotiation_result_get(uint32_t enet_periph, uint16_t phy_address)
{
    ErrStatus state = ERROR;
    uint16_t phy_value;
    uint32_t timeout = 0U;

#if (BSP_CORE_BOARD_PHY_MODEL == BSP_CORE_BOARD_PHY_FORCE_100M_FULL) || (BSP_CORE_BOARD_PHY_MODEL == BSP_CORE_BOARD_PHY_YT8512H)
    /* 固定 100M Full-Duplex 模式：跳过 PHY_SR 读取与自协商等待，直接固定 MAC 参数。 */
    (void)enet_periph;
    (void)phy_address;
    spd_dpm = ENET_MODE_FULLDUPLEX | ENET_SPEEDMODE_100M;
    return SUCCESS;
#endif

    /* enable auto-negotiation */
    phy_value = PHY_AUTONEGOTIATION;
    if(SUCCESS == enet_phy_write_read(enet_periph, ENET_PHY_WRITE, phy_address, PHY_REG_BCR, &phy_value)) {
        /* wait for the PHY_AUTONEGO_COMPLETE bit be set */
        do {
            enet_phy_write_read(enet_periph, ENET_PHY_READ, phy_address, PHY_REG_BSR, &phy_value);
            phy_value &= PHY_AUTONEGO_COMPLETE;
            timeout++;
        } while((RESET == phy_value) && (timeout < (uint32_t)PHY_READ_TO));

        /* check for timeout */
        if(PHY_READ_TO != timeout) {
            /* reset timeout counter */
            timeout = 0U;
            /* read the result of the auto-negotiation */
            enet_phy_write_read(enet_periph, ENET_PHY_READ, phy_address, PHY_SR, &phy_value);
            /* configure the duplex mode of MAC following the auto-negotiation result */
            if((uint16_t)RESET != (phy_value & PHY_DUPLEX_STATUS)) {
                spd_dpm = ENET_MODE_FULLDUPLEX;
            } else {
                spd_dpm = ENET_MODE_HALFDUPLEX;
            }
            /* configure the communication speed of MAC following the auto-negotiation result */
            if((uint16_t)RESET != (phy_value & PHY_SPEED_STATUS)) {
                spd_dpm |= ENET_SPEEDMODE_10M;
            } else {
                spd_dpm |= ENET_SPEEDMODE_100M;
            }
            state = SUCCESS;
        }
    }

    return state;
}

/*!
    \brief      insert a delay time
    \param[in]  ncount: specifies the delay time length
    \param[out] none
    \param[out] none
*/
static void delay(uint32_t ncount)
{
    __IO uint32_t delay_time = 0U;

    for(delay_time = ncount; delay_time != 0U; delay_time--) {
    }
}
