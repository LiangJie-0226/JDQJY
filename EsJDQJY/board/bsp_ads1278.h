/*!
    \file    bsp_ads1278.h
    \brief   ADS1278 双芯片菊花链采样驱动

    本接口封装两片ADS1278的同步、数据就绪检测、48字节菊花链读取、
    24位二补码解码和ADC引脚差分电压换算。硬件引脚、PLL、SPI时钟、
    参考电压和同步脉宽配置均集中在本头文件，驱动不再依赖独立配置头。
*/

#ifndef BSP_ADS1278_H
#define BSP_ADS1278_H

#include "gd32h7xx.h"                        /* SPI、GPIO、RCU和复用功能定义。 */
#include <stdint.h>                           /* 固定宽度整数类型。 */

#ifdef __cplusplus
extern "C" {                                  /* 允许本C接口被C++工程直接链接。 */
#endif

/* ======================== 硬件实装状态 ========================
 * - 两片ADS1278共用27MHz CLK、SCLK、SYNC#和DRDY#；
 * - 两片器件的FORMAT[2:0]均为001，SPI/TDM Fixed；
 * - MODE[1:0]=01，High-Resolution，CLKDIV=1；
 * - PWDN1#~PWDN8#全部拉高，16路通道全部启用；
 * - ADS1278-2 DOUT1接ADS1278-1 DIN，MCU从ADS1278-1 DOUT1读取；
 * - 每帧包含16通道×24bit，共48字节。
 */

/* SPI1内核时钟为独立PLL2P 54MHz，SPI二分频后输出27MHz模式0串行时钟。 */
#define BSP_ADS1278_CONFIG_SPI                  SPI1
#define BSP_ADS1278_CONFIG_SPI_CLOCK            RCU_SPI1
#define BSP_ADS1278_CONFIG_SPI_INDEX            IDX_SPI1
#define BSP_ADS1278_CONFIG_SPI_CLOCK_SOURCE     RCU_SPISRC_PLL2P
#define BSP_ADS1278_CONFIG_SPI_PRESCALE         SPI_PSC_2
#define BSP_ADS1278_CONFIG_SPI_GPIO_AF          GPIO_AF_5
#define BSP_ADS1278_CONFIG_SPI_DATA_SIZE         SPI_DATASIZE_24BIT

/* 两片ADS1278的FORMAT由板上电阻固定为001；该宏用于声明硬件约束，MCU不能运行时改写。 */
#define BSP_ADS1278_CONFIG_FORMAT_BITS           0x01U

/* 1=DMA完成后立即预装下一帧，每个真实DRDY下降沿连续采集。 */
#define BSP_ADS1278_CONFIG_FREE_RUN_ENABLE       1U

/*
 * 跳帧读取：每N个DRDY帧只执行一次384bit DMA读取，降低MCU侧事务率。
 * ADC转换率由板上晶振和电阻绑死为52.734kSPS，软件只稀释读取密度。
 * 依据：应用以1ms消费帧，时序指标走边沿捕获硬件；N=8时有效交付
 * 6.59kSPS仍为消费率的6.6倍。N=1恢复逐帧读取。
 * 非目标边沿在DRDY ISR内直接返回，armed状态不变；armed空闲期间
 * 目标边沿最迟N×18.96us内必然到来，不会死锁。
 */
#define BSP_ADS1278_CONFIG_FRAME_SKIP_INTERVAL   8U

/** @brief 临时空窗诊断：只记录首次长读帧启动间隔；联调结束后置0关闭。 */
#define BSP_ADS1278_CONFIG_GAP_DIAG_ENABLE       1U
/*
 * 距上次软件启动超过此值才锁存现场，单位us，不是恢复超时。
 * 跳帧模式下正常启动间隔为N×18.96us，阈值需随N放大避免误报。
 */
#if (BSP_ADS1278_CONFIG_FRAME_SKIP_INTERVAL > 4U)
#define BSP_ADS1278_CONFIG_GAP_DIAG_US           \
    ((BSP_ADS1278_CONFIG_FRAME_SKIP_INTERVAL * 25U) + 100U)
#else
#define BSP_ADS1278_CONFIG_GAP_DIAG_US           200U
#endif

/*
 * GD32H7主机接收采样时钟延迟：MRXD=N表示N+1个延迟单元。
 * 用户手册给出的常温典型值约为0.5ns/单元。
 * 补偿目标：27MHz下ADS1278的DOUT最长传播约26ns，而半个SCLK周期
 * 只有约18.5ns，采样点至少需要后移7.5ns才能采到正确的位。
 * 23对应约12ns（采样点约在下降沿后30.5ns，留约4.5ns裕量）。
 * A/B实验结论（2026-08-19）：23→16后跨帧速率无变化（约700次/秒），
 * 证明该延迟只移动采样点、不拉长SPI帧；跨帧根因在“DRDY边沿→首个
 * SCLK”的启动延迟（TX DMA供数/SPI会话启动），保持23的采样裕量，
 * 另查启动时序。
 */
#define BSP_ADS1278_CONFIG_RX_DELAY_UNITS        23U

/* DRDY#有效后至首个SCLK上升沿的保护延时，满足ADS1278数据建立时间。 */
#define BSP_ADS1278_CONFIG_DRDY_SETUP_LOOPS      64U

/*
 * armed等待真实DRDY下降沿时的电平轮询兜底迭代次数上限。按600MHz主频、
 * 每次迭代约10个周期估算，3000次约50us，覆盖高分辨率模式18.96us转换
 * 周期的两倍以上。正常时DRDY ISR会在数个周期内启动读取，轮询立即退出；
 * 仅当下降沿丢失（armed=1且电平已变低）时才会轮询到电平变低并直接启动。
 */
#define BSP_ADS1278_CONFIG_DRDY_LEVEL_POLL_LOOPS  3000U
/* 菊花链时钟和末端数据输出：PB10/SPI1_SCK、PC2/SPI1_MISO。 */
#define BSP_ADS1278_CONFIG_SCLK_PORT            GPIOB
#define BSP_ADS1278_CONFIG_SCLK_PIN             GPIO_PIN_10
#define BSP_ADS1278_CONFIG_SCLK_CLOCK           RCU_GPIOB
#define BSP_ADS1278_CONFIG_DOUT_PORT            GPIOC
#define BSP_ADS1278_CONFIG_DOUT_PIN             GPIO_PIN_2
#define BSP_ADS1278_CONFIG_DOUT_CLOCK           RCU_GPIOC

/* 两片ADC共用低有效同步和数据就绪信号：PH9/SYNC#、PE15/DRDY#。 */
#define BSP_ADS1278_CONFIG_SYNC_PORT            GPIOH
#define BSP_ADS1278_CONFIG_SYNC_PIN             GPIO_PIN_9
#define BSP_ADS1278_CONFIG_SYNC_CLOCK           RCU_GPIOH
#define BSP_ADS1278_CONFIG_DRDY_PORT            GPIOE
#define BSP_ADS1278_CONFIG_DRDY_PIN             GPIO_PIN_15
#define BSP_ADS1278_CONFIG_DRDY_CLOCK           RCU_GPIOE

/*
 * SPI1 DMA资源固定分配：DMA0_CH3接收ADC码，DMA0_CH2发送零值24bit帧
 * 产生SCLK。两者都是核心板公共DMA资源中的明确占用项，其他模块不得
 * 重复使用。
 */
#define BSP_ADS1278_CONFIG_DMA                   DMA0
#define BSP_ADS1278_CONFIG_DMA_CLOCK             RCU_DMA0
#define BSP_ADS1278_CONFIG_DMAMUX_CLOCK          RCU_DMAMUX
#define BSP_ADS1278_CONFIG_DMA_TX_CHANNEL        DMA_CH2
#define BSP_ADS1278_CONFIG_DMA_RX_CHANNEL        DMA_CH3
#define BSP_ADS1278_CONFIG_DMA_TX_REQUEST        DMA_REQUEST_SPI1_TX
#define BSP_ADS1278_CONFIG_DMA_RX_REQUEST        DMA_REQUEST_SPI1_RX
#define BSP_ADS1278_CONFIG_DMA_RX_IRQn           DMA0_Channel3_IRQn

/* PE15映射到EXTI15，只响应DRDY#下降沿。 */
#define BSP_ADS1278_CONFIG_DRDY_EXTI_PORT        EXTI_SOURCE_GPIOE
#define BSP_ADS1278_CONFIG_DRDY_EXTI_PIN         EXTI_SOURCE_PIN15
#define BSP_ADS1278_CONFIG_DRDY_EXTI_LINE        EXTI_15
#define BSP_ADS1278_CONFIG_DRDY_EXTI_IRQn        EXTI10_15_IRQn

/*
 * 中断内不调用FreeRTOS接口，可使用高于RTOS系统调用阈值的优先级。
 * DMA完成中断必须高于DRDY：当384位已经搬完且下一次DRDY紧接着到达时，
 * 应先发布并关闭上一帧，避免把“DMA完成中断尚未调度”误判成真实跨帧。
 */
#define BSP_ADS1278_CONFIG_DMA_IRQ_PRIORITY      2U
#define BSP_ADS1278_CONFIG_DRDY_IRQ_PRIORITY     3U

/*
 * PLL2：25MHz HXTAL / 5 × 54 / 5 = 54MHz PLL2P。
 * PLL2专用于产品功能板的ADS1278，避免运行时关闭和重配PLL1
 * 影响已启动的核心板、USB或网络外设。Q、R输出当前未使用。
 */
#define BSP_ADS1278_CONFIG_PLL2_PSC             5U
#define BSP_ADS1278_CONFIG_PLL2_N               54U
#define BSP_ADS1278_CONFIG_PLL2_P               5U
#define BSP_ADS1278_CONFIG_PLL2_Q               5U
#define BSP_ADS1278_CONFIG_PLL2_R               5U

/*
 * 外部27MHz主时钟在高分辨率模式下按512分频，约52.734kSPS/通道。
 * 跳帧读取只降低MCU读取密度，ADC转换率不变；有效交付速率为
 * 52.734kSPS除以BSP_ADS1278_CONFIG_FRAME_SKIP_INTERVAL。
 */
#define BSP_ADS1278_CONFIG_MCLK_HZ              27000000U
#define BSP_ADS1278_CONFIG_DATA_RATE_DIVIDER    512U

/* REF5025标称2.5V；电压换算结果表示ADC引脚AINP-AINN，不含前端增益反算。 */
#define BSP_ADS1278_CONFIG_VREF_UV              2500000U

/* SYNC#低脉冲软件循环次数；不是微秒单位，实际脉宽与CPU和编译优化有关。 */
#define BSP_ADS1278_CONFIG_SYNC_DELAY_LOOPS     128U

/* 两片ADS1278组成一条DOUT1/DIN菊花链。 */
#define BSP_ADS1278_DEVICE_COUNT                 2U     /* 菊花链中的ADS1278器件数量。 */
#define BSP_ADS1278_CHANNELS_PER_DEVICE          8U     /* 单片ADS1278同步采样通道数。 */
#define BSP_ADS1278_CHANNEL_COUNT                16U    /* 双片合计通道数：2×8。 */
#define BSP_ADS1278_BYTES_PER_CHANNEL            3U     /* 每通道24bit，即3字节。 */
#define BSP_ADS1278_FRAME_BYTES                  48U    /* 每帧长度：16×3=48字节。 */
#define BSP_ADS1278_SPI_FRAME_COUNT              BSP_ADS1278_CHANNEL_COUNT /* 16个24bit SPI帧。 */

/*! \brief ADS1278驱动接口统一返回状态。 */
typedef enum
{
    BSP_ADS1278_OK = 0,                       /* 操作成功。 */
    BSP_ADS1278_ERROR_ARGUMENT = -1,          /* 调用者传入空指针等非法参数。 */
    BSP_ADS1278_ERROR_CLOCK = -2,             /* PLL2配置失败或PLL2无法稳定。 */
    BSP_ADS1278_ERROR_NOT_INITIALIZED = -3,   /* 驱动尚未成功初始化。 */
    BSP_ADS1278_ERROR_DRDY_TIMEOUT = -4,      /* 等待低有效DRDY#超时。 */
    BSP_ADS1278_ERROR_SPI_TX_TIMEOUT = -5,    /* 等待SPI发送FIFO可写超时。 */
    BSP_ADS1278_ERROR_SPI_RX_TIMEOUT = -6,    /* 等待SPI接收FIFO有数据超时。 */
    BSP_ADS1278_ERROR_NO_DATA = -7            /* DMA尚未完成第一帧。 */
} bsp_ads1278_status_t;

/*! \brief SPI超时发生阶段，用于实板诊断。 */
typedef enum
{
    BSP_ADS1278_DIAG_PHASE_NONE = 0,          /* 当前没有SPI超时。 */
    BSP_ADS1278_DIAG_PHASE_TX_READY,          /* 超时发生在等待TP发送就绪标志。 */
    BSP_ADS1278_DIAG_PHASE_RX_READY           /* 超时发生在等待RP接收就绪标志。 */
} bsp_ads1278_diag_phase_t;

/*! \brief 最近一次SPI传输的诊断快照。 */
typedef struct
{
    bsp_ads1278_diag_phase_t phase;            /* 超时阶段；NONE表示最近一帧成功。 */
    uint32_t byte_index;                       /* 失败字节下标，成功时等于48。 */
    uint32_t spi_status;                       /* 故障或完成时的SPI_STAT寄存器快照。 */
} bsp_ads1278_diag_t;

/*! \brief DRDY EXTI与SPI DMA运行状态快照，用于上板定位首帧卡点。 */
typedef struct
{
    uint8_t busy;                              /* 已收到DRDY且SPI正在传输。 */
    uint8_t armed;                             /* DMA已预装，正在等待下一次DRDY。 */
    uint8_t has_frame;                         /* 至少成功完成过一帧。 */
    uint8_t error_flags;                       /* bit0=FEE bit1=SDE bit2=TAE。 */
    uint8_t discard_frame;                     /* 当前DMA为清除旧DRDY的丢弃帧。 */
    uint8_t frame_invalid;                     /* 当前DMA已经检测到跨帧。 */
    uint32_t rx_remaining;                     /* RX DMA尚未搬运的24bit字数。 */
    uint32_t tx_remaining;                     /* TX DMA尚未写入FIFO的字数。 */
    uint32_t spi_status;                       /* SPI_STAT寄存器原始值。 */
    uint32_t spi_curcnum;                      /* SPI_CTL1[15:0]当前会话剩余计数。 */
    uint32_t start_count;                      /* SPI DMA统一启动函数累计执行次数。 */
    uint32_t overrun_rx_remaining;             /* 最近一次跨帧瞬间的RX剩余数。 */
    uint32_t overrun_tx_remaining;             /* 最近一次跨帧瞬间的TX剩余数。 */
    uint32_t overrun_spi_status;               /* 最近一次跨帧瞬间的SPI状态。 */
    uint32_t dma_fee_count;                    /* DMA FIFO异常累计次数。 */
    uint32_t dma_sde_count;                    /* DMA单数据模式异常累计次数。 */
    uint32_t dma_tae_count;                    /* DMA传输访问错误累计次数。 */
    uint8_t tae_snapshot_valid;                /* 已锁存首次TAE原始现场。 */
    uint32_t tae_chctl;                        /* TAE时DMA CH3控制寄存器。 */
    uint32_t tae_chcnt;                        /* TAE时DMA CH3剩余计数。 */
    uint32_t tae_paddr;                        /* TAE时DMA外设地址。 */
    uint32_t tae_maddr;                        /* TAE时DMA存储器地址。 */
    uint32_t tae_chfctl;                       /* TAE时DMA FIFO控制寄存器。 */
    uint32_t tae_dmamux;                       /* TAE时DMAMUX CH3配置。 */
    uint32_t tae_spi_ctl0;                     /* TAE时SPI CTL0。 */
    uint32_t tae_spi_cfg0;                     /* TAE时SPI CFG0。 */
    uint32_t tae_spi_status;                   /* TAE时SPI STAT。 */
    uint32_t tae_spi_cnum;                     /* TAE时SPI会话剩余计数。 */
} bsp_ads1278_dma_diag_t;

/** @brief 首次长启动间隔的观察入口；不是故障原因分类。 */
typedef enum
{
    BSP_ADS1278_GAP_TASK = 1,   /* 任务service补救前。 */
    BSP_ADS1278_GAP_DRDY = 2,   /* DRDY ISR清标志前。 */
    BSP_ADS1278_GAP_DMA = 3,    /* RX DMA ISR清标志/重装前。 */
    BSP_ADS1278_GAP_START = 4   /* 统一启动函数改变busy/MSTART前。 */
} bsp_ads1278_gap_source_t;

/** @brief 只读首次空窗现场；寄存器依次读取，并非硬件原子快照。 */
typedef struct
{
    uint32_t source;
    uint32_t since_start_cycles;
    uint32_t since_rx_irq_cycles; /* rx_irq_count=0时此字段无效。 */
    uint32_t cycles_per_us;
    uint32_t start_count;
    uint32_t sequence;
    uint32_t rx_irq_count;
    uint32_t overrun_count;
    uint32_t busy;
    uint32_t armed;
    uint32_t invalid;
    uint32_t discard;
    uint32_t hard_pending;
    uint32_t drdy_level;
    uint32_t rx_remaining;
    uint32_t tx_remaining;
    uint32_t rx_ctl;
    uint32_t tx_ctl;
    uint32_t dma_intf0;           /* DMA0 CH2/CH3所在的原始标志寄存器。 */
    uint32_t spi_status;
    uint32_t spi_ctl0;
    uint32_t spi_cnum;
    uint32_t exti_enable;         /* EXTI15使能位，归一为0/1。 */
    uint32_t exti_pending;        /* EXTI15挂起位，归一为0/1。 */
    uint32_t nvic_enable;         /* bit0=RX DMA IRQ，bit1=DRDY IRQ。 */
    uint32_t nvic_pending;        /* bit0=RX DMA IRQ，bit1=DRDY IRQ。 */
    uint32_t nvic_active;         /* bit0=RX DMA IRQ，bit1=DRDY IRQ。 */
    uint32_t primask;
    uint32_t basepri;
    uint32_t ipsr;
    uint32_t changed;             /* 读取期间检测到ISR/启动/计数变化，1=非一致现场。 */
} bsp_ads1278_gap_diag_t;

/*
 * 菊花链输出顺序：
 * ADS1278-2 DOUT1 接入 ADS1278-1 DIN，MCU 从 ADS1278-1 DOUT1 读取，
 * 因此前 8 个采样为 ADS1278-1，后 8 个采样为 ADS1278-2。
 */
typedef enum
{
    BSP_ADS1278_CHANNEL_CONTACT1_NO = 0,       /* ADS1278-1 CH1：触点组1 NO-COM压降。 */
    BSP_ADS1278_CHANNEL_CONTACT1_NC,           /* ADS1278-1 CH2：触点组1 NC-COM压降。 */
    BSP_ADS1278_CHANNEL_CONTACT2_NO,           /* ADS1278-1 CH3：触点组2 NO-COM压降。 */
    BSP_ADS1278_CHANNEL_CONTACT2_NC,           /* ADS1278-1 CH4：触点组2 NC-COM压降。 */
    BSP_ADS1278_CHANNEL_CONTACT3_NO,           /* ADS1278-1 CH5：触点组3 NO-COM压降。 */
    BSP_ADS1278_CHANNEL_CONTACT3_NC,           /* ADS1278-1 CH6：触点组3 NC-COM压降。 */
    BSP_ADS1278_CHANNEL_CONTACT4_NO,           /* ADS1278-1 CH7：触点组4 NO-COM压降。 */
    BSP_ADS1278_CHANNEL_CONTACT4_NC,           /* ADS1278-1 CH8：触点组4 NC-COM压降。 */
    BSP_ADS1278_CHANNEL_RESERVED1,             /* ADS1278-2 CH1：当前预留。 */
    BSP_ADS1278_CHANNEL_RESERVED2,             /* ADS1278-2 CH2：当前预留。 */
    BSP_ADS1278_CHANNEL_RESERVED3,             /* ADS1278-2 CH3：当前预留。 */
    BSP_ADS1278_CHANNEL_RESERVED4,             /* ADS1278-2 CH4：当前预留。 */
    BSP_ADS1278_CHANNEL_CURRENT_SOURCE4,       /* ADS1278-2 CH5：恒流源4监测。 */
    BSP_ADS1278_CHANNEL_CURRENT_SOURCE3,       /* ADS1278-2 CH6：恒流源3监测。 */
    BSP_ADS1278_CHANNEL_CURRENT_SOURCE2,       /* ADS1278-2 CH7：恒流源2监测。 */
    BSP_ADS1278_CHANNEL_CURRENT_SOURCE1        /* ADS1278-2 CH8：恒流源1监测。 */
} bsp_ads1278_channel_t;

/*! \brief 完整解码后的双片同步采样帧。 */
typedef struct
{
    int32_t channel[BSP_ADS1278_CHANNEL_COUNT]; /* 16路已符号扩展的24位原始码。 */
    uint32_t sequence;                          /* 成功读取帧的单调递增序号。 */
} bsp_ads1278_frame_t;

/*!
    \brief      初始化 ADS1278 采样接口并发送同步脉冲
    \details    依次配置PLL2/SPI1时钟、GPIO和SPI主机，然后向两片器件
                发送一次低有效SYNC#脉冲。调用其他采样接口前必须先成功调用。
    \retval     BSP_ADS1278_OK 初始化成功
    \retval     BSP_ADS1278_ERROR_CLOCK 时钟配置或稳定等待失败
*/
bsp_ads1278_status_t bsp_ads1278_init(void);

/*!
    \brief      向两片 ADS1278 发送低有效同步脉冲
    \details    两片器件共用SYNC#，该脉冲用于对齐两片数字滤波器的转换相位。
                未初始化时函数直接返回，不操作GPIO。
*/
void bsp_ads1278_sync(void);

/*!
    \brief      查询 DRDY# 是否为低电平
    \details    FORMAT=001时DRDY#为低表示一帧新数据已准备好。
    \retval     1U：数据就绪；0U：数据未就绪
*/
uint8_t bsp_ads1278_data_ready(void);

/*!
    \brief      兼容接口：复制最近完成的DMA帧并输出48字节原始数据
    \details    函数不会直接操作SPI，timeout_loop参数仅为兼容旧调用保留。
    \param[out] data  原始帧缓冲区，长度必须至少为 BSP_ADS1278_FRAME_BYTES
    \param[in]  timeout_loop  每个等待阶段的最大轮询次数
    \retval     BSP_ADS1278_OK 成功读取48字节
    \retval     BSP_ADS1278_ERROR_ARGUMENT data为空
    \retval     BSP_ADS1278_ERROR_NOT_INITIALIZED 驱动未初始化
    \retval     BSP_ADS1278_ERROR_DRDY_TIMEOUT 等待数据就绪超时
    \retval     BSP_ADS1278_ERROR_SPI_TX_TIMEOUT SPI发送阶段超时
    \retval     BSP_ADS1278_ERROR_SPI_RX_TIMEOUT SPI接收阶段超时
*/
bsp_ads1278_status_t bsp_ads1278_read_raw(uint8_t *data, uint32_t timeout_loop);

/*!
    \brief      兼容接口：复制最近完成的16通道DMA采样帧
    \details    timeout_loop参数仅为兼容旧调用保留；新代码优先调用
                bsp_ads1278_get_latest_frame()。
    \param[out] frame  解码后的采样帧
    \param[in]  timeout_loop  每个等待阶段的最大轮询次数
    \retval     BSP_ADS1278_OK 读取和解码成功
    \retval     其他值 由bsp_ads1278_read_raw()透传的错误
*/
bsp_ads1278_status_t bsp_ads1278_read_frame(bsp_ads1278_frame_t *frame, uint32_t timeout_loop);

/*!
    \brief      复制DRDY EXTI + SPI DMA最近完成的一帧
    \details    DMA以两个32字节对齐缓冲交替接收。接口在极短临界区内复制
                最近完整的16个24bit字，随后在临界区外完成符号扩展。
                因而调用者不会读到DMA正在改写的半帧。
    \param[out] frame  最近完成的16通道采样帧
    \retval     BSP_ADS1278_OK 已复制完整帧
    \retval     BSP_ADS1278_ERROR_NO_DATA 初始化后尚无完整DMA帧
*/
bsp_ads1278_status_t bsp_ads1278_get_latest_frame(bsp_ads1278_frame_t *frame);

/*!
    \brief      请求在下一次DRDY下降沿采集一帧
    \details    当前已有请求或DMA正在传输时不重复装载。连续采集由DMA完成
                ISR自动预装下一帧；本接口仅用于初始化或异常恢复后的显式请求。
    \retval     1U 已装载新请求；0U 当前请求尚未完成或驱动未初始化
*/
uint8_t bsp_ads1278_request_frame(void);

/*!
    \brief      在任务上下文处理跨帧/DMA错误后的SPI边界重建
    \retval     1U 本次执行了恢复；0U 当前没有待处理恢复
*/
uint8_t bsp_ads1278_service(void);

/** @brief 任务读取冻结的首次空窗；1=已复制，0=未捕获/关闭/空指针；不清除现场。 */
uint8_t bsp_ads1278_get_first_gap(bsp_ads1278_gap_diag_t *diag);

/*! \brief 获取DRDY到来时上一帧仍未完成的累计次数。 */
uint32_t bsp_ads1278_dma_overrun_count(void);

/*! \brief 获取DMA传输错误累计次数。 */
uint32_t bsp_ads1278_dma_error_count(void);

/* 以下两个入口仅由芯片中断向量转发，应用层不得直接调用。 */
void bsp_ads1278_drdy_irq_handler(void);
void bsp_ads1278_dma_rx_irq_handler(void);

/*!
    \brief      读取最近一次 SPI 超时诊断快照
    \param[out] diag  诊断结构体；传入NULL时不执行任何操作
    \details    该接口只复制驱动内部快照，不读取或修改SPI硬件状态。
*/
void bsp_ads1278_get_diag(bsp_ads1278_diag_t *diag);

/*! \brief 读取当前EXTI/DMA/SPI状态，不修改采集过程。 */
void bsp_ads1278_get_dma_diag(bsp_ads1278_dma_diag_t *diag);

/*!
    \brief      强制恢复卡死的SPI/DMA采集事务
    \details    由应用任务在检测到busy长时间未结束时调用；停止当前DMA并
                完整重置SPI外设后重新预装采集，被中断的半帧不发布。正常
                采集期间无需调用，也不会被调用方触发。
*/
void bsp_ads1278_recover_stalled(void);

/*!
    \brief      获取每通道采样率，返回值按 SPS x 1000 表示
    \details    根据模块配置中的外部MCLK频率和工作模式数据率分频系数计算。
    \retval     例如 52734375 表示 52734.375 SPS/ch
*/
uint32_t bsp_ads1278_sample_rate_sps_x1000(void);

/*!
    \brief      将ADS1278的24位二补码转换结果换算为输入引脚差分电压

    ADS1278的理想差分输入范围为-VREF至+VREF，数字输出采用24位二补码：
    - 0x7FFFFF对应接近+VREF；
    - 0x000000对应0V；
    - 0x800000对应-VREF。

    bsp_ads1278_read_frame()已经将24位数据符号扩展为int32_t，因此本函数
    直接按下式换算：

        voltage_uV = code * VREF_uV / 2^23

    当前VREF由原理图U30 REF5025提供，配置标称值为2,500,000uV。
    本函数得到的是ADS1278引脚处AINP-AINN的差分电压，不包含INA818、
    THS4551、采样电阻和业务校准系数的反向换算。

    \param[in]  code  已符号扩展的24位转换码，理想范围-8388608~8388607
    \retval     ADS1278输入端AINP-AINN差分电压，单位uV
*/
int32_t bsp_ads1278_code_to_uv(int32_t code);

/*!
    \brief      将 ADS1278 的三字节二进制补码转换为 int32_t
    \param[in]  data  三字节数组，顺序为MSB、MID、LSB
    \retval     符号扩展后的32位有符号数；data为NULL时返回0
*/
int32_t bsp_ads1278_decode_s24(const uint8_t data[3]);

#ifdef __cplusplus
}                                             /* extern "C" */
#endif

#endif /* BSP_ADS1278_H */
