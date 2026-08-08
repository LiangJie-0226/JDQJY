#ifndef __ETHERNETIF_H__
#define __ETHERNETIF_H__


#include "lwip/err.h"
#include "lwip/netif.h"

err_t ethernetif_init(struct netif *netif);
void ethernetif_input( void * pvParameters );

/*
 * ENET DMA运行统计，仅用于板级联调诊断。
 * 应用层通过netconf输出限频日志，不应直接修改这些计数值。
 */
extern volatile uint32_t g_enet_tx_frame_count;
extern volatile uint32_t g_enet_rx_frame_count;
extern volatile uint32_t g_enet_tx_last_len;
extern volatile uint32_t g_enet_rx_last_len;

#endif 
