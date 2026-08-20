/*!
    \file    bsp_amc131m02.c
    \brief   AMC131M02 双通道隔离ADC板级驱动

    \details AMC131M02不是“发送地址后立即返回数据”的普通SPI器件：
             - SPI固定使用Mode 1（CPOL=0、CPHA=1）；
             - 默认字长24位，命令和寄存器值左对齐到24位字；
             - 正常帧为响应、CH0、CH1、CRC共四个24位字；
             - RREG/WREG的响应在下一帧第一个字返回；
             - 输出CRC始终存在，输入CRC默认关闭。

             初始化严格按数据手册8.4.2节的电源顺序执行：保持CLKIN关闭，
             先等待DRDY由低变高以确认主侧POR完成和SPI可访问，再配置
             CLOCK/MODE/GAIN/DCDC寄存器并开启DCDC_EN；随后启动CLKIN，
             最后至少读取两次STATUS并轮询SEC_FAIL直至隔离侧电源稳定。
*/

#include "bsp_amc131m02.h"
#include "gd32h7xx.h"
#include <stddef.h>
#include <string.h>

#define BSP_AMC131M02_COMMAND_NULL               0x0000U
#define BSP_AMC131M02_COMMAND_RREG_BASE          0xA000U
#define BSP_AMC131M02_COMMAND_WREG_BASE          0x6000U
#define BSP_AMC131M02_RESPONSE_WREG_BASE         0x4000U
#define BSP_AMC131M02_STATUS_SEC_FAIL            (1U << 6U)
#define BSP_AMC131M02_ID_CHANNEL_COUNT_MASK      0x0F00U
#define BSP_AMC131M02_ID_CHANNEL_COUNT_SHIFT     8U
#define BSP_AMC131M02_POSITIVE_FULL_SCALE_CODE   8388608LL
/* 原理图中CH1线圈电压采样网络的固定衰减比为1:30。 */
#define BSP_AMC131M02_CH1_COIL_VOLTAGE_RATIO     30LL

/*
 * CH1_COIL分段校准参数。
 *
 * 为避免在嵌入式采样任务中引入double运算，所有参数均使用整数定点数：
 *
 *     校准值(uV) = 采样值(uV) * gain_ppm / 1000000 + offset_uv
 *
 * gain_ppm表示将实际斜率放大1000000倍；后续也可由应用层从Data Flash
 * 读取参数，再调用bsp_amc131m02_set_calibration()更新运行时副本。
 */
static const bsp_amc131m02_calibration_segment_t
s_amc131m02_default_calibration[BSP_AMC131M02_CALIBRATION_SEGMENT_COUNT] = {
    /* 0V~10V：1.956mV -> 0mV，9378.563mV -> 10000mV。 */
    {1956,     9378563,  1066484, -2086},
    /* 10V~20V：9378.563mV -> 10000mV，18762.376mV -> 20000mV。 */
    {9378563,  18762376, 1065665,  5595},
    /* 20V~30V：18762.376mV -> 20000mV，28146.941mV -> 30000mV。 */
    {18762376, 28146941, 1065579,  7197}
};

/* 运行时副本允许应用从Data Flash载入新参数，同时保持BSP不反向依赖应用层。 */
static bsp_amc131m02_calibration_segment_t
s_amc131m02_calibration[BSP_AMC131M02_CALIBRATION_SEGMENT_COUNT] = {
    {1956,     9378563,  1066484, -2086},
    {9378563,  18762376, 1065665,  5595},
    {18762376, 28146941, 1065579,  7197}
};

static uint8_t s_amc131m02_initialized;
static uint16_t s_amc131m02_device_id;
static uint16_t s_amc131m02_last_status;
static bsp_amc131m02_diagnostics_t s_amc131m02_diagnostics;
static bsp_amc131m02_health_t s_amc131m02_health;
/** @brief 保存最近一次SPI接收帧，供ID读取失败时输出原始总线证据。 */
static uint8_t s_amc131m02_last_rx[BSP_AMC131M02_FRAME_BYTES];
static uint32_t s_amc131m02_last_cycle;
static uint64_t s_amc131m02_accumulated_cycles;

#if (BSP_AMC131M02_CONFIG_ASYNC_DMA_ENABLE != 0U)
#define BSP_AMC131M02_DMA_CACHE_BYTES 32U
static uint8_t s_amc131m02_dma_tx[BSP_AMC131M02_DMA_CACHE_BYTES]
    __attribute__((aligned(32)));
static uint8_t s_amc131m02_dma_rx[2U][BSP_AMC131M02_DMA_CACHE_BYTES]
    __attribute__((aligned(32)));
static volatile uint8_t s_amc131m02_async_active;
static volatile uint8_t s_amc131m02_dma_busy;
static volatile uint8_t s_amc131m02_dma_write_index;
static volatile uint8_t s_amc131m02_dma_complete_index;
static volatile uint8_t s_amc131m02_dma_has_frame;
static volatile uint32_t s_amc131m02_dma_sequence;
static uint32_t s_amc131m02_dma_delivered_sequence;
#endif

static void bsp_amc131m02_delay_loops(uint32_t loops)
{
    volatile uint32_t index;
    for(index = 0U; index < loops; index++) {
        __NOP();
    }
}

/*
 * 使用Cortex-M7周期计数器产生与编译优化无关的微秒延时。周期计数器不可用
 * 时才回退到保守空循环；该接口仅用于上电时序，不进入正常采样热路径。
 */
static void bsp_amc131m02_delay_us(uint32_t delay_us)
{
#if defined(DWT_CTRL_CYCCNTENA_Msk) && defined(CoreDebug_DEMCR_TRCENA_Msk)
    uint32_t start;
    uint32_t cycles_per_us;
    uint32_t target_cycles;

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    cycles_per_us = SystemCoreClock / 1000000U;
    target_cycles = cycles_per_us * delay_us;
    start = DWT->CYCCNT;
    while((uint32_t)(DWT->CYCCNT - start) < target_cycles) {
        __NOP();
    }
#else
    bsp_amc131m02_delay_loops((SystemCoreClock / 4000000U) * delay_us);
#endif
}

static bsp_amc131m02_status_t bsp_amc131m02_record_error(
    bsp_amc131m02_status_t status)
{
    if(BSP_AMC131M02_OK != status) {
        s_amc131m02_diagnostics.last_error = status;
    }
    return status;
}

/* 采样调用间隔远小于CYCCNT约7秒回绕周期，因此差值累加可形成64位时间。 */
static uint64_t bsp_amc131m02_sample_time_us(void)
{
    uint32_t current_cycle = DWT->CYCCNT;

    s_amc131m02_accumulated_cycles +=
        (uint32_t)(current_cycle - s_amc131m02_last_cycle);
    s_amc131m02_last_cycle = current_cycle;
    return s_amc131m02_accumulated_cycles /
           (uint64_t)(SystemCoreClock / 1000000U);
}

/*
 * 等待主侧上电复位完成。
 *
 * 数据手册8.4.1.1规定：DVDD上电后，DRDY从低变高才表示tPOR结束、SPI
 * 接口可以通信；在此之前发送的任何SPI帧都会被器件忽略。这里必须等待
 * 物理引脚为高，不能复用bsp_amc131m02_data_ready()，因为后者把低电平
 * 解释为“转换数据就绪”，含义与上电阶段正好不同。
 */
