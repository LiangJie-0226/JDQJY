/*!
    \file    bsp_amc131m02.h
    \brief   AMC131M02 双通道隔离ADC板级驱动

    本模块负责原理图中AMC131M02的时钟、SPI、复位、寄存器和采样访问，
    并完成由固定硬件决定的码值、电压单位、CH1 1:30分压及板级校准换算。
    继电器电流、功率和阻抗等业务计算仍放在应用测量层。
*/

#ifndef BSP_AMC131M02_H
#define BSP_AMC131M02_H

#include "gd32h7xx.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ======================== 原理图固定引脚 ========================
 * MCU_SPI_CS#   = PA4（普通GPIO手动片选）
 * MCU_SPI_SCLK  = PB3/SPI0_SCK
 * MCU_SPI_MISO  = PB4/SPI0_MISO
 * MCU_SPI_MOSI  = PB5/SPI0_MOSI
 * MCU_CLKIN     = PD3/HPDF_CKOUT
 * MCU_DRDY#     = PD4（低有效数据就绪）
 * MCU_SYNC#     = PD5（低有效同步/复位）
 */
#define BSP_AMC131M02_CONFIG_SPI                 SPI0
#define BSP_AMC131M02_CONFIG_SPI_CLOCK           RCU_SPI0
#define BSP_AMC131M02_CONFIG_SPI_INDEX           IDX_SPI0
#define BSP_AMC131M02_CONFIG_SPI_CLOCK_SOURCE    RCU_SPISRC_PLL0Q
#define BSP_AMC131M02_CONFIG_SPI_PRESCALE        SPI_PSC_64
#define BSP_AMC131M02_CONFIG_SPI_GPIO_AF         GPIO_AF_5

#define BSP_AMC131M02_CONFIG_CS_PORT             GPIOA
#define BSP_AMC131M02_CONFIG_CS_PIN              GPIO_PIN_4
#define BSP_AMC131M02_CONFIG_CS_CLOCK            RCU_GPIOA
#define BSP_AMC131M02_CONFIG_SCLK_PORT           GPIOB
#define BSP_AMC131M02_CONFIG_SCLK_PIN            GPIO_PIN_3
#define BSP_AMC131M02_CONFIG_MISO_PORT           GPIOB
#define BSP_AMC131M02_CONFIG_MISO_PIN            GPIO_PIN_4
#define BSP_AMC131M02_CONFIG_MOSI_PORT           GPIOB
#define BSP_AMC131M02_CONFIG_MOSI_PIN            GPIO_PIN_5
#define BSP_AMC131M02_CONFIG_SPI_PORT_CLOCK      RCU_GPIOB

#define BSP_AMC131M02_CONFIG_CLKIN_PORT          GPIOD
#define BSP_AMC131M02_CONFIG_CLKIN_PIN           GPIO_PIN_3
#define BSP_AMC131M02_CONFIG_CLKIN_CLOCK         RCU_GPIOD
#define BSP_AMC131M02_CONFIG_CLKIN_GPIO_AF       GPIO_AF_3
#define BSP_AMC131M02_CONFIG_DRDY_PORT           GPIOD
#define BSP_AMC131M02_CONFIG_DRDY_PIN            GPIO_PIN_4
#define BSP_AMC131M02_CONFIG_SYNC_PORT           GPIOD
#define BSP_AMC131M02_CONFIG_SYNC_PIN            GPIO_PIN_5

/*
 * 系统为600MHz，AHB/APB2均为300MHz。HPDF_CKOUT在分频值非0时按
 * APB2/(divider+1)输出，因此36对应约8.108108MHz，位于AMC131M02
 * 高分辨率模式、NDIV=2允许的2.8MHz~8.2MHz范围内。
 */
#define BSP_AMC131M02_CONFIG_HPDF_CLOCK_SOURCE   RCU_HPDFSRC_APB2
#define BSP_AMC131M02_CONFIG_CLKIN_DIVIDER       36U
#define BSP_AMC131M02_CONFIG_CLKIN_HZ             8108108U

/*
 * CLOCK=0x030E（对应数据手册寄存器复位值）：
 * - CH1_EN/CH0_EN=1，两通道同时采样；
 * - CLK_DIV=00，CLKIN除以2后送入调制器；
 * - TURBO=0；
 * - OSR=011，过采样率1024；
 * - PWR=10，高分辨率模式。
 */
