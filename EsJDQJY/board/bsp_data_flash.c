#include "bsp_data_flash.h"
#include "gd32h7xx.h"
#include <stddef.h>

/*
 * Data Flash 驱动说明：
 * W25Q256JV 容量为 32MB，地址需要 25 位，普通 24 位地址无法覆盖高于 16MB
 * 的区域。本驱动直接使用带 4 字节地址的专用指令，不发送 Enter 4-Byte Address
 * Mode，避免器件全局模式状态影响 Bootloader、调试器或其他访问者。
 *
 * SPI2 使用软件 NSS，PA15 作为普通 GPIO 手动控制 CS#。每个事务都明确设置
 * GD32H7 SPI 当前传输字节数，并逐字节等待 TP/RP 标志，任何超时都会终止传输、
 * 释放 CS# 并重建 SPI2，保证下一次调用仍有恢复机会。
 */

/* W25Q256JV 指令；读、编程和擦除均选用 4 字节地址版本。 */
#define DATA_FLASH_CMD_JEDEC_ID           0x9FU
#define DATA_FLASH_CMD_READ_STATUS        0x05U
#define DATA_FLASH_CMD_WRITE_ENABLE       0x06U
#define DATA_FLASH_CMD_READ_DATA_4B       0x13U
#define DATA_FLASH_CMD_PAGE_PROGRAM_4B    0x12U
#define DATA_FLASH_CMD_SECTOR_ERASE_4B    0x21U

#define DATA_FLASH_STATUS_BUSY            0x01U       /* 状态寄存器1的 BUSY 位。 */
#define DATA_FLASH_SPI_TIMEOUT            100000UL    /* 单个 SPI 标志等待上限。 */
#define DATA_FLASH_BUSY_TIMEOUT           12000000UL  /* Flash 内部操作忙等待上限。 */
#define DATA_FLASH_READ_CHUNK             4096U       /* 单次读取事务最大数据长度。 */

/* 原理图固定连接：SPI2 + 手动片选 PA15。 */
#define DATA_FLASH_SPI                    SPI2
#define DATA_FLASH_SPI_CLOCK              RCU_SPI2
#define DATA_FLASH_CS_PORT                GPIOA
#define DATA_FLASH_CS_PIN                 GPIO_PIN_15
#define DATA_FLASH_SCK_PORT               GPIOC
#define DATA_FLASH_SCK_PIN                GPIO_PIN_10
#define DATA_FLASH_MISO_PORT              GPIOC
#define DATA_FLASH_MISO_PIN               GPIO_PIN_11
#define DATA_FLASH_MOSI_PORT              GPIOC
#define DATA_FLASH_MOSI_PIN               GPIO_PIN_12

static uint8_t s_data_flash_ready;       /* SPI 通信和 JEDEC ID 校验都成功后置 1。 */
static uint32_t s_data_flash_jedec_id;   /* 保存实际 ID，即使型号校验失败也可诊断。 */

/* 在有限循环次数内等待 SPI TP（可发送）或 RP（可接收）标志。 */
static uint8_t bsp_data_flash_wait_flag(uint32_t flag)
{
    uint32_t timeout = DATA_FLASH_SPI_TIMEOUT;

    while(timeout > 0U) {
        if(SET == spi_i2s_flag_get(DATA_FLASH_SPI, flag)) {
            return 1U;
        }
        timeout--;
    }
    return 0U;
}

/*
 * 初始化 SPI2：主机、全双工、8 位、MSB first、mode 0、软件 NSS。
 * 使用 16 分频保留较大时序裕量。spi_byte_access_enable() 使数据寄存器按字节
 * 访问，FIFO 阈值设为 1 字节，以便 RP 在每收到一个字节后及时置位。
 */
static void bsp_data_flash_spi_init(void)
{
    spi_parameter_struct config;

    rcu_periph_clock_enable(DATA_FLASH_SPI_CLOCK);
    spi_i2s_deinit(DATA_FLASH_SPI);
    spi_struct_para_init(&config);
    config.device_mode = SPI_MASTER;
    config.trans_mode = SPI_TRANSMODE_FULLDUPLEX;
    config.data_size = SPI_DATASIZE_8BIT;
    config.nss = SPI_NSS_SOFT;
    config.endian = SPI_ENDIAN_MSB;
    config.clock_polarity_phase = SPI_CK_PL_LOW_PH_1EDGE;
    config.prescale = SPI_PSC_16;
    spi_init(DATA_FLASH_SPI, &config);
    spi_byte_access_enable(DATA_FLASH_SPI);
    spi_fifo_threshold_level_set(DATA_FLASH_SPI, SPI_FIFO_TH_01DATA);
    spi_nss_internal_high(DATA_FLASH_SPI);
}