static uint8_t bsp_amc131m02_wait_por_ready(void)
{
    uint32_t retry;

    for(retry = 0U; retry < BSP_AMC131M02_CONFIG_POR_READY_RETRIES; retry++) {
        if(SET == gpio_input_bit_get(BSP_AMC131M02_CONFIG_DRDY_PORT,
                                     BSP_AMC131M02_CONFIG_DRDY_PIN)) {
            return 1U;
        }
        bsp_amc131m02_delay_us(100U);
    }
    return 0U;
}

/* 等待SPI发送或接收FIFO状态，所有轮询均有界，避免故障时卡死任务。 */
static uint8_t bsp_amc131m02_wait_flag(uint32_t flag)
{
    uint32_t timeout = BSP_AMC131M02_CONFIG_SPI_TIMEOUT;

    while(timeout > 0U) {
        if(SET == spi_i2s_flag_get(BSP_AMC131M02_CONFIG_SPI, flag)) {
            return 1U;
        }
        timeout--;
    }
    return 0U;
}

/* 配置SPI、片选、DRDY、SYNC/RESET和HPDF_CKOUT引脚。 */
static void bsp_amc131m02_gpio_init(void)
{
    rcu_periph_clock_enable(BSP_AMC131M02_CONFIG_CS_CLOCK);
    rcu_periph_clock_enable(BSP_AMC131M02_CONFIG_SPI_PORT_CLOCK);
    rcu_periph_clock_enable(BSP_AMC131M02_CONFIG_CLKIN_CLOCK);

    /* PA4为软件片选，空闲必须保持高电平。 */
    gpio_bit_set(BSP_AMC131M02_CONFIG_CS_PORT, BSP_AMC131M02_CONFIG_CS_PIN);
    gpio_mode_set(BSP_AMC131M02_CONFIG_CS_PORT,
                  GPIO_MODE_OUTPUT,
                  GPIO_PUPD_NONE,
                  BSP_AMC131M02_CONFIG_CS_PIN);
    gpio_output_options_set(BSP_AMC131M02_CONFIG_CS_PORT,
                            GPIO_OTYPE_PP,
                            GPIO_OSPEED_100_220MHZ,
                            BSP_AMC131M02_CONFIG_CS_PIN);

    /* PB3/PB4/PB5分别复用为SPI0_SCK/MISO/MOSI。 */
    gpio_af_set(BSP_AMC131M02_CONFIG_SCLK_PORT,
                BSP_AMC131M02_CONFIG_SPI_GPIO_AF,
                BSP_AMC131M02_CONFIG_SCLK_PIN |
                BSP_AMC131M02_CONFIG_MISO_PIN |
                BSP_AMC131M02_CONFIG_MOSI_PIN);
    gpio_mode_set(BSP_AMC131M02_CONFIG_SCLK_PORT,
                  GPIO_MODE_AF,
                  GPIO_PUPD_NONE,
                  BSP_AMC131M02_CONFIG_SCLK_PIN |
                  BSP_AMC131M02_CONFIG_MISO_PIN |
                  BSP_AMC131M02_CONFIG_MOSI_PIN);
    gpio_output_options_set(BSP_AMC131M02_CONFIG_SCLK_PORT,
                            GPIO_OTYPE_PP,
                            GPIO_OSPEED_100_220MHZ,
                            BSP_AMC131M02_CONFIG_SCLK_PIN |
                            BSP_AMC131M02_CONFIG_MOSI_PIN);

    /* PD3输出HPDF_CKOUT，作为AMC131M02持续工作的CLKIN。 */
    gpio_af_set(BSP_AMC131M02_CONFIG_CLKIN_PORT,
                BSP_AMC131M02_CONFIG_CLKIN_GPIO_AF,
                BSP_AMC131M02_CONFIG_CLKIN_PIN);
    gpio_mode_set(BSP_AMC131M02_CONFIG_CLKIN_PORT,
                  GPIO_MODE_AF,
                  GPIO_PUPD_NONE,
                  BSP_AMC131M02_CONFIG_CLKIN_PIN);
    gpio_output_options_set(BSP_AMC131M02_CONFIG_CLKIN_PORT,
                            GPIO_OTYPE_PP,
                            GPIO_OSPEED_100_220MHZ,
                            BSP_AMC131M02_CONFIG_CLKIN_PIN);

    /* PD4为低有效DRDY输入；PD5为低有效同步/复位推挽输出。 */
    gpio_mode_set(BSP_AMC131M02_CONFIG_DRDY_PORT,
                  GPIO_MODE_INPUT,
                  GPIO_PUPD_PULLUP,
                  BSP_AMC131M02_CONFIG_DRDY_PIN);
    gpio_bit_set(BSP_AMC131M02_CONFIG_SYNC_PORT, BSP_AMC131M02_CONFIG_SYNC_PIN);
    gpio_mode_set(BSP_AMC131M02_CONFIG_SYNC_PORT,
                  GPIO_MODE_OUTPUT,
                  GPIO_PUPD_NONE,
                  BSP_AMC131M02_CONFIG_SYNC_PIN);
    gpio_output_options_set(BSP_AMC131M02_CONFIG_SYNC_PORT,
                            GPIO_OTYPE_PP,
                            GPIO_OSPEED_60MHZ,
                            BSP_AMC131M02_CONFIG_SYNC_PIN);
}

/* SPI0使用Mode 1、8位寄存器访问，软件按12字节组织四个24位字。 */
static void bsp_amc131m02_spi_init(void)
{
    spi_parameter_struct config;

    rcu_periph_clock_enable(BSP_AMC131M02_CONFIG_SPI_CLOCK);
    rcu_spi_clock_config(BSP_AMC131M02_CONFIG_SPI_INDEX,
                         BSP_AMC131M02_CONFIG_SPI_CLOCK_SOURCE);
    spi_i2s_deinit(BSP_AMC131M02_CONFIG_SPI);
    spi_struct_para_init(&config);
    config.device_mode = SPI_MASTER;
    config.trans_mode = SPI_TRANSMODE_FULLDUPLEX;
    config.data_size = SPI_DATASIZE_8BIT;
    config.nss = SPI_NSS_SOFT;
    config.endian = SPI_ENDIAN_MSB;
    config.clock_polarity_phase = SPI_CK_PL_LOW_PH_2EDGE;
    config.prescale = BSP_AMC131M02_CONFIG_SPI_PRESCALE;
    spi_init(BSP_AMC131M02_CONFIG_SPI, &config);
    spi_byte_access_enable(BSP_AMC131M02_CONFIG_SPI);
    spi_fifo_threshold_level_set(BSP_AMC131M02_CONFIG_SPI, SPI_FIFO_TH_01DATA);
    spi_nss_internal_high(BSP_AMC131M02_CONFIG_SPI);
    spi_enable(BSP_AMC131M02_CONFIG_SPI);
}