#define BSP_AMC131M02_CONFIG_MODE_REGISTER       0x0110U
#define BSP_AMC131M02_CONFIG_CLOCK_REGISTER      0x030EU
#define BSP_AMC131M02_CONFIG_GAIN_REGISTER       0x0000U
#define BSP_AMC131M02_CONFIG_DCDC_REGISTER       0x0001U
#define BSP_AMC131M02_CONFIG_CHANNEL0_GAIN       1U
#define BSP_AMC131M02_CONFIG_CHANNEL1_GAIN       1U
#define BSP_AMC131M02_CONFIG_OSR                  1024U

/* 内部基准标称1.2V；满量程为±1.2V/增益。 */
#define BSP_AMC131M02_CONFIG_REFERENCE_UV        1200000U
#define BSP_AMC131M02_CHANNEL_COUNT              2U
#define BSP_AMC131M02_FRAME_WORDS                4U
#define BSP_AMC131M02_WORD_BYTES                 3U
#define BSP_AMC131M02_FRAME_BYTES                12U

/* SPI轮询和上电状态等待上限。 */
#define BSP_AMC131M02_CONFIG_SPI_TIMEOUT         1000000UL
#define BSP_AMC131M02_CONFIG_POR_READY_RETRIES   1000U
#define BSP_AMC131M02_CONFIG_SEC_READY_RETRIES   100U
#define BSP_AMC131M02_CALIBRATION_SEGMENT_COUNT  3U

/*
 * 0：保留已验证的任务轮询采样；1：启用PD4/EXTI4 + SPI0 DMA1双缓冲。
 * 异步实现已完整保留，首次启用必须先做网络、USB和红灯并发回归。
 */
#define BSP_AMC131M02_CONFIG_ASYNC_DMA_ENABLE    0U
#define BSP_AMC131M02_CONFIG_DMA                 DMA1
#define BSP_AMC131M02_CONFIG_DMA_CLOCK           RCU_DMA1
#define BSP_AMC131M02_CONFIG_DMAMUX_CLOCK        RCU_DMAMUX
#define BSP_AMC131M02_CONFIG_DMA_TX_CHANNEL      DMA_CH0
#define BSP_AMC131M02_CONFIG_DMA_RX_CHANNEL      DMA_CH1
#define BSP_AMC131M02_CONFIG_DMA_TX_REQUEST      DMA_REQUEST_SPI0_TX
#define BSP_AMC131M02_CONFIG_DMA_RX_REQUEST      DMA_REQUEST_SPI0_RX
#define BSP_AMC131M02_CONFIG_DMA_RX_IRQn         DMA1_Channel1_IRQn
#define BSP_AMC131M02_CONFIG_DRDY_EXTI_PORT      EXTI_SOURCE_GPIOD
#define BSP_AMC131M02_CONFIG_DRDY_EXTI_PIN       EXTI_SOURCE_PIN4
#define BSP_AMC131M02_CONFIG_DRDY_EXTI_LINE      EXTI_4
#define BSP_AMC131M02_CONFIG_DRDY_EXTI_IRQn      EXTI4_IRQn
#define BSP_AMC131M02_CONFIG_DRDY_IRQ_PRIORITY   5U
#define BSP_AMC131M02_CONFIG_DMA_IRQ_PRIORITY    6U

/* AMC131M02寄存器地址。 */
typedef enum
{
    BSP_AMC131M02_REG_ID = 0x00U,
    BSP_AMC131M02_REG_STATUS = 0x01U,
    BSP_AMC131M02_REG_MODE = 0x02U,
    BSP_AMC131M02_REG_CLOCK = 0x03U,
    BSP_AMC131M02_REG_GAIN = 0x04U,
    BSP_AMC131M02_REG_CFG = 0x06U,
    BSP_AMC131M02_REG_CH0_CFG = 0x09U,
    BSP_AMC131M02_REG_CH1_CFG = 0x0EU,
    BSP_AMC131M02_REG_DCDC_CTRL = 0x31U,
    BSP_AMC131M02_REG_REGMAP_CRC = 0x3EU
} bsp_amc131m02_register_t;

