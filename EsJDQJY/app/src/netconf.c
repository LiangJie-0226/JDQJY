#include "netconf.h"
#include "app_network_config.h"
#include "bsp_core_board.h"
#include "bsp_clock.h"
#include "bsp_enet_config.h"
#include "app_net.h"                        /* RMII静态地址、MAC和网络功能开关。 */
#include "app_task.h"                       /* 网络日志等级配置。 */
#include "gd32h7xx_enet.h"
#include "gd32h7xx_enet_eval.h"
#include "ethernetif.h"
#include "usb_debug.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "lwip/ip4_addr.h"
#include "lwip/tcpip.h"
#include <stdio.h>
#include <string.h>

struct netif g_rmii_netif;
static uint8_t g_netconf_initialized = 0U;
static volatile uint8_t g_lwip_ready = 0U;
static uint8_t g_last_link_up = 0xFFU;
static uint8_t g_first_rx_reported = 0U;
static TickType_t g_last_dma_report_tick = 0U;
static uint16_t g_runtime_phy_address = BSP_CLOCK_RMII_PHY_ADDRESS;

static void netconf_tcpip_init_done(void *arg);
static void netconf_netif_status_cb(struct netif *netif);
static void netconf_netif_link_cb(struct netif *netif);
static void netconf_log_text(const char *text);
static void netconf_log_state(const char *tag, struct netif *netif);
#if (APP_NET_PHY_ADDRESS_SCAN_ENABLE != 0U)
static void netconf_phy_detect_and_log(void);
#endif

static void netconf_log_text(const char *text)
{
#if (APP_LOG_NET_ENABLE != 0)
    size_t length = strlen(text);

    if(length == 0U) {
        return;
    }

    (void)usb_debug_write((const uint8_t *)text, (uint16_t)length);
#else
    (void)text;
#endif
}

static void netconf_log_state(const char *tag, struct netif *netif)
{
#if (APP_LOG_NET_ENABLE != 0)
    char line[160];
    const ip4_addr_t *ip = netif_ip4_addr(netif);
    const ip4_addr_t *mask = netif_ip4_netmask(netif);
    const ip4_addr_t *gw = netif_ip4_gw(netif);
    int len = snprintf(line,
                       sizeof(line),
                       "[网络] %s 接口=%s 链路=%s IP=%" U16_F ".%" U16_F ".%" U16_F ".%" U16_F
                       " 掩码=%" U16_F ".%" U16_F ".%" U16_F ".%" U16_F
                       " 网关=%" U16_F ".%" U16_F ".%" U16_F ".%" U16_F "\r\n",
                       tag,
                       netif_is_up(netif) ? "已启用" : "未启用",
                       netif_is_link_up(netif) ? "已连接" : "未连接",
                       (uint16_t)ip4_addr1(ip), (uint16_t)ip4_addr2(ip), (uint16_t)ip4_addr3(ip), (uint16_t)ip4_addr4(ip),
                       (uint16_t)ip4_addr1(mask), (uint16_t)ip4_addr2(mask), (uint16_t)ip4_addr3(mask), (uint16_t)ip4_addr4(mask),
                       (uint16_t)ip4_addr1(gw), (uint16_t)ip4_addr2(gw), (uint16_t)ip4_addr3(gw), (uint16_t)ip4_addr4(gw));

    if(len > 0) {
        (void)usb_debug_write((const uint8_t *)line, (uint16_t)len);
    }
#else
    (void)tag;
    (void)netif;
#endif
}