/* 关闭CLKIN。分频值0会使HPDF_CKOUT保持低电平。 */
static void bsp_amc131m02_clkin_stop(void)
{
    hpdf_disable();
    hpdf_clock_output_config(SERIAL_SYSTEM_CLK, 0U, CKOUTDM_ENABLE);
}

/* 输出约8.108MHz、1:1占空比的CLKIN。 */
static void bsp_amc131m02_clkin_start(void)
{
    hpdf_disable();
    hpdf_clock_output_config(SERIAL_SYSTEM_CLK,
                             BSP_AMC131M02_CONFIG_CLKIN_DIVIDER,
                             CKOUTDM_ENABLE);
    hpdf_enable();
}

/*
 * 完成一个12字节SPI事务。每次事务都明确拉低/拉高CS，保证器件帧状态机
 * 在通信异常后能够从下一帧重新同步。
 */
static bsp_amc131m02_status_t bsp_amc131m02_transfer(const uint8_t tx[BSP_AMC131M02_FRAME_BYTES],
                                                      uint8_t rx[BSP_AMC131M02_FRAME_BYTES])
{
    uint32_t index;

    if((NULL == tx) || (NULL == rx)) {
        return BSP_AMC131M02_ERROR_ARGUMENT;
    }

    spi_i2s_flag_clear(BSP_AMC131M02_CONFIG_SPI, SPI_STATC_ETC);
    spi_current_data_num_config(BSP_AMC131M02_CONFIG_SPI,
                                BSP_AMC131M02_FRAME_BYTES);
    gpio_bit_reset(BSP_AMC131M02_CONFIG_CS_PORT, BSP_AMC131M02_CONFIG_CS_PIN);
    spi_master_transfer_start(BSP_AMC131M02_CONFIG_SPI, SPI_TRANS_START);

    for(index = 0U; index < BSP_AMC131M02_FRAME_BYTES; index++) {
        if(0U == bsp_amc131m02_wait_flag(SPI_FLAG_TP)) {
            spi_master_transfer_start(BSP_AMC131M02_CONFIG_SPI, SPI_TRANS_IDLE);
            gpio_bit_set(BSP_AMC131M02_CONFIG_CS_PORT, BSP_AMC131M02_CONFIG_CS_PIN);
            s_amc131m02_diagnostics.spi_timeout_count++;
            return BSP_AMC131M02_ERROR_SPI_TIMEOUT;
        }
        spi_i2s_data_transmit(BSP_AMC131M02_CONFIG_SPI, tx[index]);

        if(0U == bsp_amc131m02_wait_flag(SPI_FLAG_RP)) {
            spi_master_transfer_start(BSP_AMC131M02_CONFIG_SPI, SPI_TRANS_IDLE);
            gpio_bit_set(BSP_AMC131M02_CONFIG_CS_PORT, BSP_AMC131M02_CONFIG_CS_PIN);
            s_amc131m02_diagnostics.spi_timeout_count++;
            return BSP_AMC131M02_ERROR_SPI_TIMEOUT;
        }
        rx[index] = (uint8_t)spi_i2s_data_receive(BSP_AMC131M02_CONFIG_SPI);
        /* 保存每个实际接收字节，避免上层只能看到解析后的0xFFFF。 */
        s_amc131m02_last_rx[index] = rx[index];
    }

    spi_master_transfer_start(BSP_AMC131M02_CONFIG_SPI, SPI_TRANS_IDLE);
    spi_i2s_flag_clear(BSP_AMC131M02_CONFIG_SPI, SPI_STATC_ETC);
    gpio_bit_set(BSP_AMC131M02_CONFIG_CS_PORT, BSP_AMC131M02_CONFIG_CS_PIN);
    return BSP_AMC131M02_OK;
}

/* 将16位命令左对齐放入第一个24位字，其余字节默认填0。 */
static void bsp_amc131m02_make_command_frame(uint16_t command,
                                             uint8_t frame[BSP_AMC131M02_FRAME_BYTES])
{
    memset(frame, 0, BSP_AMC131M02_FRAME_BYTES);
    frame[0] = (uint8_t)(command >> 8U);
    frame[1] = (uint8_t)command;
}

/* 对三个输出数据字（响应、CH0、CH1，共9字节）计算CCITT CRC。 */
static uint16_t bsp_amc131m02_crc_ccitt(const uint8_t *data, uint32_t length)
{
    uint16_t crc = 0xFFFFU;
    uint32_t index;
    uint8_t bit;

    for(index = 0U; index < length; index++) {
        crc ^= (uint16_t)data[index] << 8U;
        for(bit = 0U; bit < 8U; bit++) {
            if(0U != (crc & 0x8000U)) {
                crc = (uint16_t)((crc << 1U) ^ 0x1021U);
            } else {
                crc <<= 1U;
            }
        }
    }
    return crc;
}

/* 三字节大端24位二补码扩展为int32_t。 */
static int32_t bsp_amc131m02_decode_s24(const uint8_t *data)
{
    uint32_t value = ((uint32_t)data[0] << 16U) |
                     ((uint32_t)data[1] << 8U) |
                     (uint32_t)data[2];
    if(0U != (value & 0x00800000UL)) {
        value |= 0xFF000000UL;
    }
    return (int32_t)value;
}

bsp_amc131m02_status_t bsp_amc131m02_read_register(uint8_t address, uint16_t *value)
{
    uint8_t tx[BSP_AMC131M02_FRAME_BYTES];
    uint8_t rx[BSP_AMC131M02_FRAME_BYTES];
    uint16_t command;
    bsp_amc131m02_status_t status;

    if((NULL == value) || (address > 0x3FU)) {
        return BSP_AMC131M02_ERROR_ARGUMENT;
    }

    command = (uint16_t)(BSP_AMC131M02_COMMAND_RREG_BASE |
                         ((uint16_t)address << 7U));
    bsp_amc131m02_make_command_frame(command, tx);
    status = bsp_amc131m02_transfer(tx, rx);
    if(BSP_AMC131M02_OK != status) {
        return status;
    }

    /* RREG数据在下一帧的第一个24位字返回。 */
    bsp_amc131m02_make_command_frame(BSP_AMC131M02_COMMAND_NULL, tx);
    status = bsp_amc131m02_transfer(tx, rx);
    if(BSP_AMC131M02_OK != status) {
        return status;
    }
    *value = ((uint16_t)rx[0] << 8U) | (uint16_t)rx[1];
    return BSP_AMC131M02_OK;
}