/* 驱动统一返回值。 */
typedef enum
{
    BSP_AMC131M02_OK = 0,
    BSP_AMC131M02_ERROR_ARGUMENT = -1,
    BSP_AMC131M02_ERROR_NOT_INITIALIZED = -2,
    BSP_AMC131M02_ERROR_SPI_TIMEOUT = -3,
    BSP_AMC131M02_ERROR_DEVICE_ID = -4,
    BSP_AMC131M02_ERROR_REGISTER_VERIFY = -5,
    BSP_AMC131M02_ERROR_SECONDARY_SUPPLY = -6,
    BSP_AMC131M02_ERROR_NOT_READY = -7,
    BSP_AMC131M02_ERROR_CRC = -8,
    BSP_AMC131M02_ERROR_CALIBRATION = -9,
    BSP_AMC131M02_ERROR_NO_DATA = -10
} bsp_amc131m02_status_t;

/* 初始化阶段用于定位“ID为0、寄存器不一致或隔离电源未启动”等故障。 */
typedef enum
{
    BSP_AMC131M02_INIT_STAGE_IDLE = 0,
    BSP_AMC131M02_INIT_STAGE_INTERFACE,
    BSP_AMC131M02_INIT_STAGE_WAIT_POR,
    BSP_AMC131M02_INIT_STAGE_READ_ID,
    BSP_AMC131M02_INIT_STAGE_CONFIG_CLOCK,
    BSP_AMC131M02_INIT_STAGE_CONFIG_DCDC,
    BSP_AMC131M02_INIT_STAGE_CONFIG_MODE,
    BSP_AMC131M02_INIT_STAGE_CONFIG_GAIN,
    BSP_AMC131M02_INIT_STAGE_START_CLKIN,
    BSP_AMC131M02_INIT_STAGE_WAIT_SECONDARY,
    BSP_AMC131M02_INIT_STAGE_FILTER_SETTLING,
    BSP_AMC131M02_INIT_STAGE_READY
} bsp_amc131m02_init_stage_t;

/* 一次完整SPI帧中的有效内容。 */
typedef struct
{
    uint16_t status;                         /* NULL命令响应或上一条命令响应。 */
    int32_t channel[BSP_AMC131M02_CHANNEL_COUNT]; /* 两路24位二补码原始值。 */
    uint16_t crc_received;                   /* ADC随帧输出的CCITT CRC。 */
    uint16_t crc_calculated;                 /* MCU对前三个24位字计算的CRC。 */
    uint8_t crc_ok;                          /* 1=CRC一致，0=SPI帧可能损坏。 */
} bsp_amc131m02_frame_t;

/*
 * 驱动层完成原始码、单位、CH1分压和分段校准后输出的通道数据。
 * 对外统一使用uV整数值；应用显示时除以1000即可得到mV三位小数，
 * 同时避免采样任务进入实板尚未稳定的浮点printf上下文。
 */
typedef struct
{
    int32_t channel0_adc_uv;        /* CH0差分电压，单位uV。 */
    int32_t channel1_coil_uv;       /* CH1最终线圈电压，单位uV。 */
    uint16_t status;                /* 本帧STATUS响应。 */
    uint8_t crc_ok;                 /* 1=CRC正常，0=CRC错误。 */
} bsp_amc131m02_sample_t;

/* CH1线圈电压分段校准系数：输出uV=input_uV*gain_ppm/1e6+offset_uV。 */
typedef struct
{
    int32_t input_min_uv;
    int32_t input_max_uv;
    int32_t gain_ppm;
    int32_t offset_uv;
} bsp_amc131m02_calibration_segment_t;

/* 无需串口刷屏即可读取的驱动诊断快照。 */
typedef struct
{
    bsp_amc131m02_init_stage_t init_stage;
    bsp_amc131m02_status_t last_error;
    uint32_t spi_timeout_count;
    uint32_t crc_error_count;
    uint32_t register_verify_error_count;
} bsp_amc131m02_diagnostics_t;