/* 扫描MDIO地址并输出PHY基础寄存器，排除软件强制链路造成的误判。 */
#if (APP_NET_PHY_ADDRESS_SCAN_ENABLE != 0U)
static void netconf_phy_detect_and_log(void)
{
    uint16_t address;
    uint16_t id1;
    uint16_t id2;
    uint16_t bcr;
    uint16_t bsr;
    uint16_t phy_status;
    uint8_t detected = 0U;

    for(address = 0U; address < 32U; address++) {
        id1 = 0xFFFFU;
        id2 = 0xFFFFU;
        if((SUCCESS != enet_phy_write_read(BSP_ENET_INSTANCE, ENET_PHY_READ, address, 2U, &id1)) ||
           (SUCCESS != enet_phy_write_read(BSP_ENET_INSTANCE, ENET_PHY_READ, address, 3U, &id2))) {
            continue;
        }
        if(((id1 == 0U) && (id2 == 0U)) ||
           ((id1 == 0xFFFFU) && (id2 == 0xFFFFU))) {
            continue;
        }

        g_runtime_phy_address = address;
        detected = 1U;
        bcr = 0xFFFFU;
        bsr = 0xFFFFU;
        phy_status = 0xFFFFU;
        (void)enet_phy_write_read(BSP_ENET_INSTANCE, ENET_PHY_READ, address, PHY_REG_BCR, &bcr);
        /* BSR链路位具有锁存特性，连续读取两次取得当前状态。 */
        (void)enet_phy_write_read(BSP_ENET_INSTANCE, ENET_PHY_READ, address, PHY_REG_BSR, &bsr);
        (void)enet_phy_write_read(BSP_ENET_INSTANCE, ENET_PHY_READ, address, PHY_REG_BSR, &bsr);
        (void)enet_phy_write_read(BSP_ENET_INSTANCE, ENET_PHY_READ, address, 0x11U, &phy_status);

        {
            char line[176];
            int length = snprintf(line,
                                  sizeof(line),
                                  "[网络][PHY] 地址=%u ID1=0x%04X ID2=0x%04X BCR=0x%04X BSR=0x%04X PHYSTS=0x%04X 链路=%s\r\n",
                                  (unsigned int)address,
                                  (unsigned int)id1,
                                  (unsigned int)id2,
                                  (unsigned int)bcr,
                                  (unsigned int)bsr,
                                  (unsigned int)phy_status,
                                  ((bsr & PHY_LINKED_STATUS) != 0U) ? "已连接" : "未连接");
            if(length > 0) {
                netconf_log_text(line);
            }
        }
        break;
    }

    if(detected == 0U) {
        char line[192];
        int length;

        id1 = 0xFFFFU;
        id2 = 0xFFFFU;
        bcr = 0xFFFFU;
        bsr = 0xFFFFU;
        (void)enet_phy_write_read(BSP_ENET_INSTANCE, ENET_PHY_READ,
                                  BSP_CLOCK_RMII_PHY_ADDRESS, 2U, &id1);
        (void)enet_phy_write_read(BSP_ENET_INSTANCE, ENET_PHY_READ,
                                  BSP_CLOCK_RMII_PHY_ADDRESS, 3U, &id2);
        (void)enet_phy_write_read(BSP_ENET_INSTANCE, ENET_PHY_READ,
                                  BSP_CLOCK_RMII_PHY_ADDRESS, PHY_REG_BCR, &bcr);
        (void)enet_phy_write_read(BSP_ENET_INSTANCE, ENET_PHY_READ,
                                  BSP_CLOCK_RMII_PHY_ADDRESS, PHY_REG_BSR, &bsr);
        length = snprintf(line,
                          sizeof(line),
                          "[网络][PHY] MDIO无有效响应：地址%u ID1=0x%04X ID2=0x%04X BCR=0x%04X BSR=0x%04X HCLK=%lu PHY_CTL=0x%08lX\r\n",
                          (unsigned int)BSP_CLOCK_RMII_PHY_ADDRESS,
                          (unsigned int)id1,
                          (unsigned int)id2,
                          (unsigned int)bcr,
                          (unsigned int)bsr,
                          (unsigned long)BSP_CLOCK_AHB_HZ,
                          (unsigned long)ENET_MAC_PHY_CTL(BSP_ENET_INSTANCE));
        if(length > 0) {
            netconf_log_text(line);
        }
        netconf_log_text("[网络][PHY] 请检查AVDD33/DVDD_REG、PA3复位、PC1/MDC、PA2/MDIO及MDIO外部上拉\r\n");
    } else if(g_runtime_phy_address != BSP_CLOCK_RMII_PHY_ADDRESS) {
        char line[112];
        int length = snprintf(line,
                              sizeof(line),
                              "[网络][PHY] 配置地址=%u，实际检测地址=%u，运行时采用检测地址\r\n",
                              (unsigned int)BSP_CLOCK_RMII_PHY_ADDRESS,
                              (unsigned int)g_runtime_phy_address);
        if(length > 0) {
            netconf_log_text(line);
        }
    }
}
#endif