bsp_amc131m02_status_t bsp_amc131m02_write_register(uint8_t address, uint16_t value)
{
    uint8_t tx[BSP_AMC131M02_FRAME_BYTES];
    uint8_t rx[BSP_AMC131M02_FRAME_BYTES];
    uint16_t command;
    uint16_t response;
    uint16_t expected;
    bsp_amc131m02_status_t status;

    if(address > 0x3FU) {
        return BSP_AMC131M02_ERROR_ARGUMENT;
    }

    command = (uint16_t)(BSP_AMC131M02_COMMAND_WREG_BASE |
                         ((uint16_t)address << 7U));
    bsp_amc131m02_make_command_frame(command, tx);
    /* 单寄存器WREG的数据紧随命令，仍以MSB对齐方式占一个24位字。 */
    tx[3] = (uint8_t)(value >> 8U);
    tx[4] = (uint8_t)value;
    status = bsp_amc131m02_transfer(tx, rx);
    if(BSP_AMC131M02_OK != status) {
        return status;
    }

    /* 下一NULL帧取回WREG确认字010a_aaaa_a000_0000。 */
    bsp_amc131m02_make_command_frame(BSP_AMC131M02_COMMAND_NULL, tx);
    status = bsp_amc131m02_transfer(tx, rx);
    if(BSP_AMC131M02_OK != status) {
        return status;
    }
    response = ((uint16_t)rx[0] << 8U) | (uint16_t)rx[1];
    expected = (uint16_t)(BSP_AMC131M02_RESPONSE_WREG_BASE |
                          ((uint16_t)address << 7U));
    if(response != expected) {
        s_amc131m02_diagnostics.register_verify_error_count++;
        return bsp_amc131m02_record_error(BSP_AMC131M02_ERROR_REGISTER_VERIFY);
    }
    return BSP_AMC131M02_OK;
}

/* 写确认只能证明命令被接收；继续RREG回读才能确认寄存器最终生效。 */
static bsp_amc131m02_status_t bsp_amc131m02_write_and_verify_register(
    uint8_t address,
    uint16_t expected_value)
{
    uint16_t actual_value;
    bsp_amc131m02_status_t status;

    status = bsp_amc131m02_write_register(address, expected_value);
    if(BSP_AMC131M02_OK != status) {
        return status;
    }
    status = bsp_amc131m02_read_register(address, &actual_value);
    if(BSP_AMC131M02_OK != status) {
        return status;
    }
    if(actual_value != expected_value) {
        s_amc131m02_diagnostics.register_verify_error_count++;
        return bsp_amc131m02_record_error(BSP_AMC131M02_ERROR_REGISTER_VERIFY);
    }
    return BSP_AMC131M02_OK;
}

uint8_t bsp_amc131m02_data_ready(void)
{
    return (RESET == gpio_input_bit_get(BSP_AMC131M02_CONFIG_DRDY_PORT,
                                        BSP_AMC131M02_CONFIG_DRDY_PIN)) ? 1U : 0U;
}

/* 解析一次SPI事务的四个24位字，STATUS、数据和CRC始终取自同一rx缓冲。 */
static bsp_amc131m02_status_t bsp_amc131m02_parse_frame(
    const uint8_t rx[BSP_AMC131M02_FRAME_BYTES],
    bsp_amc131m02_frame_t *frame)
{
    frame->status = ((uint16_t)rx[0] << 8U) | (uint16_t)rx[1];
    frame->channel[0] = bsp_amc131m02_decode_s24(&rx[3]);
    frame->channel[1] = bsp_amc131m02_decode_s24(&rx[6]);
    frame->crc_received = ((uint16_t)rx[9] << 8U) | (uint16_t)rx[10];
    frame->crc_calculated = bsp_amc131m02_crc_ccitt(rx, 9U);
    frame->crc_ok = (frame->crc_received == frame->crc_calculated) ? 1U : 0U;
    s_amc131m02_last_status = frame->status;

    if(0U == frame->crc_ok) {
        s_amc131m02_diagnostics.crc_error_count++;
        return bsp_amc131m02_record_error(BSP_AMC131M02_ERROR_CRC);
    }
    return BSP_AMC131M02_OK;
}

/* 内部NULL帧读取不检查initialized，供初始化末尾丢弃滤波器启动数据。 */
static bsp_amc131m02_status_t bsp_amc131m02_read_null_frame_raw(
    bsp_amc131m02_frame_t *frame)
{
    uint8_t tx[BSP_AMC131M02_FRAME_BYTES];
    uint8_t rx[BSP_AMC131M02_FRAME_BYTES];
    bsp_amc131m02_status_t status;

    bsp_amc131m02_make_command_frame(BSP_AMC131M02_COMMAND_NULL, tx);
    status = bsp_amc131m02_transfer(tx, rx);
    if(BSP_AMC131M02_OK != status) {
        return bsp_amc131m02_record_error(status);
    }
    return bsp_amc131m02_parse_frame(rx, frame);
}

bsp_amc131m02_status_t bsp_amc131m02_read_frame(bsp_amc131m02_frame_t *frame)
{
    bsp_amc131m02_frame_t discarded_frame;
    bsp_amc131m02_status_t status;

    if(NULL == frame) {
        return BSP_AMC131M02_ERROR_ARGUMENT;
    }
    if(0U == s_amc131m02_initialized) {
        return BSP_AMC131M02_ERROR_NOT_INITIALIZED;
    }
    /*
     * DRDY#用于提示最佳读取时刻，但不作为SPI读取的硬性门禁。
     * 原理图中AMC131M02自身完成模拟侧隔离，DRDY#经R18（22欧姆）直接
     * 接到PD4；若该网络焊接或PD4电平异常，仍允许主机主动发送NULL帧，
     * 从STATUS.DRDY[1:0]和转换数据判断ADC内部是否正常工作。
     */
    status = bsp_amc131m02_read_null_frame_raw(&discarded_frame);
    if(BSP_AMC131M02_OK != status) {
        return status;
    }

    /*
     * 测试任务的读取周期远慢于约4kSPS。数据手册要求暂停读取后连续
     * 取两帧，以清除两级FIFO并重新与DRDY同步；第一帧只用于恢复
     * 同步，下面紧接着读取的第二帧才交付给应用。
     */
    return bsp_amc131m02_read_null_frame_raw(frame);
}

