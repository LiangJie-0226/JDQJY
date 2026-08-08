#include "gd32h7xx_enet_eval.h"
#include "gd32h7xx_enet.h"
#include "gd32h7xx_misc.h"
#include "main.h"

typedef struct {
  uint32_t port;
  uint32_t pin;
  uint32_t pupd;
} enet_gpio_cfg_t;

#define ENET_PHY_ADDR_CFG 0U
#define ENET_PHY_EXT_REG_ADDR 0x1EU
#define ENET_PHY_EXT_REG_DATA 0x1FU
#define ENET_PHY_EXT_SEL 0x4000U
#define ENET_SOFTRESET_WAIT 50000U
#define ENET_PHY_RESET_WAIT 0x100000U
#define ENET_PHY_LINK_WAIT 0x800000U
#define ENET_PHY_RESET_HOLD 3000000U
#define ENET_PHY_RESET_RELEASE 12000000U
#define ENET_PHY_RESET_PORT GPIOH
#define ENET_PHY_RESET_PIN GPIO_PIN_10

static const enet_gpio_cfg_t g_rmii_pins[] = {
    {GPIOG, GPIO_PIN_6, GPIO_PUPD_NONE},
    {GPIOH, GPIO_PIN_14, GPIO_PUPD_PULLUP},
    {GPIOH, GPIO_PIN_12, GPIO_PUPD_NONE},
    {GPIOH, GPIO_PIN_11, GPIO_PUPD_NONE},
    {GPIOH, GPIO_PIN_8, GPIO_PUPD_NONE},
    {GPIOH, GPIO_PIN_9, GPIO_PUPD_NONE},
    {GPIOG, GPIO_PIN_11, GPIO_PUPD_NONE},
    {GPIOG, GPIO_PIN_13, GPIO_PUPD_NONE},
    {GPIOG, GPIO_PIN_14, GPIO_PUPD_NONE},
};

static void enet_rmii_pins_config(void) {
  uint32_t i = 0;

  for (i = 0; i < (uint32_t)(sizeof(g_rmii_pins) / sizeof(g_rmii_pins[0]));
       i++) {
    gpio_mode_set(g_rmii_pins[i].port, GPIO_MODE_AF, g_rmii_pins[i].pupd,
                  g_rmii_pins[i].pin);
    gpio_output_options_set(g_rmii_pins[i].port, GPIO_OTYPE_PP,
                            GPIO_OSPEED_60MHZ, g_rmii_pins[i].pin);
    gpio_af_set(g_rmii_pins[i].port, GPIO_AF_6, g_rmii_pins[i].pin);
  }
}