static void netconf_tcpip_init_done(void *arg)
{
    (void)arg;
    g_lwip_ready = 1U;
}

static void netconf_netif_status_cb(struct netif *netif)
{
    netconf_log_state("接口状态变化", netif);
}

static void netconf_netif_link_cb(struct netif *netif)
{
    netconf_log_state("物理链路变化", netif);
}

uint8_t netconf_link_refresh(void)
{
    uint16_t phy_value = 0U;
    uint8_t link_up = 0U;
    uint8_t phy_status_valid = 0U;

    if(g_netconf_initialized == 0U) {
        return 0U;
    }

#if (BSP_CORE_BOARD_PHY_MODEL == BSP_CORE_BOARD_PHY_FORCE_100M_FULL)
    (void)phy_value;
    netif_set_link_up(&g_rmii_netif);
    link_up = 1U;
#else
    /* BSR链路状态位可能锁存掉线事件，读取两次后使用第二次结果。 */
    if(SUCCESS == enet_phy_write_read(BSP_ENET_INSTANCE, ENET_PHY_READ, g_runtime_phy_address, PHY_REG_BSR, &phy_value)) {
        (void)enet_phy_write_read(BSP_ENET_INSTANCE, ENET_PHY_READ, g_runtime_phy_address, PHY_REG_BSR, &phy_value);
        /* 0x0000/0xFFFF是SMI无有效从机时的典型读值，不能据此判断链路。 */
        if((phy_value != 0U) && (phy_value != 0xFFFFU)) {
            phy_status_valid = 1U;
            link_up = ((phy_value & PHY_LINKED_STATUS) != 0U) ? 1U : 0U;
        }
    }

    /*
     * 当前硬件的RMII数据通道可以正常收发，但MDIO偶尔读取不到有效BSR。
     * 已经收到过真实以太网帧时，说明PHY、网线和MAC数据通道均处于工作状态，
     * 此时不能仅因MDIO无效就把netif标记为断开，否则TCP客户端永远不会connect。
     */
    if((phy_status_valid == 0U) && (g_enet_rx_frame_count != 0U)) {
        link_up = 1U;
    }

    if(link_up != 0U) {
        netif_set_link_up(&g_rmii_netif);
    } else {
        netif_set_link_down(&g_rmii_netif);
    }
#endif
    if(g_last_link_up != link_up) {
        g_last_link_up = link_up;
        if(link_up != 0U) {
            netconf_log_text("[网络] 物理链路已连接\r\n");
        } else {
            netconf_log_text("[网络] 物理链路已断开\r\n");
        }
    }

    return link_up;
}