bsp_amc131m02_status_t bsp_amc131m02_init(void)
{
    bsp_amc131m02_status_t status;
    bsp_amc131m02_frame_t discarded_frame;
    uint16_t value;
    uint32_t retry;

    s_amc131m02_initialized = 0U;
    s_amc131m02_device_id = 0U;
    s_amc131m02_last_status = 0U;
    memset(&s_amc131m02_health, 0, sizeof(s_amc131m02_health));
    s_amc131m02_accumulated_cycles = 0ULL;
    s_amc131m02_last_cycle = DWT->CYCCNT;
    memset(&s_amc131m02_diagnostics, 0, sizeof(s_amc131m02_diagnostics));
    s_amc131m02_diagnostics.last_error = BSP_AMC131M02_OK;
    s_amc131m02_diagnostics.init_stage = BSP_AMC131M02_INIT_STAGE_INTERFACE;

    bsp_amc131m02_gpio_init();
    bsp_amc131m02_spi_init();
    rcu_periph_clock_enable(RCU_HPDF);
    rcu_hpdf_clock_config(BSP_AMC131M02_CONFIG_HPDF_CLOCK_SOURCE);
    hpdf_deinit();
    bsp_amc131m02_clkin_stop();

    /*
     * 数据手册规定DRDY上升沿才表示主侧DVDD有效且SPI可访问。若跳过
     * 此步骤，RREG会在POR期间被忽略，典型现象就是ID读成0x0000。
     * 这里不额外做引脚复位，因为POR已经恢复寄存器，而引脚复位脉宽
     * 还依赖尚未启动的CLKIN。
     */
    s_amc131m02_diagnostics.init_stage = BSP_AMC131M02_INIT_STAGE_WAIT_POR;
    if(0U == bsp_amc131m02_wait_por_ready()) {
        return bsp_amc131m02_record_error(BSP_AMC131M02_ERROR_NOT_READY);
    }

    s_amc131m02_diagnostics.init_stage = BSP_AMC131M02_INIT_STAGE_READ_ID;
    status = bsp_amc131m02_read_register(BSP_AMC131M02_REG_ID, &value);
    if(BSP_AMC131M02_OK != status) {
        return bsp_amc131m02_record_error(status);
    }
    s_amc131m02_device_id = value;
    if(((value & BSP_AMC131M02_ID_CHANNEL_COUNT_MASK) >>
        BSP_AMC131M02_ID_CHANNEL_COUNT_SHIFT) != BSP_AMC131M02_CHANNEL_COUNT) {
        return bsp_amc131m02_record_error(BSP_AMC131M02_ERROR_DEVICE_ID);
    }

    /*
     * CLKIN关闭期间完成配置。顺序对应数据手册8.4.2节：先设置调制器
     * 分频/OSR，再配置DCDC频段并使能DCDC，最后写入其余工作参数。
     */
    s_amc131m02_diagnostics.init_stage = BSP_AMC131M02_INIT_STAGE_CONFIG_CLOCK;
    status = bsp_amc131m02_write_and_verify_register(
        BSP_AMC131M02_REG_CLOCK, BSP_AMC131M02_CONFIG_CLOCK_REGISTER);
    if(BSP_AMC131M02_OK != status) {
        return bsp_amc131m02_record_error(status);
    }
    s_amc131m02_diagnostics.init_stage = BSP_AMC131M02_INIT_STAGE_CONFIG_DCDC;
    status = bsp_amc131m02_write_and_verify_register(
        BSP_AMC131M02_REG_DCDC_CTRL, BSP_AMC131M02_CONFIG_DCDC_REGISTER);
    if(BSP_AMC131M02_OK != status) {
        return bsp_amc131m02_record_error(status);
    }
    s_amc131m02_diagnostics.init_stage = BSP_AMC131M02_INIT_STAGE_CONFIG_MODE;
    status = bsp_amc131m02_write_and_verify_register(
        BSP_AMC131M02_REG_MODE, BSP_AMC131M02_CONFIG_MODE_REGISTER);
    if(BSP_AMC131M02_OK != status) {
        return bsp_amc131m02_record_error(status);
    }
    s_amc131m02_diagnostics.init_stage = BSP_AMC131M02_INIT_STAGE_CONFIG_GAIN;
    status = bsp_amc131m02_write_and_verify_register(
        BSP_AMC131M02_REG_GAIN, BSP_AMC131M02_CONFIG_GAIN_REGISTER);
    if(BSP_AMC131M02_OK != status) {
        return bsp_amc131m02_record_error(status);
    }

    /*
     * 启动CLKIN后等待隔离侧电源建立，并以STATUS.SEC_FAIL=0作为成功条件。
     * SEC_FAIL是锁存位，上电时必为1；手册要求至少读两次，第一次清除
     * 上电锁存值，第二次及后续读数才用于确认隔离侧电源是否已经稳定。
     */
    s_amc131m02_diagnostics.init_stage = BSP_AMC131M02_INIT_STAGE_START_CLKIN;
    bsp_amc131m02_clkin_start();
    bsp_amc131m02_delay_us(1000U);

    /* 第一次STATUS读取只用于清除上电锁存的SEC_FAIL，不作为稳定判据。 */
    s_amc131m02_diagnostics.init_stage = BSP_AMC131M02_INIT_STAGE_WAIT_SECONDARY;
    status = bsp_amc131m02_read_register(BSP_AMC131M02_REG_STATUS, &value);
    if(BSP_AMC131M02_OK != status) {
        return bsp_amc131m02_record_error(status);
    }
    for(retry = 0U; retry < BSP_AMC131M02_CONFIG_SEC_READY_RETRIES; retry++) {
        status = bsp_amc131m02_read_register(BSP_AMC131M02_REG_STATUS, &value);
        if(BSP_AMC131M02_OK != status) {
            return bsp_amc131m02_record_error(status);
        }
        s_amc131m02_last_status = value;
        if(0U == (value & BSP_AMC131M02_STATUS_SEC_FAIL)) {
            break;
        }
        bsp_amc131m02_delay_us(1000U);
    }
    if(retry >= BSP_AMC131M02_CONFIG_SEC_READY_RETRIES) {
        return bsp_amc131m02_record_error(
            BSP_AMC131M02_ERROR_SECONDARY_SUPPLY);
    }

    /*
     * OSR=1024时等待2ms已覆盖多次转换，再丢弃两帧，避免把数字滤波器
     * 启动阶段的无效/未完全稳定数据交付给应用。
     */
    s_amc131m02_diagnostics.init_stage = BSP_AMC131M02_INIT_STAGE_FILTER_SETTLING;
    bsp_amc131m02_delay_us(2000U);
    status = bsp_amc131m02_read_null_frame_raw(&discarded_frame);
    if(BSP_AMC131M02_OK != status) {
        return bsp_amc131m02_record_error(status);
    }
    status = bsp_amc131m02_read_null_frame_raw(&discarded_frame);
    if(BSP_AMC131M02_OK != status) {
        return bsp_amc131m02_record_error(status);
    }

    s_amc131m02_initialized = 1U;
    s_amc131m02_diagnostics.init_stage = BSP_AMC131M02_INIT_STAGE_READY;
    s_amc131m02_diagnostics.last_error = BSP_AMC131M02_OK;
    return BSP_AMC131M02_OK;
}

/* 将24位二补码转换为ADC引脚端电压，返回值单位为uV。 */
static int32_t bsp_amc131m02_code_to_uv(int32_t code, uint32_t gain)
{
    int64_t numerator;

    if(0U == gain) {
        return 0;
    }
    numerator = (int64_t)code * (int64_t)BSP_AMC131M02_CONFIG_REFERENCE_UV;
    numerator /= (int64_t)gain;
    if(numerator >= 0LL) {
        numerator += BSP_AMC131M02_POSITIVE_FULL_SCALE_CODE / 2LL;
    } else {
        numerator -= BSP_AMC131M02_POSITIVE_FULL_SCALE_CODE / 2LL;
    }
    return (int32_t)(numerator / BSP_AMC131M02_POSITIVE_FULL_SCALE_CODE);
}

static int32_t bsp_amc131m02_calibrate_ch1_coil_uv(int32_t sampled_uv)
{
    const bsp_amc131m02_calibration_segment_t *segment;
    int64_t scaled_value;
    uint32_t index;

    /* 低于实测零点的微小偏移不输出负线圈电压。 */
    if(sampled_uv <= s_amc131m02_calibration[0].input_min_uv) {
        return 0;
    }

    /* 按采样电压选择校准段；超过30V时继续使用最后一段外推。 */
    segment = &s_amc131m02_calibration[
        BSP_AMC131M02_CALIBRATION_SEGMENT_COUNT - 1U];
    for(index = 0U; index < BSP_AMC131M02_CALIBRATION_SEGMENT_COUNT; index++) {
        if(sampled_uv <= s_amc131m02_calibration[index].input_max_uv) {
            segment = &s_amc131m02_calibration[index];
            break;
        }
    }

    /*
     * 64位中间值可覆盖当前0~30V量程。除法前加入半个分母，实现最接近
     * 整数舍入；整个过程不调用浮点运行库，适合在FreeRTOS采样任务执行。
     */
    scaled_value = (int64_t)sampled_uv * (int64_t)segment->gain_ppm;
    scaled_value += (scaled_value >= 0LL) ? 500000LL : -500000LL;
    scaled_value /= 1000000LL;
    scaled_value += (int64_t)segment->offset_uv;
    return (int32_t)scaled_value;
}