/*!
    \brief      配置以太网系统 (GPIO, 时钟, MAC, DMA, systick 等)
    \param[in]  无
    \param[out] 无
    \retval     无
*/
void enet_system_setup(void) {
  nvic_priority_group_set(NVIC_PRIGROUP_PRE4_SUB0);

  /* 0. 使能 SYSCFG 时钟 (配置 RMII 模式的前提) */
  rcu_periph_clock_enable(RCU_SYSCFG);

  /* 1. 使能 GPIO 时钟 */
  rcu_periph_clock_enable(RCU_GPIOG);
  rcu_periph_clock_enable(RCU_GPIOH);

  /* YT8512 复位脚 PH10 */
  gpio_mode_set(ENET_PHY_RESET_PORT, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE,
                ENET_PHY_RESET_PIN);
  gpio_output_options_set(ENET_PHY_RESET_PORT, GPIO_OTYPE_PP, GPIO_OSPEED_60MHZ,
                          ENET_PHY_RESET_PIN);
  gpio_bit_reset(ENET_PHY_RESET_PORT, ENET_PHY_RESET_PIN);
  for (volatile uint32_t i = 0; i < ENET_PHY_RESET_HOLD; i++) {
  }
  gpio_bit_set(ENET_PHY_RESET_PORT, ENET_PHY_RESET_PIN);
  for (volatile uint32_t i = 0; i < ENET_PHY_RESET_RELEASE; i++) {
  }

  /* 2. 配置 SYSCFG 为 RMII 模式 (ENET1) */
  syscfg_enet_phy_interface_config(ENET1, SYSCFG_ENET_PHY_RMII);

  /* 3. 使能 ENET 时钟 (ENET1) */
  rcu_periph_clock_enable(RCU_ENET1);
  rcu_periph_clock_enable(RCU_ENET1TX);
  rcu_periph_clock_enable(RCU_ENET1RX);
  rcu_periph_clock_enable(RCU_ENET1PTP);

  /* 4. 配置 RMII 的 GPIO 引脚 (该板使用 AF6) */

  enet_rmii_pins_config();

  /* 5. 配置 ENET MAC 寄存器 (非常重要：包括 MAC 地址等) */
  enet_deinit(ENET1);
  enet_software_reset(ENET1);
  /* 等待软件复位完成 */
  // GD32H7库中没有 enet_software_reset_get 这个函数，复位状态由内部处理
  // 可以简单的加一个延时等待复位完成
  for (volatile uint32_t i = 0; i < ENET_SOFTRESET_WAIT; i++)
    ;

  /* 配置 MDC 分频，保证后续 MDIO 读写有时钟 */
  enet_phy_config(ENET1);

  {
    const uint8_t phy_addr = ENET_PHY_ADDR_CFG;
    uint16_t ext_addr = ENET_PHY_EXT_SEL;
    uint16_t ext_data = 0;
    uint16_t bcr = 0;
    uint16_t bsr = 0;
    uint32_t timeout = 0;

    enet_phy_write_read(ENET1, ENET_PHY_WRITE, phy_addr, ENET_PHY_EXT_REG_ADDR,
                        &ext_addr);
    if (SUCCESS == enet_phy_write_read(ENET1, ENET_PHY_READ, phy_addr,
                                       ENET_PHY_EXT_REG_DATA, &ext_data)) {
      ext_data &= (uint16_t)~(1U << 4);
      ext_data |= (uint16_t)(1U << 1);
      ext_data &= (uint16_t)~(1U << 0);
      enet_phy_write_read(ENET1, ENET_PHY_WRITE, phy_addr,
                          ENET_PHY_EXT_REG_DATA, &ext_data);
    }

    if (SUCCESS == enet_phy_write_read(ENET1, ENET_PHY_READ, phy_addr,
                                       PHY_REG_BCR, &bcr)) {
      bcr |= PHY_RESET;
      enet_phy_write_read(ENET1, ENET_PHY_WRITE, phy_addr, PHY_REG_BCR, &bcr);
      do {
        enet_phy_write_read(ENET1, ENET_PHY_READ, phy_addr, PHY_REG_BCR, &bcr);
        timeout++;
      } while (((bcr & PHY_RESET) != 0U) && (timeout < ENET_PHY_RESET_WAIT));
      bcr |= PHY_AUTONEGOTIATION | PHY_RESTART_AUTONEGOTIATION;
      enet_phy_write_read(ENET1, ENET_PHY_WRITE, phy_addr, PHY_REG_BCR, &bcr);

      timeout = 0;
      do {
        enet_phy_write_read(ENET1, ENET_PHY_READ, phy_addr, PHY_REG_BSR, &bsr);
        enet_phy_write_read(ENET1, ENET_PHY_READ, phy_addr, PHY_REG_BSR, &bsr);
        timeout++;
      } while ((((bsr & PHY_LINKED_STATUS) == 0U) ||
                ((bsr & PHY_AUTONEGO_COMPLETE) == 0U)) &&
               (timeout < ENET_PHY_LINK_WAIT));
    }

    enet_init(ENET1, ENET_100M_FULLDUPLEX, ENET_NO_AUTOCHECKSUM,
              ENET_RECEIVEALL);
  }

  /* enet_init 之后再次配置 MDC 分频，防止寄存器被初始化流程覆盖 */
  enet_phy_config(ENET1);

  /* ENET1 中断在 ethernetif 完成信号量初始化后再使能 */
}
