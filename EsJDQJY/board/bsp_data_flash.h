#ifndef BSP_DATA_FLASH_H
#define BSP_DATA_FLASH_H

/*
 * 文件功能：核心板 Data Flash 的板级驱动接口。
 * 硬件型号：W25Q256JVEIQ，容量 256Mbit（32MB）。
 * 硬件接口：SPI2，PA15=CS#、PC10=SCK、PC11=MISO、PC12=MOSI。
 *
 * 本驱动使用 0x13/0x12/0x21 专用 4 字节地址命令，避免修改器件的全局地址
 * 模式，因此复位和其他主机访问时不会依赖“是否已进入 4-byte mode”的状态。
 *
 * NOR Flash 编程前必须保证目标位为 1；需要覆盖已有数据时，应先擦除对应
 * 4KB 扇区。当前接口是底层阻塞式接口，后续存储服务层应负责分区、CRC、
 * 掉电保护以及 FreeRTOS 多任务互斥。
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BSP_DATA_FLASH_SIZE_BYTES       0x02000000UL /* 32MB 地址空间。 */
#define BSP_DATA_FLASH_SECTOR_SIZE      4096U        /* 最小擦除单位：4KB。 */
#define BSP_DATA_FLASH_PAGE_SIZE        256U         /* 单次页编程边界：256B。 */
#define BSP_DATA_FLASH_EXPECTED_ID      0x00EF4019UL /* Winbond W25Q256JV JEDEC ID。 */

/* Data Flash 驱动状态码。 */
typedef enum {
    BSP_DATA_FLASH_OK = 0,                  /* 操作成功。 */
    BSP_DATA_FLASH_ERROR_ARGUMENT = -1,     /* 空指针、地址或长度越界。 */
    BSP_DATA_FLASH_ERROR_ID = -2,           /* JEDEC ID 与预期器件不一致。 */
    BSP_DATA_FLASH_ERROR_TIMEOUT = -3,      /* 编程或擦除忙等待超时。 */
    BSP_DATA_FLASH_ERROR_NOT_READY = -4,    /* 尚未完成初始化。 */
    BSP_DATA_FLASH_ERROR_SPI = -5           /* SPI 发送或接收标志等待超时。 */
} bsp_data_flash_status_t;

/* 配置 SPI2 和 GPIO，并读取 JEDEC ID；不会擦除或写入 Flash。 */
bsp_data_flash_status_t bsp_data_flash_init(void);
/* 返回驱动是否已经成功识别 W25Q256JV。 */
uint8_t bsp_data_flash_ready(void);
/* 返回初始化阶段读取到的 24 位 JEDEC ID。 */
uint32_t bsp_data_flash_jedec_id(void);
/* 从 32MB 地址空间连续读取，内部自动将超长读取拆成若干事务。 */
bsp_data_flash_status_t bsp_data_flash_read(uint32_t address, uint8_t *data, uint32_t length);
/* 连续写入并自动处理 256B 页边界；调用者负责预先擦除。 */
bsp_data_flash_status_t bsp_data_flash_program(uint32_t address,
                                               const uint8_t *data,
                                               uint32_t length);
/* 擦除 address 所在 4KB 扇区；整个扇区数据都会变为 0xFF。 */
bsp_data_flash_status_t bsp_data_flash_erase_sector(uint32_t address);

#ifdef __cplusplus
}
#endif

#endif /* BSP_DATA_FLASH_H */
