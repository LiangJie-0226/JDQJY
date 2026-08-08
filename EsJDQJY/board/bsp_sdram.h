#ifndef BSP_SDRAM_H
#define BSP_SDRAM_H

/*
 * 文件功能：核心板外置 SDRAM 的板级驱动接口。
 * 硬件型号：W9825G6KH-6I，16 位数据总线，容量 256Mbit（32MB）。
 * 连接方式：GD32H759 EXMC SDRAM Device0。
 *
 * 使用原则：
 * 1. 必须先调用 bsp_sdram_init()，且返回 BSP_SDRAM_OK 后才能访问 SDRAM。
 * 2. 当前链接脚本没有把普通变量、任务栈或 FreeRTOS 堆放入 SDRAM；业务层需要
 *    大块缓存时，应通过 bsp_sdram_address() 获取映射地址并自行管理内存分区。
 * 3. SDRAM MPU 区域启用了 D-Cache。若后续 DMA 直接访问 SDRAM，必须在 DMA
 *    前后执行对应的 Cache Clean/Invalidate，或者单独划分不可缓存 MPU 区域。
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* EXMC SDRAM Device0 的固定存储器映射起始地址。 */
#define BSP_SDRAM_BASE_ADDRESS    0xC0000000UL
/* W9825G6KH-6I 总容量：32MB。 */
#define BSP_SDRAM_SIZE_BYTES      0x02000000UL

/* SDRAM 板级驱动统一状态码。 */
typedef enum {
    BSP_SDRAM_OK = 0,                  /* 初始化或自检成功。 */
    BSP_SDRAM_ERROR_TIMEOUT = -1,      /* 等待 EXMC 控制器空闲超时。 */
    BSP_SDRAM_ERROR_TEST = -2          /* SDRAM 数据写入、回读比较失败。 */
} bsp_sdram_status_t;

/* 初始化 GPIO、EXMC、SDRAM 命令时序，并自动执行一次非破坏性自检。 */
bsp_sdram_status_t bsp_sdram_init(void);
/* 备份首 256 字节、写测试图样、回读验证并恢复原数据。 */
bsp_sdram_status_t bsp_sdram_self_test(void);
/* 返回 1 表示初始化和自检均成功，返回 0 表示当前不可安全使用。 */
uint8_t bsp_sdram_ready(void);
/* 将 0~32MB-1 的相对偏移转换为 CPU 地址；未就绪或越界时返回 NULL。 */
void *bsp_sdram_address(uint32_t offset);

#ifdef __cplusplus
}
#endif

#endif /* BSP_SDRAM_H */