void netconf_phy_reset(void)
{
#if (BSP_CORE_BOARD_PHY_MODEL == BSP_CORE_BOARD_PHY_YT8512H)
    /* YT8512H复位脚PA3通过CN1-3连接PHYRSTB，不会影响USB路径。
     * 关键：必须先使能GPIOA时钟，否则所有GPIO操作无效。
     * 此前 netconf_phy_reset() 在 enet_system_setup() 之前被调用，
     * GPIOA时钟未使能会导致PHY未被MCU复位。 */
    rcu_periph_clock_enable(BSP_CORE_BOARD_PHY_RESET_CLOCK);
    gpio_mode_set(BSP_CORE_BOARD_PHY_RESET_PORT, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE, BSP_CORE_BOARD_PHY_RESET_PIN);
    gpio_output_options_set(BSP_CORE_BOARD_PHY_RESET_PORT, GPIO_OTYPE_PP, GPIO_OSPEED_60MHZ, BSP_CORE_BOARD_PHY_RESET_PIN);
    gpio_bit_reset(BSP_CORE_BOARD_PHY_RESET_PORT, BSP_CORE_BOARD_PHY_RESET_PIN);
    vTaskDelay(pdMS_TO_TICKS(20U));    /* YT8512H 要求 RESET_N 低电平 ≥ 10ms */
    gpio_bit_set(BSP_CORE_BOARD_PHY_RESET_PORT, BSP_CORE_BOARD_PHY_RESET_PIN);
    vTaskDelay(pdMS_TO_TICKS(50U));    /* 释放后等待 PHY 数字逻辑和时钟稳定 */
    if(gpio_input_bit_get(BSP_CORE_BOARD_PHY_RESET_PORT,
                          BSP_CORE_BOARD_PHY_RESET_PIN) != RESET) {
        netconf_log_text("[网络][PHY] RESET_N(PA3)=高，PHY已释放复位\r\n");
    } else {
        netconf_log_text("[网络][PHY] RESET_N(PA3)=低，PHY仍处于复位状态\r\n");
    }
#else
    /* Board evidence shows driving the configured reset pin causes the whole
       system/USB path to drop. Skip external PHY reset until the schematic
       mapping is verified, and rely on MDIO/MAC init to bring the PHY up. */
#endif
}

uint8_t netconf_init(void)
{
    ip_addr_t ipaddr;
    ip_addr_t netmask;
    ip_addr_t gateway;
    uint32_t wait_ms = 0U;

    if(g_netconf_initialized != 0U) {
        return 1U;
    }

    netconf_log_text("[网络] 已进入网络初始化，等待PHY时钟稳定\r\n");
    /* YT8512H 从 GPIO 复位到建立稳定链路需要约 100~300ms，
       确保 PHY 数字逻辑和时钟稳定后再初始化 MAC/DMA。 */
    vTaskDelay(pdMS_TO_TICKS(200U));
    netconf_log_text("[网络] PHY稳定等待完成\r\n");

    netconf_log_text("[网络] 开始配置RMII引脚、ENET MAC和DMA\r\n");
    /* 让高优先级USB任务先发出本阶段标记；若随后异常，可据最后日志定位。 */
    vTaskDelay(pdMS_TO_TICKS(100U));
    enet_system_setup();
    if(enet_init_status == 0U) {
        char diag_line[96];
        int len = snprintf(diag_line,
                           sizeof(diag_line),
                           "[网络] ENET初始化失败，状态=%lu，诊断步骤=0x%02X\r\n",
                           (unsigned long)enet_init_status,
                           (unsigned int)g_enet_init_stage);
        if(len > 0) {
            netconf_log_text(diag_line);
        }
        return 0U;
    }
    netconf_log_text("[网络] ENET MAC和DMA初始化完成\r\n");
#if (APP_NET_PHY_ADDRESS_SCAN_ENABLE != 0U)
    netconf_phy_detect_and_log();
#else
    /*
     * 正常启动不需要遍历全部MDIO地址。直接采用板级PHY地址，避免诊断扫描
     * 干扰正在运行的实时采样任务；链路状态仍会在netif初始化后正常读取。
     */
    g_runtime_phy_address = BSP_CLOCK_RMII_PHY_ADDRESS;
#endif

    if(g_lwip_ready == 0U) {
        tcpip_init(netconf_tcpip_init_done, NULL);
        while((g_lwip_ready == 0U) && (wait_ms < 1000U)) {
            vTaskDelay(pdMS_TO_TICKS(10U));
            wait_ms += 10U;
        }
    }

    if(g_lwip_ready == 0U) {
        netconf_log_text("[网络] TCP/IP协议栈初始化超时\r\n");
        return 0U;
    }
    netconf_log_text("[网络] TCP/IP协议栈初始化完成，开始添加网络接口\r\n");

    const app_storage_network_t *config = app_network_config_active();
    IP4_ADDR(ip_2_ip4(&ipaddr), config->ip[0], config->ip[1], config->ip[2], config->ip[3]);
    IP4_ADDR(ip_2_ip4(&netmask), config->mask[0], config->mask[1], config->mask[2], config->mask[3]);
    IP4_ADDR(ip_2_ip4(&gateway), config->gateway[0], config->gateway[1], config->gateway[2], config->gateway[3]);

    memset(&g_rmii_netif, 0, sizeof(g_rmii_netif));
    if(netif_add(&g_rmii_netif, ip_2_ip4(&ipaddr), ip_2_ip4(&netmask), ip_2_ip4(&gateway),
                 (void *)config->mac, ethernetif_init, tcpip_input) == NULL) {
        netconf_log_text("[网络] lwIP网络接口添加失败\r\n");
        return 0U;
    }

    netif_set_default(&g_rmii_netif);
    netif_set_status_callback(&g_rmii_netif, netconf_netif_status_cb);
    netif_set_link_callback(&g_rmii_netif, netconf_netif_link_cb);
    /* 禁止软件强制报连接，初始置为断开后再读取PHY真实BSR状态。 */
    netif_set_link_down(&g_rmii_netif);
    netif_set_up(&g_rmii_netif);

    g_netconf_initialized = 1U;
    (void)netconf_link_refresh();
    netconf_log_state("初始化完成", &g_rmii_netif);
    return 1U;
}

