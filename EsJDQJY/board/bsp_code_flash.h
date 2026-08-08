#ifndef BSP_CODE_FLASH_H
#define BSP_CODE_FLASH_H

/*
 * 文件功能：核心板 Code Flash 的板级驱动接口。
 * 硬件型号：W25Q64JVSSIQ，容量 64Mbit（8MB）。
 *
 * 重要硬件限制：当前原理图把 Flash CLK 接到 PA5，但 PA5 不是 GD32H759 的
 * OSPIM_P0_SCK 引脚，所以当前版本使用 GPIO 模拟 SPI mode 0 访问器件。该方案
 * 可以完成识别、读取、写入和擦除，但速度低于硬件 OSPI，适合升级包和资源区，
 * 不适合高频实时日志。
 *
 * 写入约束：NOR Flash 只能把位从 1 写成 0。若需要把 0 恢复为 1，必须先擦除
 * 所在 4KB 扇区。调用者应自行管理分区、CRC、掉电保护和多任务互斥。
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BSP_CODE_FLASH_SIZE_BYTES       0x00800000UL /* 8MB 地址空间。 */
#define BSP_CODE_FLASH_SECTOR_SIZE      4096U        /* 最小擦除单位：4KB。 */
#define BSP_CODE_FLASH_PAGE_SIZE        256U         /* 单次页编程边界：256B。 */
#define BSP_CODE_FLASH_EXPECTED_ID      0x00EF4017UL /* Winbond W25Q64JV JEDEC ID。 */

/* Code Flash 驱动状态码。 */
typedef enum {
    BSP_CODE_FLASH_OK = 0,                  /* 操作成功。 */
    BSP_CODE_FLASH_ERROR_ARGUMENT = -1,     /* 空指针、地址或长度越界。 */
    BSP_CODE_FLASH_ERROR_ID = -2,           /* 实际 JEDEC ID 与预期型号不符。 */
    BSP_CODE_FLASH_ERROR_TIMEOUT = -3,      /* 页编程或扇区擦除忙等待超时。 */
    BSP_CODE_FLASH_ERROR_NOT_READY = -4     /* 尚未初始化，或初始化识别失败。 */
} bsp_code_flash_status_t;

/* 配置模拟 SPI GPIO，读取并核对 JEDEC ID；本函数不会擦除或写入 Flash。 */
bsp_code_flash_status_t bsp_code_flash_init(void);
/* 返回当前驱动是否已通过器件识别。 */
uint8_t bsp_code_flash_ready(void);
/* 返回初始化时读取到的 24 位 JEDEC ID，失败时也保留实际读值供诊断。 */
uint32_t bsp_code_flash_jedec_id(void);
/* 从指定地址连续读取数据，允许跨页、跨扇区。 */
bsp_code_flash_status_t bsp_code_flash_read(uint32_t address, uint8_t *data, uint32_t length);
/* 连续编程数据；驱动自动按 256B 页边界拆分，但不会自动擦除。 */
bsp_code_flash_status_t bsp_code_flash_program(uint32_t address,
                                               const uint8_t *data,
                                               uint32_t length);
/* 擦除 address 所在的整个 4KB 扇区；这是破坏性操作。 */
bsp_code_flash_status_t bsp_code_flash_erase_sector(uint32_t address);

#ifdef __cplusplus
}
#endif

#endif /* BSP_CODE_FLASH_H */
