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

/* ======================== 硬件设计约束（需实板核对） ========================
 * - 两片ADS1278共用27MHz CLK、SCLK、SYNC#和DRDY#；
 * - 两片器件的FORMAT[2:0]均为001，SPI/TDM Fixed；
 * - 设计目标为MODE[1:0]=01（High-Resolution）、CLKDIV=1；
 *   软件无法读取这些绑带引脚，必须结合DRDY周期或直接测量引脚确认；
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
#define BSP_ADS1278_CONFIG_SPI_DATA_SIZE         SPI_DATASIZE_8BIT

/* 两片ADS1278的FORMAT设计值为001；该宏用于声明硬件约束，MCU不能运行时改写。 */
#define BSP_ADS1278_CONFIG_FORMAT_BITS           0x01U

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
 * 整帧合理性过滤：菊花链位错位/跨转换撕裂帧在实板表现为大量通道同时
 * 跳到接近±满量程的规则化大数。单帧内超过该通道数的码值绝对值高于
 * 门限时整帧丢弃并计诊断，不交付应用。
 */
#define BSP_ADS1278_CONFIG_FRAME_REJECT_CHANNELS  12U
/* 单通道判定门限0x780000约折合2344mV（满量程2500mV的93.75%）。 */
#define BSP_ADS1278_CONFIG_FRAME_REJECT_CODE      0x00780000UL
/*
 * DRDY静默自愈超时，固定单位为毫秒。armed等待期间DRDY#持续为高达到
 * 该时间后，驱动才允许补发一次SYNC#脉冲重启数字滤波器。该判定必须
 * 使用真实系统时间，不能使用service()调用次数；否则任务高频轮询会把
 * 50次误判成不足1ms，并持续复位数字滤波器，导致DRDY永远不能产生。
 */
#define BSP_ADS1278_CONFIG_SILENCE_RECOVER_MS     50U

/*
 * 连续出现该次数的“DMA忙期间DRDY下降沿”后，锁存为硬件模式/吞吐不匹配。
 * 两片ADS1278菊花链一帧固定需要384个SCLK；若实装模式使转换周期短于
 * 384位读取时间，任何软件重试都无法得到完整帧。锁存后驱动停止
 * DRDY中断、SPI和DMA，并停止向应用发布可能发生通道错位的数据。
 */
#define BSP_ADS1278_CONFIG_TIMING_MISMATCH_LIMIT   8U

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
 * SPI1 DMA资源固定分配：DMA0_CH3接收ADC码，DMA0_CH2发送48个
 * 8位零值。RX在DRDY前使能，TX只预装参数；DRDY中断先使能
 * TX DMA向发送FIFO装入首字节，再执行MSTART开始移位。两通道
 * 均为实际占用，其他模块不得重复使用。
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
 * DRDY中断必须高于DMA完成中断：当前27MHz读取384位需约14.22us，距离
 * 18.96us转换周期仅约4.74us。DRDY必须第一时间启动SPI；读取期间若下一
 * DRDY到达，也必须先标记frame_invalid，禁止DMA完成ISR清掉边沿后误发布
 * 跨转换混合帧。DRDY处理函数对RX=0的完成短窗口已有独立收尾路径。
 */
#define BSP_ADS1278_CONFIG_DMA_IRQ_PRIORITY      2U
#define BSP_ADS1278_CONFIG_DRDY_IRQ_PRIORITY     1U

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

/* 外部27MHz主时钟在高分辨率模式下按512分频，约52.734kSPS/通道。 */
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
#define BSP_ADS1278_SPI_TRANSFER_COUNT           BSP_ADS1278_FRAME_BYTES /* DMA按8bit搬运，共48次。 */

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
    uint8_t frame_invalid;                     /* 当前DMA已在48字节完成前检测到新DRDY下降沿。 */
    uint8_t resync_pending;                     /* 等待任务上下文发送SYNC并重建DMA。 */
    uint8_t timing_mismatch_latched;            /* 连续帧内DRDY已锁存为模式/吞吐不匹配。 */
    uint32_t rx_remaining;                     /* RX DMA尚未搬运的8bit字节数，完整帧初值为48。 */
    uint32_t tx_remaining;                     /* TX DMA尚未写入FIFO的8bit字节数，完整帧初值为48。 */
    uint32_t spi_status;                       /* SPI_STAT寄存器原始值。 */
    uint32_t spi_curcnum;                      /* SPI_CTL1[15:0]当前会话剩余计数。 */
    uint32_t start_count;                      /* SPI DMA统一启动函数累计执行次数。 */
    uint32_t overrun_rx_remaining;             /* 最近一次帧内DRDY瞬间的RX剩余字节数。 */
    uint32_t overrun_tx_remaining;             /* 最近一次帧内DRDY瞬间的TX剩余字节数。 */
    uint32_t overrun_spi_status;               /* 最近一次帧内DRDY瞬间的SPI状态。 */
    uint32_t invalid_frame_drop_count;          /* 因帧内DRDY而确认丢弃的完整事务数。 */
    uint32_t consecutive_overrun_count;         /* 当前连续帧内DRDY事务数；有效帧发布后清零。 */
    uint32_t frame_reject_count;               /* 整帧合理性过滤累计丢弃帧数。 */
    uint32_t all_zero_reject_count;             /* 16通道全零伪帧累计丢弃数。 */
    uint32_t silence_recover_count;            /* DRDY静默自愈累计SYNC脉冲数。 */
    uint32_t resync_count;                     /* DMA硬错误/DRDY静默同步重建累计次数。 */
} bsp_ads1278_dma_diag_t;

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
    \details    当前已有请求或DMA正在传输时不重复装载。通常无需由应用显式
                调用，因为get_latest_frame()成功取帧后会自动请求下一帧。
    \retval     1U 已装载新请求；0U 当前请求尚未完成或驱动未初始化
*/
uint8_t bsp_ads1278_request_frame(void);

/*!
    \brief      处理ADS1278同步重建与DRDY边沿异常
    \details    DMA硬错误或DRDY长时间静默时，在任务上下文发送SYNC并重新
                预装DMA；旧帧和真实跨帧只等待下一DRDY，不触发SYNC。正常
                DRDY边沿仍由EXTI直接启动MSTART。静默恢复依据now_ms计算
                真实经过时间，不依赖本函数调用频率。
    \param[in]  now_ms 当前单调递增系统时间，固定单位为毫秒，允许回绕
    \retval     1U 本次完成了同步重建；0U 当前无需处理
*/
uint8_t bsp_ads1278_service(uint32_t now_ms);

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
