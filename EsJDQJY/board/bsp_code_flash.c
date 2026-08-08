#include "bsp_code_flash.h"
#include "gd32h7xx.h"
#include <stddef.h>

/*
 * Code Flash 驱动说明：
 * 当前硬件无法把 PA5 复用为 OSPIM_P0_SCK，因此通过普通 GPIO 模拟 SPI
 * mode 0（CPOL=0、CPHA=0）。Flash 仍工作在标准单线 SPI 模式：IO0 作为
 * MOSI，IO1 作为 MISO，IO2/WP# 和 IO3/HOLD# 始终保持高电平。
 *
 * 该驱动是同步阻塞式底层驱动，所有事务都在调用者上下文完成。后续若多个
 * FreeRTOS 任务共享 Code Flash，应在更高层使用互斥锁串行化访问。
 */

/* W25Q64JV 标准单线 SPI 指令。 */
#define CODE_FLASH_CMD_JEDEC_ID          0x9FU
#define CODE_FLASH_CMD_READ_STATUS       0x05U
#define CODE_FLASH_CMD_WRITE_ENABLE      0x06U
#define CODE_FLASH_CMD_READ_DATA         0x03U
#define CODE_FLASH_CMD_PAGE_PROGRAM      0x02U
#define CODE_FLASH_CMD_SECTOR_ERASE      0x20U

#define CODE_FLASH_STATUS_BUSY           0x01U       /* 状态寄存器 BUSY 位，1 表示芯片内部忙。 */
#define CODE_FLASH_BUSY_TIMEOUT          12000000UL  /* 编程/擦除轮询保护上限，避免永久阻塞。 */

/*
 * 原理图连接：PA5=CLK、PB6=CS#、PB1=IO0、PB0=IO1、PB13=IO2/WP#、
 * PA6=IO3/HOLD#。由于 PA5 不是 GD32H759 的 OSPIM_P0_SCK 引脚，
 * 当前板卡版本使用 GPIO 模拟 mode-0 SPI 作为软件兼容方案。
 */
#define CODE_FLASH_CLK_PORT              GPIOA
#define CODE_FLASH_CLK_PIN               GPIO_PIN_5
#define CODE_FLASH_IO3_PORT              GPIOA
#define CODE_FLASH_IO3_PIN               GPIO_PIN_6
#define CODE_FLASH_CS_PORT               GPIOB
#define CODE_FLASH_CS_PIN                GPIO_PIN_6
#define CODE_FLASH_MOSI_PORT             GPIOB
#define CODE_FLASH_MOSI_PIN              GPIO_PIN_1
#define CODE_FLASH_MISO_PORT             GPIOB
#define CODE_FLASH_MISO_PIN              GPIO_PIN_0
#define CODE_FLASH_IO2_PORT              GPIOB
#define CODE_FLASH_IO2_PIN               GPIO_PIN_13

static uint8_t s_code_flash_ready;       /* JEDEC ID 校验成功后置 1。 */
static uint32_t s_code_flash_jedec_id;   /* 保存实际读值，便于串口诊断接线问题。 */

/* 拉低片选，开始一条新的 SPI 指令。 */
static void bsp_code_flash_cs_low(void)
{
    gpio_bit_reset(CODE_FLASH_CS_PORT, CODE_FLASH_CS_PIN);
}

/* 拉高片选，结束当前指令并让 Flash 开始执行内部操作。 */
static void bsp_code_flash_cs_high(void)
{
    gpio_bit_set(CODE_FLASH_CS_PORT, CODE_FLASH_CS_PIN);
}

/*
 * 使用 GPIO 发送并接收一个字节。
 * mode 0 时：时钟空闲为低；下降沿前准备 MOSI；上升沿采样 MISO。
 * 数据按 MSB first 传输，每一轮同时移出一位并移入一位。
 */
static uint8_t bsp_code_flash_transfer_byte(uint8_t transmit)
{
    uint8_t receive = 0U;
    uint8_t bit;

    for(bit = 0U; bit < 8U; bit++) {
        /* 在 SCK 仍为低电平时输出当前最高位，满足建立时间。 */
        if(0U != (transmit & 0x80U)) {
            gpio_bit_set(CODE_FLASH_MOSI_PORT, CODE_FLASH_MOSI_PIN);
        } else {
            gpio_bit_reset(CODE_FLASH_MOSI_PORT, CODE_FLASH_MOSI_PIN);
        }
        __NOP();
        /* 产生上升沿，并在高电平期间采样 IO1/MISO。 */
        gpio_bit_set(CODE_FLASH_CLK_PORT, CODE_FLASH_CLK_PIN);
        receive <<= 1U;
        if(SET == gpio_input_bit_get(CODE_FLASH_MISO_PORT, CODE_FLASH_MISO_PIN)) {
            receive |= 1U;
        }
        __NOP();
        /* 拉回低电平，完成一个 SPI 时钟周期并准备下一位。 */
        gpio_bit_reset(CODE_FLASH_CLK_PORT, CODE_FLASH_CLK_PIN);
        transmit <<= 1U;
    }
    return receive;
}