bsp_amc131m02_status_t bsp_amc131m02_read_sample(
    bsp_amc131m02_sample_t *sample)
{
    bsp_amc131m02_frame_t frame;
    bsp_amc131m02_status_t status;
    int32_t channel1_adc_uv;
    int64_t channel1_coil_uv;

    if(NULL == sample) {
        return BSP_AMC131M02_ERROR_ARGUMENT;
    }

    memset(sample, 0, sizeof(*sample));
    status = bsp_amc131m02_read_frame(&frame);
    if(BSP_AMC131M02_OK != status) {
        s_amc131m02_health.failed_sample_count++;
        s_amc131m02_health.consecutive_error_count++;
        if(s_amc131m02_health.consecutive_error_count >
           s_amc131m02_health.maximum_consecutive_error_count) {
            s_amc131m02_health.maximum_consecutive_error_count =
                s_amc131m02_health.consecutive_error_count;
        }
        return status;
    }

    /*
     * CH0直接表示ADC输入端差分电压。code_to_uv()返回的整数uV在数值上
     * 等于mV×1000，因此无需进行浮点转换。
     */
    sample->channel0_adc_uv = bsp_amc131m02_code_to_uv(
        frame.channel[0], BSP_AMC131M02_CONFIG_CHANNEL0_GAIN);

    /*
     * CH1先转换为ADC端uV，再乘固定分压比30还原线圈侧电压；所得数值
     * 等于线圈端mV×1000，随后完成CH1专用分段校准。
     */
    channel1_adc_uv = bsp_amc131m02_code_to_uv(
        frame.channel[1], BSP_AMC131M02_CONFIG_CHANNEL1_GAIN);
    channel1_coil_uv =
        (int64_t)channel1_adc_uv * BSP_AMC131M02_CH1_COIL_VOLTAGE_RATIO;
    sample->channel1_coil_uv = bsp_amc131m02_calibrate_ch1_coil_uv(
        (int32_t)channel1_coil_uv);

    sample->status = frame.status;
    sample->crc_ok = frame.crc_ok;
    s_amc131m02_health.successful_sample_count++;
    s_amc131m02_health.consecutive_error_count = 0U;
    s_amc131m02_health.latest_sequence++;
    s_amc131m02_health.latest_sample_time_us =
        bsp_amc131m02_sample_time_us();
    if((frame.channel[0] >= 0x007FFFFEL) ||
       (frame.channel[0] <= -8388607L) ||
       (frame.channel[1] >= 0x007FFFFEL) ||
       (frame.channel[1] <= -8388607L)) {
        s_amc131m02_health.saturation_count++;
    }
    return BSP_AMC131M02_OK;
}

#if (BSP_AMC131M02_CONFIG_ASYNC_DMA_ENABLE != 0U)
static void bsp_amc131m02_dma_arm(uint8_t buffer_index)
{
    dma_channel_disable(BSP_AMC131M02_CONFIG_DMA,
                        BSP_AMC131M02_CONFIG_DMA_TX_CHANNEL);
    dma_channel_disable(BSP_AMC131M02_CONFIG_DMA,
                        BSP_AMC131M02_CONFIG_DMA_RX_CHANNEL);
    dma_flag_clear(BSP_AMC131M02_CONFIG_DMA,
                   BSP_AMC131M02_CONFIG_DMA_TX_CHANNEL,
                   DMA_FLAG_FEE | DMA_FLAG_SDE | DMA_FLAG_TAE |
                   DMA_FLAG_HTF | DMA_FLAG_FTF);
    dma_flag_clear(BSP_AMC131M02_CONFIG_DMA,
                   BSP_AMC131M02_CONFIG_DMA_RX_CHANNEL,
                   DMA_FLAG_FEE | DMA_FLAG_SDE | DMA_FLAG_TAE |
                   DMA_FLAG_HTF | DMA_FLAG_FTF);

    s_amc131m02_dma_write_index = buffer_index & 1U;
    dma_memory_address_config(BSP_AMC131M02_CONFIG_DMA,
        BSP_AMC131M02_CONFIG_DMA_RX_CHANNEL, DMA_MEMORY_0,
        (uint32_t)s_amc131m02_dma_rx[s_amc131m02_dma_write_index]);
    dma_transfer_number_config(BSP_AMC131M02_CONFIG_DMA,
        BSP_AMC131M02_CONFIG_DMA_RX_CHANNEL, BSP_AMC131M02_FRAME_BYTES);
    dma_memory_address_config(BSP_AMC131M02_CONFIG_DMA,
        BSP_AMC131M02_CONFIG_DMA_TX_CHANNEL, DMA_MEMORY_0,
        (uint32_t)s_amc131m02_dma_tx);
    dma_transfer_number_config(BSP_AMC131M02_CONFIG_DMA,
        BSP_AMC131M02_CONFIG_DMA_TX_CHANNEL, BSP_AMC131M02_FRAME_BYTES);
    SCB_InvalidateDCache_by_Addr(
        s_amc131m02_dma_rx[s_amc131m02_dma_write_index],
        BSP_AMC131M02_DMA_CACHE_BYTES);
    __DSB();
    spi_master_transfer_start(BSP_AMC131M02_CONFIG_SPI, SPI_TRANS_IDLE);
    spi_current_data_num_config(BSP_AMC131M02_CONFIG_SPI,
                                BSP_AMC131M02_FRAME_BYTES);
    dma_channel_enable(BSP_AMC131M02_CONFIG_DMA,
                       BSP_AMC131M02_CONFIG_DMA_RX_CHANNEL);
    dma_channel_enable(BSP_AMC131M02_CONFIG_DMA,
                       BSP_AMC131M02_CONFIG_DMA_TX_CHANNEL);
    s_amc131m02_dma_busy = 0U;
}