/* 长期运行健康统计；计数器只在驱动成功初始化后由采样接口维护。 */
typedef struct
{
    uint32_t successful_sample_count;
    uint32_t failed_sample_count;
    uint32_t consecutive_error_count;
    uint32_t maximum_consecutive_error_count;
    uint32_t saturation_count;
    uint32_t latest_sequence;
    uint64_t latest_sample_time_us;
} bsp_amc131m02_health_t;

/**
 * @brief AMC131M02 SPI总线一次性诊断快照。
 *
 * 用于器件ID读取失败时区分GPIO复用、片选、DOUT悬空和SPI外设状态问题；
 * 该结构仅用于调试输出，不参与采样及试验判定。
 */
typedef struct
{
    uint8_t cs_level;                         /**< PA4/CS#当前电平。 */
    uint8_t sclk_level;                       /**< PB3/SCLK当前电平。 */
    uint8_t miso_level;                       /**< PB4/DOUT当前电平。 */
    uint8_t mosi_level;                       /**< PB5/DIN当前电平。 */
    uint8_t drdy_level;                       /**< PD4/DRDY#当前电平。 */
    uint8_t sync_level;                       /**< PD5/SYNC#当前电平。 */
    uint32_t spi_status;                      /**< SPI0状态寄存器原始值。 */
    uint8_t last_rx[BSP_AMC131M02_FRAME_BYTES]; /**< 最近一次完整接收帧。 */
} bsp_amc131m02_bus_diagnostics_t;

/* 初始化SPI0、CLKIN、DRDY、SYNC/RESET并启动隔离侧电源和双通道转换。 */
bsp_amc131m02_status_t bsp_amc131m02_init(void);

/* 读取/写入一个16位配置寄存器；寄存器响应在下一SPI帧返回。 */
bsp_amc131m02_status_t bsp_amc131m02_read_register(uint8_t address, uint16_t *value);
bsp_amc131m02_status_t bsp_amc131m02_write_register(uint8_t address, uint16_t value);

/* 查询低有效DRDY#并读取一帧状态、CH0、CH1和CRC。 */
uint8_t bsp_amc131m02_data_ready(void);
bsp_amc131m02_status_t bsp_amc131m02_read_frame(bsp_amc131m02_frame_t *frame);

/*
 * 读取双通道并在驱动内部完成全部换算。任务层只需使用channels中的
 * CH0_ADC和CH1_COIL结果，不应再处理增益、分压、单位或校准关系。
 */
bsp_amc131m02_status_t bsp_amc131m02_read_sample(
    bsp_amc131m02_sample_t *sample);

/*
 * 更新/恢复CH1校准表。驱动只保存RAM副本，不依赖应用层Data Flash；
 * 后续应用可从存储管理层读出参数，再通过本接口注入驱动。
 */
bsp_amc131m02_status_t bsp_amc131m02_set_calibration(
    const bsp_amc131m02_calibration_segment_t *segments,
    uint32_t count);
void bsp_amc131m02_reset_calibration(void);

/* 返回初始化和时钟配置状态，供上板日志打印。 */
uint8_t bsp_amc131m02_ready(void);
uint32_t bsp_amc131m02_clkin_hz(void);
uint32_t bsp_amc131m02_data_rate_sps(void);
uint16_t bsp_amc131m02_device_id(void);
uint16_t bsp_amc131m02_last_status(void);
void bsp_amc131m02_get_diagnostics(bsp_amc131m02_diagnostics_t *diagnostics);
void bsp_amc131m02_get_health(bsp_amc131m02_health_t *health);
void bsp_amc131m02_reset_health(void);

/**
 * @brief 读取最近一次SPI传输及相关GPIO的诊断快照。
 * @param diagnostics 接收诊断信息的结构体地址，不允许为NULL。
 */
void bsp_amc131m02_get_bus_diagnostics(
    bsp_amc131m02_bus_diagnostics_t *diagnostics);

/* 异步模式：中断只搬运帧，任务通过get_sample完成CRC、换算和校准。 */
bsp_amc131m02_status_t bsp_amc131m02_async_start(void);
void bsp_amc131m02_async_stop(void);
bsp_amc131m02_status_t bsp_amc131m02_async_get_sample(
    bsp_amc131m02_sample_t *sample);
void bsp_amc131m02_drdy_irq_handler(void);
void bsp_amc131m02_dma_rx_irq_handler(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_AMC131M02_H */