/* W25Q64 使用 24 位地址，按高字节到低字节依次发送。 */
static void bsp_code_flash_send_address(uint32_t address)
{
    (void)bsp_code_flash_transfer_byte((uint8_t)(address >> 16U));
    (void)bsp_code_flash_transfer_byte((uint8_t)(address >> 8U));
    (void)bsp_code_flash_transfer_byte((uint8_t)address);
}

/* 读取状态寄存器1；当前仅使用 bit0/BUSY 判断内部操作是否完成。 */
static uint8_t bsp_code_flash_read_status(void)
{
    uint8_t status;

    bsp_code_flash_cs_low();
    (void)bsp_code_flash_transfer_byte(CODE_FLASH_CMD_READ_STATUS);
    status = bsp_code_flash_transfer_byte(0xFFU);
    bsp_code_flash_cs_high();
    return status;
}

/*
 * 轮询 BUSY 位直到 Flash 空闲。
 * 页编程和扇区擦除在 CS# 拉高后才真正开始，函数返回前必须等待完成，
 * 否则紧接着发送的新指令可能被器件忽略。
 */
static bsp_code_flash_status_t bsp_code_flash_wait_idle(void)
{
    uint32_t timeout = CODE_FLASH_BUSY_TIMEOUT;

    while(0U != (bsp_code_flash_read_status() & CODE_FLASH_STATUS_BUSY)) {
        if(0U == timeout) {
            return BSP_CODE_FLASH_ERROR_TIMEOUT;
        }
        timeout--;
    }
    return BSP_CODE_FLASH_OK;
}

/*
 * 发送 Write Enable(0x06)，置位状态寄存器中的 WEL。
 * WEL 会在一次编程或擦除操作结束后自动清零，所以每次写/擦前都必须重发。
 */
static void bsp_code_flash_write_enable(void)
{
    bsp_code_flash_cs_low();
    (void)bsp_code_flash_transfer_byte(CODE_FLASH_CMD_WRITE_ENABLE);
    bsp_code_flash_cs_high();
}

/* 读取 Manufacturer ID、Memory Type、Capacity 三个字节并组合为 24 位 ID。 */
static uint32_t bsp_code_flash_read_id_raw(void)
{
    uint32_t id;

    bsp_code_flash_cs_low();
    (void)bsp_code_flash_transfer_byte(CODE_FLASH_CMD_JEDEC_ID);
    id = (uint32_t)bsp_code_flash_transfer_byte(0xFFU) << 16U;
    id |= (uint32_t)bsp_code_flash_transfer_byte(0xFFU) << 8U;
    id |= bsp_code_flash_transfer_byte(0xFFU);
    bsp_code_flash_cs_high();
    return id;
}

bsp_code_flash_status_t bsp_code_flash_init(void)
{
    /* 每次重新初始化都先清除旧状态，防止上一次成功结果被错误沿用。 */
    s_code_flash_ready = 0U;
    s_code_flash_jedec_id = 0U;

    rcu_periph_clock_enable(RCU_GPIOA);
    rcu_periph_clock_enable(RCU_GPIOB);

    /*
     * 切换 GPIO 为输出模式前先预装载安全电平：CS#/WP#/HOLD# 为高，CLK 为低。
     * 这样可避免模式切换瞬间产生伪片选、伪时钟或意外写保护/暂停信号。
     */
    gpio_bit_set(CODE_FLASH_CS_PORT, CODE_FLASH_CS_PIN);
    gpio_bit_set(CODE_FLASH_IO2_PORT, CODE_FLASH_IO2_PIN);
    gpio_bit_set(CODE_FLASH_IO3_PORT, CODE_FLASH_IO3_PIN);
    gpio_bit_reset(CODE_FLASH_CLK_PORT, CODE_FLASH_CLK_PIN);
    gpio_mode_set(GPIOA, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE,
                  CODE_FLASH_CLK_PIN | CODE_FLASH_IO3_PIN);
    gpio_output_options_set(GPIOA, GPIO_OTYPE_PP, GPIO_OSPEED_85MHZ,
                            CODE_FLASH_CLK_PIN | CODE_FLASH_IO3_PIN);
    gpio_mode_set(GPIOB, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE,
                  CODE_FLASH_CS_PIN | CODE_FLASH_MOSI_PIN | CODE_FLASH_IO2_PIN);
    gpio_output_options_set(GPIOB, GPIO_OTYPE_PP, GPIO_OSPEED_85MHZ,
                            CODE_FLASH_CS_PIN | CODE_FLASH_MOSI_PIN | CODE_FLASH_IO2_PIN);
    /* MISO 设为带上拉输入；Flash 未驱动时可避免总线悬空产生随机读值。 */
    gpio_mode_set(CODE_FLASH_MISO_PORT, GPIO_MODE_INPUT, GPIO_PUPD_PULLUP,
                  CODE_FLASH_MISO_PIN);

    bsp_code_flash_cs_high();

    /* 初始化阶段只读取 ID，不执行任何写入或擦除，因此不会改变 Flash 内容。 */
    s_code_flash_jedec_id = bsp_code_flash_read_id_raw();
    if(BSP_CODE_FLASH_EXPECTED_ID != s_code_flash_jedec_id) {
        return BSP_CODE_FLASH_ERROR_ID;
    }
    s_code_flash_ready = 1U;
    return BSP_CODE_FLASH_OK;
}