void netconf_poll(void)
{
    uint32_t rx_length;
    TickType_t now_tick;

    if(g_netconf_initialized == 0U) {
        return;
    }

    (void)netconf_link_refresh();

    rx_length = enet_rxframe_size_get(BSP_ENET_INSTANCE);
    if(rx_length != 0U) {
        if(g_first_rx_reported == 0U) {
            char first_rx_line[128];
            int length;

            g_first_rx_reported = 1U;
            length = snprintf(first_rx_line,
                              sizeof(first_rx_line),
                              "[网络][DMA] 检测到首个接收帧，长度=%lu，DMA_STAT=0x%08lX\r\n",
                              (unsigned long)rx_length,
                              (unsigned long)ENET_DMA_STAT(BSP_ENET_INSTANCE));
            if(length > 0) {
                netconf_log_text(first_rx_line);
            }
            /* 保证异常发生在接收复制路径时，首帧标记已经由USB任务发出。 */
            vTaskDelay(pdMS_TO_TICKS(20U));
        }
        ethernetif_input(&g_rmii_netif);
    }

    /* 每3秒输出一次DMA摘要，既能观察收发是否推进，也不会逐包刷屏。 */
    now_tick = xTaskGetTickCount();
    if((now_tick - g_last_dma_report_tick) >= pdMS_TO_TICKS(3000U)) {
        char dma_line[160];
        int length;

        g_last_dma_report_tick = now_tick;
        length = snprintf(dma_line,
                          sizeof(dma_line),
                          "[网络][DMA] TX=%lu(末帧%luB) RX=%lu(末帧%luB) STAT=0x%08lX\r\n",
                          (unsigned long)g_enet_tx_frame_count,
                          (unsigned long)g_enet_tx_last_len,
                          (unsigned long)g_enet_rx_frame_count,
                          (unsigned long)g_enet_rx_last_len,
                          (unsigned long)ENET_DMA_STAT(BSP_ENET_INSTANCE));
        if(length > 0) {
            netconf_log_text(dma_line);
        }
    }
}