static void bsp_amc131m02_async_hardware_init(void)
{
    dma_single_data_parameter_struct dma_config;

    rcu_periph_clock_enable(BSP_AMC131M02_CONFIG_DMA_CLOCK);
    rcu_periph_clock_enable(BSP_AMC131M02_CONFIG_DMAMUX_CLOCK);
    dma_deinit(BSP_AMC131M02_CONFIG_DMA, BSP_AMC131M02_CONFIG_DMA_TX_CHANNEL);
    dma_deinit(BSP_AMC131M02_CONFIG_DMA, BSP_AMC131M02_CONFIG_DMA_RX_CHANNEL);
    dma_single_data_para_struct_init(&dma_config);
    dma_config.request = BSP_AMC131M02_CONFIG_DMA_TX_REQUEST;
    dma_config.direction = DMA_MEMORY_TO_PERIPH;
    dma_config.memory0_addr = (uint32_t)s_amc131m02_dma_tx;
    dma_config.memory_inc = DMA_MEMORY_INCREASE_ENABLE;
    dma_config.periph_memory_width = DMA_PERIPH_WIDTH_8BIT;
    dma_config.number = BSP_AMC131M02_FRAME_BYTES;
    dma_config.periph_addr = (uint32_t)&SPI_TDATA(BSP_AMC131M02_CONFIG_SPI);
    dma_config.periph_inc = DMA_PERIPH_INCREASE_DISABLE;
    dma_config.priority = DMA_PRIORITY_HIGH;
    dma_single_data_mode_init(BSP_AMC131M02_CONFIG_DMA,
                              BSP_AMC131M02_CONFIG_DMA_TX_CHANNEL,
                              &dma_config);
    dma_config.request = BSP_AMC131M02_CONFIG_DMA_RX_REQUEST;
    dma_config.direction = DMA_PERIPH_TO_MEMORY;
    dma_config.memory0_addr = (uint32_t)s_amc131m02_dma_rx[0U];
    dma_config.periph_addr = (uint32_t)&SPI_RDATA(BSP_AMC131M02_CONFIG_SPI);
    dma_config.priority = DMA_PRIORITY_ULTRA_HIGH;
    dma_single_data_mode_init(BSP_AMC131M02_CONFIG_DMA,
                              BSP_AMC131M02_CONFIG_DMA_RX_CHANNEL,
                              &dma_config);
    dma_interrupt_enable(BSP_AMC131M02_CONFIG_DMA,
                         BSP_AMC131M02_CONFIG_DMA_RX_CHANNEL,
                         DMA_INT_FTF);
    SCB_CleanDCache_by_Addr(s_amc131m02_dma_tx,
                            BSP_AMC131M02_DMA_CACHE_BYTES);
    spi_dma_enable(BSP_AMC131M02_CONFIG_SPI, SPI_DMA_RECEIVE);
    spi_dma_enable(BSP_AMC131M02_CONFIG_SPI, SPI_DMA_TRANSMIT);
    nvic_irq_enable(BSP_AMC131M02_CONFIG_DMA_RX_IRQn,
                    BSP_AMC131M02_CONFIG_DMA_IRQ_PRIORITY, 0U);

    rcu_periph_clock_enable(RCU_SYSCFG);
    syscfg_exti_line_config(BSP_AMC131M02_CONFIG_DRDY_EXTI_PORT,
                            BSP_AMC131M02_CONFIG_DRDY_EXTI_PIN);
    exti_init(BSP_AMC131M02_CONFIG_DRDY_EXTI_LINE,
              EXTI_INTERRUPT, EXTI_TRIG_FALLING);
    exti_interrupt_flag_clear(BSP_AMC131M02_CONFIG_DRDY_EXTI_LINE);
    nvic_irq_enable(BSP_AMC131M02_CONFIG_DRDY_EXTI_IRQn,
                    BSP_AMC131M02_CONFIG_DRDY_IRQ_PRIORITY, 0U);
}
#endif

bsp_amc131m02_status_t bsp_amc131m02_async_start(void)
{
#if (BSP_AMC131M02_CONFIG_ASYNC_DMA_ENABLE != 0U)
    if(0U == s_amc131m02_initialized) {
        return BSP_AMC131M02_ERROR_NOT_INITIALIZED;
    }
    memset(s_amc131m02_dma_tx, 0, sizeof(s_amc131m02_dma_tx));
    s_amc131m02_dma_busy = 0U;
    s_amc131m02_dma_has_frame = 0U;
    s_amc131m02_dma_sequence = 0U;
    s_amc131m02_dma_delivered_sequence = 0U;
    bsp_amc131m02_async_hardware_init();
    bsp_amc131m02_dma_arm(0U);
    s_amc131m02_async_active = 1U;
    exti_interrupt_enable(BSP_AMC131M02_CONFIG_DRDY_EXTI_LINE);
    return BSP_AMC131M02_OK;
#else
    return BSP_AMC131M02_ERROR_NOT_READY;
#endif
}

void bsp_amc131m02_async_stop(void)
{
#if (BSP_AMC131M02_CONFIG_ASYNC_DMA_ENABLE != 0U)
    exti_interrupt_disable(BSP_AMC131M02_CONFIG_DRDY_EXTI_LINE);
    s_amc131m02_async_active = 0U;
    dma_channel_disable(BSP_AMC131M02_CONFIG_DMA,
                        BSP_AMC131M02_CONFIG_DMA_TX_CHANNEL);
    dma_channel_disable(BSP_AMC131M02_CONFIG_DMA,
                        BSP_AMC131M02_CONFIG_DMA_RX_CHANNEL);
    spi_master_transfer_start(BSP_AMC131M02_CONFIG_SPI, SPI_TRANS_IDLE);
    gpio_bit_set(BSP_AMC131M02_CONFIG_CS_PORT, BSP_AMC131M02_CONFIG_CS_PIN);
#endif
}

void bsp_amc131m02_drdy_irq_handler(void)
{
#if (BSP_AMC131M02_CONFIG_ASYNC_DMA_ENABLE != 0U)
    if(RESET == exti_interrupt_flag_get(BSP_AMC131M02_CONFIG_DRDY_EXTI_LINE)) {
        return;
    }
    exti_interrupt_flag_clear(BSP_AMC131M02_CONFIG_DRDY_EXTI_LINE);
    if((0U == s_amc131m02_async_active) || (0U != s_amc131m02_dma_busy)) {
        return;
    }
    s_amc131m02_dma_busy = 1U;
    gpio_bit_reset(BSP_AMC131M02_CONFIG_CS_PORT, BSP_AMC131M02_CONFIG_CS_PIN);
    spi_master_transfer_start(BSP_AMC131M02_CONFIG_SPI, SPI_TRANS_START);
#endif
}

void bsp_amc131m02_dma_rx_irq_handler(void)
{
#if (BSP_AMC131M02_CONFIG_ASYNC_DMA_ENABLE != 0U)
    uint8_t completed_index;

    if(RESET == dma_interrupt_flag_get(BSP_AMC131M02_CONFIG_DMA,
        BSP_AMC131M02_CONFIG_DMA_RX_CHANNEL, DMA_INT_FLAG_FTF)) {
        return;
    }
    dma_interrupt_flag_clear(BSP_AMC131M02_CONFIG_DMA,
        BSP_AMC131M02_CONFIG_DMA_RX_CHANNEL, DMA_INT_FLAG_FTF);
    spi_master_transfer_start(BSP_AMC131M02_CONFIG_SPI, SPI_TRANS_IDLE);
    gpio_bit_set(BSP_AMC131M02_CONFIG_CS_PORT, BSP_AMC131M02_CONFIG_CS_PIN);
    completed_index = s_amc131m02_dma_write_index;
    s_amc131m02_dma_complete_index = completed_index;
    s_amc131m02_dma_sequence++;
    s_amc131m02_dma_has_frame = 1U;
    bsp_amc131m02_dma_arm(completed_index ^ 1U);
#endif
}