/*
 * 执行一次完整的 CS# 低电平 SPI 事务。
 *
 * prefix/prefix_length：必须提供，保存命令以及可选的 4 字节地址；
 * tx_data：非 NULL 时，在前缀后发送数据，供 Page Program 使用；
 * rx_data：非 NULL 时，保存前缀之后收到的数据，供 Read/Read Status 使用；
 * data_length：数据阶段长度。纯命令（例如 Write Enable）可以为 0。
 *
 * SPI 是全双工接口，每发送一个字节都会同时收到一个字节。前缀阶段的接收值
 * 没有业务意义，直接丢弃；读取数据时通过发送 0xFF 产生所需时钟。
 */
static bsp_data_flash_status_t bsp_data_flash_transaction(const uint8_t *prefix,
                                                           uint32_t prefix_length,
                                                           const uint8_t *tx_data,
                                                           uint8_t *rx_data,
                                                           uint32_t data_length)
{
    uint32_t index;
    uint32_t total = prefix_length + data_length;
    uint8_t transmit;
    uint8_t receive;

    if((NULL == prefix) || (0U == prefix_length) || (0U == total)) {
        return BSP_DATA_FLASH_ERROR_ARGUMENT;
    }

    /* 按 GD32H7 库示例，在 SPI 禁用时设置本次帧数，再启用并启动事务。 */
    spi_i2s_flag_clear(DATA_FLASH_SPI, SPI_STATC_ETC);
    spi_current_data_num_config(DATA_FLASH_SPI, total);
    spi_enable(DATA_FLASH_SPI);
    gpio_bit_reset(DATA_FLASH_CS_PORT, DATA_FLASH_CS_PIN);
    spi_master_transfer_start(DATA_FLASH_SPI, SPI_TRANS_START);

    for(index = 0U; index < total; index++) {
        /* 前缀优先；数据阶段根据 tx_data 决定发送业务数据还是虚拟字节。 */
        if(index < prefix_length) {
            transmit = prefix[index];
        } else if(NULL != tx_data) {
            transmit = tx_data[index - prefix_length];
        } else {
            transmit = 0xFFU;
        }

        /* TP 超时说明发送 FIFO/状态机异常：结束事务、释放器件并复位 SPI。 */
        if(0U == bsp_data_flash_wait_flag(SPI_FLAG_TP)) {
            spi_master_transfer_start(DATA_FLASH_SPI, SPI_TRANS_IDLE);
            gpio_bit_set(DATA_FLASH_CS_PORT, DATA_FLASH_CS_PIN);
            bsp_data_flash_spi_init();
            return BSP_DATA_FLASH_ERROR_SPI;
        }
        spi_i2s_data_transmit(DATA_FLASH_SPI, transmit);
        /* 每发送一个字节都必须取走对应接收字节，否则可能造成 RX FIFO 溢出。 */
        if(0U == bsp_data_flash_wait_flag(SPI_FLAG_RP)) {
            spi_master_transfer_start(DATA_FLASH_SPI, SPI_TRANS_IDLE);
            gpio_bit_set(DATA_FLASH_CS_PORT, DATA_FLASH_CS_PIN);
            bsp_data_flash_spi_init();
            return BSP_DATA_FLASH_ERROR_SPI;
        }
        receive = (uint8_t)spi_i2s_data_receive(DATA_FLASH_SPI);
        if((index >= prefix_length) && (NULL != rx_data)) {
            rx_data[index - prefix_length] = receive;
        }
    }

    /* RX FIFO 可读时，SPI 事务可能尚未结束。等待 ET 后再释放 CS#，
     * 避免写使能、擦除和紧随其后的状态读取跨事务干扰。 */
    if(0U == bsp_data_flash_wait_flag(SPI_FLAG_ET)) {
        spi_master_transfer_start(DATA_FLASH_SPI, SPI_TRANS_IDLE);
        gpio_bit_set(DATA_FLASH_CS_PORT, DATA_FLASH_CS_PIN);
        bsp_data_flash_spi_init();
        return BSP_DATA_FLASH_ERROR_SPI;
    }
    gpio_bit_set(DATA_FLASH_CS_PORT, DATA_FLASH_CS_PIN);
    spi_master_transfer_start(DATA_FLASH_SPI, SPI_TRANS_IDLE);
    spi_i2s_flag_clear(DATA_FLASH_SPI, SPI_STATC_ETC);
    spi_disable(DATA_FLASH_SPI);
    return BSP_DATA_FLASH_OK;
}

/* 生成“1字节命令 + 4字节大端地址”的统一指令头。 */
static void bsp_data_flash_address_header(uint8_t command,
                                          uint32_t address,
                                          uint8_t header[5])
{
    header[0] = command;
    header[1] = (uint8_t)(address >> 24U);
    header[2] = (uint8_t)(address >> 16U);
    header[3] = (uint8_t)(address >> 8U);
    header[4] = (uint8_t)address;
}