uint8_t bsp_code_flash_ready(void)
{
    return s_code_flash_ready;
}

uint32_t bsp_code_flash_jedec_id(void)
{
    return s_code_flash_jedec_id;
}

bsp_code_flash_status_t bsp_code_flash_read(uint32_t address,
                                             uint8_t *data,
                                             uint32_t length)
{
    uint32_t index;

    /* 先用“length > size-address”检查，避免 address+length 整数溢出。 */
    if((NULL == data) || (address >= BSP_CODE_FLASH_SIZE_BYTES) ||
       (length > (BSP_CODE_FLASH_SIZE_BYTES - address))) {
        return BSP_CODE_FLASH_ERROR_ARGUMENT;
    }
    if(0U == s_code_flash_ready) {
        return BSP_CODE_FLASH_ERROR_NOT_READY;
    }
    if(0U == length) {
        return BSP_CODE_FLASH_OK;
    }

    /* 指令格式：03h + 24位地址 + 连续数据；读取过程允许自然跨页/跨扇区。 */
    bsp_code_flash_cs_low();
    (void)bsp_code_flash_transfer_byte(CODE_FLASH_CMD_READ_DATA);
    bsp_code_flash_send_address(address);
    for(index = 0U; index < length; index++) {
        data[index] = bsp_code_flash_transfer_byte(0xFFU);
    }
    bsp_code_flash_cs_high();
    return BSP_CODE_FLASH_OK;
}

bsp_code_flash_status_t bsp_code_flash_program(uint32_t address,
                                                const uint8_t *data,
                                                uint32_t length)
{
    uint32_t page_length;
    uint32_t index;
    bsp_code_flash_status_t status;

    if((NULL == data) || (address >= BSP_CODE_FLASH_SIZE_BYTES) ||
       (length > (BSP_CODE_FLASH_SIZE_BYTES - address))) {
        return BSP_CODE_FLASH_ERROR_ARGUMENT;
    }
    if(0U == s_code_flash_ready) {
        return BSP_CODE_FLASH_ERROR_NOT_READY;
    }

    /*
     * Page Program 不能跨越 256B 物理页，否则页内地址会回卷并覆盖本页开头。
     * 因此每轮只发送“当前地址到页尾”和“剩余长度”两者中的较小值。
     */
    while(length > 0U) {
        page_length = BSP_CODE_FLASH_PAGE_SIZE - (address % BSP_CODE_FLASH_PAGE_SIZE);
        if(page_length > length) {
            page_length = length;
        }
        /* 每一页编程前都必须重新置 WEL，编程完成后器件会自动清除该位。 */
        bsp_code_flash_write_enable();
        bsp_code_flash_cs_low();
        (void)bsp_code_flash_transfer_byte(CODE_FLASH_CMD_PAGE_PROGRAM);
        bsp_code_flash_send_address(address);
        for(index = 0U; index < page_length; index++) {
            (void)bsp_code_flash_transfer_byte(data[index]);
        }
        bsp_code_flash_cs_high();
        /* 等待芯片内部高压编程完成，再处理下一页。 */
        status = bsp_code_flash_wait_idle();
        if(BSP_CODE_FLASH_OK != status) {
            return status;
        }
        address += page_length;
        data += page_length;
        length -= page_length;
    }
    return BSP_CODE_FLASH_OK;
}

bsp_code_flash_status_t bsp_code_flash_erase_sector(uint32_t address)
{
    if(address >= BSP_CODE_FLASH_SIZE_BYTES) {
        return BSP_CODE_FLASH_ERROR_ARGUMENT;
    }
    if(0U == s_code_flash_ready) {
        return BSP_CODE_FLASH_ERROR_NOT_READY;
    }

    /* 向下对齐到 4KB 扇区首地址；调用者传入扇区内任意地址均擦除整个扇区。 */
    address &= ~(BSP_CODE_FLASH_SECTOR_SIZE - 1U);
    bsp_code_flash_write_enable();
    bsp_code_flash_cs_low();
    (void)bsp_code_flash_transfer_byte(CODE_FLASH_CMD_SECTOR_ERASE);
    bsp_code_flash_send_address(address);
    bsp_code_flash_cs_high();
    return bsp_code_flash_wait_idle();
}