bsp_amc131m02_status_t bsp_amc131m02_async_get_sample(
    bsp_amc131m02_sample_t *sample)
{
#if (BSP_AMC131M02_CONFIG_ASYNC_DMA_ENABLE != 0U)
    uint8_t rx[BSP_AMC131M02_FRAME_BYTES];
    bsp_amc131m02_frame_t frame;
    uint32_t sequence;
    uint32_t primask;
    int32_t channel1_adc_uv;

    if(NULL == sample) {
        return BSP_AMC131M02_ERROR_ARGUMENT;
    }
    if((0U == s_amc131m02_dma_has_frame) ||
       (s_amc131m02_dma_sequence == s_amc131m02_dma_delivered_sequence)) {
        return BSP_AMC131M02_ERROR_NO_DATA;
    }
    primask = __get_PRIMASK();
    __disable_irq();
    sequence = s_amc131m02_dma_sequence;
    SCB_InvalidateDCache_by_Addr(
        s_amc131m02_dma_rx[s_amc131m02_dma_complete_index],
        BSP_AMC131M02_DMA_CACHE_BYTES);
    memcpy(rx, s_amc131m02_dma_rx[s_amc131m02_dma_complete_index], sizeof(rx));
    if(0U == primask) {
        __enable_irq();
    }
    if(BSP_AMC131M02_OK != bsp_amc131m02_parse_frame(rx, &frame)) {
        return BSP_AMC131M02_ERROR_CRC;
    }
    memset(sample, 0, sizeof(*sample));
    sample->channel0_adc_uv = bsp_amc131m02_code_to_uv(
        frame.channel[0], BSP_AMC131M02_CONFIG_CHANNEL0_GAIN);
    channel1_adc_uv = bsp_amc131m02_code_to_uv(
        frame.channel[1], BSP_AMC131M02_CONFIG_CHANNEL1_GAIN);
    sample->channel1_coil_uv = bsp_amc131m02_calibrate_ch1_coil_uv(
        (int32_t)((int64_t)channel1_adc_uv *
                  BSP_AMC131M02_CH1_COIL_VOLTAGE_RATIO));
    sample->status = frame.status;
    sample->crc_ok = frame.crc_ok;
    s_amc131m02_dma_delivered_sequence = sequence;
    s_amc131m02_health.successful_sample_count++;
    s_amc131m02_health.consecutive_error_count = 0U;
    s_amc131m02_health.latest_sequence = sequence;
    s_amc131m02_health.latest_sample_time_us = bsp_amc131m02_sample_time_us();
    return BSP_AMC131M02_OK;
#else
    (void)sample;
    return BSP_AMC131M02_ERROR_NOT_READY;
#endif
}

bsp_amc131m02_status_t bsp_amc131m02_set_calibration(
    const bsp_amc131m02_calibration_segment_t *segments,
    uint32_t count)
{
    uint32_t index;

    if((NULL == segments) ||
       (BSP_AMC131M02_CALIBRATION_SEGMENT_COUNT != count)) {
        return bsp_amc131m02_record_error(BSP_AMC131M02_ERROR_ARGUMENT);
    }
    for(index = 0U; index < count; index++) {
        if((segments[index].input_min_uv >= segments[index].input_max_uv) ||
           (segments[index].gain_ppm <= 0) ||
           ((index > 0U) &&
            (segments[index].input_min_uv != segments[index - 1U].input_max_uv))) {
            return bsp_amc131m02_record_error(BSP_AMC131M02_ERROR_CALIBRATION);
        }
    }
    memcpy(s_amc131m02_calibration, segments, sizeof(s_amc131m02_calibration));
    return BSP_AMC131M02_OK;
}

void bsp_amc131m02_reset_calibration(void)
{
    memcpy(s_amc131m02_calibration,
           s_amc131m02_default_calibration,
           sizeof(s_amc131m02_calibration));
}

uint8_t bsp_amc131m02_ready(void)
{
    return s_amc131m02_initialized;
}

uint32_t bsp_amc131m02_clkin_hz(void)
{
    return BSP_AMC131M02_CONFIG_CLKIN_HZ;
}

uint32_t bsp_amc131m02_data_rate_sps(void)
{
    /* fDATA = fCLKIN / NDIV(2) / OSR。 */
    return BSP_AMC131M02_CONFIG_CLKIN_HZ / 2U / BSP_AMC131M02_CONFIG_OSR;
}

uint16_t bsp_amc131m02_device_id(void)
{
    return s_amc131m02_device_id;
}

uint16_t bsp_amc131m02_last_status(void)
{
    return s_amc131m02_last_status;
}

void bsp_amc131m02_get_diagnostics(bsp_amc131m02_diagnostics_t *diagnostics)
{
    if(NULL != diagnostics) {
        *diagnostics = s_amc131m02_diagnostics;
    }
}

void bsp_amc131m02_get_health(bsp_amc131m02_health_t *health)
{
    if(NULL != health) {
        *health = s_amc131m02_health;
    }
}

void bsp_amc131m02_reset_health(void)
{
    memset(&s_amc131m02_health, 0, sizeof(s_amc131m02_health));
    s_amc131m02_accumulated_cycles = 0ULL;
    s_amc131m02_last_cycle = DWT->CYCCNT;
}

void bsp_amc131m02_get_bus_diagnostics(
    bsp_amc131m02_bus_diagnostics_t *diagnostics)
{
    uint32_t index;

    if(NULL == diagnostics) {
        return;
    }

    /* 事务结束后CS和SYNC应为高，Mode 1空闲时SCLK应为低。 */
    diagnostics->cs_level = (uint8_t)gpio_input_bit_get(
        BSP_AMC131M02_CONFIG_CS_PORT, BSP_AMC131M02_CONFIG_CS_PIN);
    diagnostics->sclk_level = (uint8_t)gpio_input_bit_get(
        BSP_AMC131M02_CONFIG_SCLK_PORT, BSP_AMC131M02_CONFIG_SCLK_PIN);
    diagnostics->miso_level = (uint8_t)gpio_input_bit_get(
        BSP_AMC131M02_CONFIG_MISO_PORT, BSP_AMC131M02_CONFIG_MISO_PIN);
    diagnostics->mosi_level = (uint8_t)gpio_input_bit_get(
        BSP_AMC131M02_CONFIG_MOSI_PORT, BSP_AMC131M02_CONFIG_MOSI_PIN);
    diagnostics->drdy_level = (uint8_t)gpio_input_bit_get(
        BSP_AMC131M02_CONFIG_DRDY_PORT, BSP_AMC131M02_CONFIG_DRDY_PIN);
    diagnostics->sync_level = (uint8_t)gpio_input_bit_get(
        BSP_AMC131M02_CONFIG_SYNC_PORT, BSP_AMC131M02_CONFIG_SYNC_PIN);
    diagnostics->spi_status = SPI_STAT(BSP_AMC131M02_CONFIG_SPI);

    for(index = 0U; index < BSP_AMC131M02_FRAME_BYTES; index++) {
        diagnostics->last_rx[index] = s_amc131m02_last_rx[index];
    }
}