/*
 * 发送 Write Enable 并置位 WEL。WEL 在每次编程/擦除完成后会自动清零，
 * 所以不能只在初始化时发送一次。
 */
static bsp_data_flash_status_t bsp_data_flash_write_enable(void)
{
    uint8_t command = DATA_FLASH_CMD_WRITE_ENABLE;
    return bsp_data_flash_transaction(&command, 1U, NULL, NULL, 0U);
}

/* 读取状态寄存器1，供 BUSY 轮询使用。 */
static bsp_data_flash_status_t bsp_data_flash_read_status(uint8_t *status)
{
    uint8_t command = DATA_FLASH_CMD_READ_STATUS;
    return bsp_data_flash_transaction(&command, 1U, NULL, status, 1U);
}

/* 等待页编程或扇区擦除完成；同时向上传递底层 SPI 通信错误。 */
static bsp_data_flash_status_t bsp_data_flash_wait_idle(void)
{
    uint32_t timeout = DATA_FLASH_BUSY_TIMEOUT;
    uint8_t status;
    bsp_data_flash_status_t result;

    do {
        result = bsp_data_flash_read_status(&status);
        if(BSP_DATA_FLASH_OK != result) {
            return result;
        }
        if(0U == (status & DATA_FLASH_STATUS_BUSY)) {
            return BSP_DATA_FLASH_OK;
        }
        timeout--;
    } while(timeout > 0U);
    return BSP_DATA_FLASH_ERROR_TIMEOUT;
}

/* 读取并组合 Manufacturer ID、Memory Type、Capacity 三个 JEDEC 字节。 */
static bsp_data_flash_status_t bsp_data_flash_read_id_raw(uint32_t *id)
{
    uint8_t command = DATA_FLASH_CMD_JEDEC_ID;
    uint8_t bytes[3];
    bsp_data_flash_status_t status;

    status = bsp_data_flash_transaction(&command, 1U, NULL, bytes, sizeof(bytes));
    if(BSP_DATA_FLASH_OK == status) {
        *id = ((uint32_t)bytes[0] << 16U) |
              ((uint32_t)bytes[1] << 8U) |
              bytes[2];
    }
    return status;
}

bsp_data_flash_status_t bsp_data_flash_init(void)
{
    bsp_data_flash_status_t status;

    /* 清除旧状态，只有本轮初始化完整成功才重新置位 ready。 */
    s_data_flash_ready = 0U;
    s_data_flash_jedec_id = 0U;
    rcu_periph_clock_enable(RCU_GPIOA);
    rcu_periph_clock_enable(RCU_GPIOC);

    /* GPIO 方向切换前预装载 CS# 高电平，避免产生意外的低脉冲和伪命令。 */
    gpio_bit_set(DATA_FLASH_CS_PORT, DATA_FLASH_CS_PIN);
    gpio_mode_set(DATA_FLASH_CS_PORT, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE,
                  DATA_FLASH_CS_PIN);
    gpio_output_options_set(DATA_FLASH_CS_PORT, GPIO_OTYPE_PP, GPIO_OSPEED_85MHZ,
                            DATA_FLASH_CS_PIN);
    gpio_bit_set(DATA_FLASH_CS_PORT, DATA_FLASH_CS_PIN);

    /* PC10/11/12 使用 AF6，分别连接 SPI2_SCK/MISO/MOSI。 */
    gpio_af_set(GPIOC, GPIO_AF_6,
                DATA_FLASH_SCK_PIN | DATA_FLASH_MISO_PIN | DATA_FLASH_MOSI_PIN);
    gpio_mode_set(GPIOC, GPIO_MODE_AF, GPIO_PUPD_NONE,
                  DATA_FLASH_SCK_PIN | DATA_FLASH_MISO_PIN | DATA_FLASH_MOSI_PIN);
    gpio_output_options_set(GPIOC, GPIO_OTYPE_PP, GPIO_OSPEED_85MHZ,
                            DATA_FLASH_SCK_PIN | DATA_FLASH_MISO_PIN |
                            DATA_FLASH_MOSI_PIN);
    bsp_data_flash_spi_init();

    /* 上电初始化仅识别器件，不做写入或擦除，因此不会改变已有数据。 */
    status = bsp_data_flash_read_id_raw(&s_data_flash_jedec_id);
    if(BSP_DATA_FLASH_OK != status) {
        return status;
    }
    if(BSP_DATA_FLASH_EXPECTED_ID != s_data_flash_jedec_id) {
        return BSP_DATA_FLASH_ERROR_ID;
    }
    s_data_flash_ready = 1U;
    return BSP_DATA_FLASH_OK;
}

uint8_t bsp_data_flash_ready(void)
{
    return s_data_flash_ready;
}

uint32_t bsp_data_flash_jedec_id(void)
{
    return s_data_flash_jedec_id;
}

bsp_data_flash_status_t bsp_data_flash_read(uint32_t address,
                                             uint8_t *data,
                                             uint32_t length)
{
    uint8_t header[5];
    uint32_t chunk;
    bsp_data_flash_status_t status;

    /* 使用减法形式校验剩余空间，可避免 address+length 发生无符号溢出。 */
    if((NULL == data) || (address >= BSP_DATA_FLASH_SIZE_BYTES) ||
       (length > (BSP_DATA_FLASH_SIZE_BYTES - address))) {
        return BSP_DATA_FLASH_ERROR_ARGUMENT;
    }
    if(0U == s_data_flash_ready) {
        return BSP_DATA_FLASH_ERROR_NOT_READY;
    }

    /*
     * 将长数据按 4KB 拆分，限制 SPI 当前传输计数和单次阻塞时间。
     * 每一块都重新发送当前 4 字节地址，因此块与块之间不会丢失地址连续性。
     */
    while(length > 0U) {
        chunk = (length > DATA_FLASH_READ_CHUNK) ? DATA_FLASH_READ_CHUNK : length;
        bsp_data_flash_address_header(DATA_FLASH_CMD_READ_DATA_4B, address, header);
        status = bsp_data_flash_transaction(header, sizeof(header), NULL, data, chunk);
        if(BSP_DATA_FLASH_OK != status) {
            return status;
        }
        address += chunk;
        data += chunk;
        length -= chunk;
    }
    return BSP_DATA_FLASH_OK;
}

bsp_data_flash_status_t bsp_data_flash_program(uint32_t address,
                                                const uint8_t *data,
                                                uint32_t length)
{
    uint8_t header[5];
    uint32_t page_length;
    bsp_data_flash_status_t status;

    if((NULL == data) || (address >= BSP_DATA_FLASH_SIZE_BYTES) ||
       (length > (BSP_DATA_FLASH_SIZE_BYTES - address))) {
        return BSP_DATA_FLASH_ERROR_ARGUMENT;
    }
    if(0U == s_data_flash_ready) {
        return BSP_DATA_FLASH_ERROR_NOT_READY;
    }

    /*
     * W25Q Page Program 不能跨越 256B 页边界；跨页发送会在当前页内回卷。
     * 这里根据 address 的页内偏移自动拆包，调用者可以传入任意连续长度。
     */
    while(length > 0U) {
        page_length = BSP_DATA_FLASH_PAGE_SIZE - (address % BSP_DATA_FLASH_PAGE_SIZE);
        if(page_length > length) {
            page_length = length;
        }
        /* 每页编程前重新发送 Write Enable，确保 WEL 已置位。 */
        status = bsp_data_flash_write_enable();
        if(BSP_DATA_FLASH_OK != status) {
            return status;
        }
        bsp_data_flash_address_header(DATA_FLASH_CMD_PAGE_PROGRAM_4B, address, header);
        status = bsp_data_flash_transaction(header, sizeof(header), data, NULL, page_length);
        if(BSP_DATA_FLASH_OK != status) {
            return status;
        }
        /* 等内部编程完成后再进入下一页，避免后续指令在 BUSY 时被忽略。 */
        status = bsp_data_flash_wait_idle();
        if(BSP_DATA_FLASH_OK != status) {
            return status;
        }
        address += page_length;
        data += page_length;
        length -= page_length;
    }
    return BSP_DATA_FLASH_OK;
}

bsp_data_flash_status_t bsp_data_flash_erase_sector(uint32_t address)
{
    uint8_t header[5];
    bsp_data_flash_status_t status;

    if(address >= BSP_DATA_FLASH_SIZE_BYTES) {
        return BSP_DATA_FLASH_ERROR_ARGUMENT;
    }
    if(0U == s_data_flash_ready) {
        return BSP_DATA_FLASH_ERROR_NOT_READY;
    }

    /* 地址向下对齐到 4KB 边界；该调用会破坏整个扇区，不能只擦除单字节。 */
    address &= ~(BSP_DATA_FLASH_SECTOR_SIZE - 1U);
    status = bsp_data_flash_write_enable();
    if(BSP_DATA_FLASH_OK != status) {
        return status;
    }
    bsp_data_flash_address_header(DATA_FLASH_CMD_SECTOR_ERASE_4B, address, header);
    status = bsp_data_flash_transaction(header, sizeof(header), NULL, NULL, 0U);
    if(BSP_DATA_FLASH_OK != status) {
        return status;
    }
    return bsp_data_flash_wait_idle();
}
