/*!
    \file    bsp_ads1278.c
    \brief   ADS1278 双芯片菊花链采样驱动

    \details 本文件只负责ADS1278模块的板级硬件访问：
             - 配置SPI1内核时钟、GPIO和SPI主机；
             - 通过共用SYNC#同步两片ADS1278；
             - 由DRDY#下降沿EXTI启动预装好的SPI DMA传输；
             - 使用两个Cache行对齐缓冲交替接收16通道完整帧；
             - 将24位二补码转换为int32_t及ADC输入端微伏值；
             - 保存SPI超时现场，便于应用测试任务定位硬件通信问题。

             通道业务含义、前端增益和校准不在本驱动中处理，避免板级
             驱动与继电器测试流程耦合。

    \par 当前ADC采集步骤

    一、上电初始化：
    1. 应用层调用bsp_ads1278_init()。
    2. 清零初始化标志、成功帧序号和SPI诊断信息。
    3. 根据25MHz HXTAL配置PLL2P=54MHz，并选择PLL2P作为SPI1
       内核时钟；SPI再经过2分频输出27MHz SCLK。
    4. 配置PB10为SPI1_SCK、PC2为SPI1_MISO、PH9为SYNC#推挽输出、
       PE15为DRDY#输入。
    5. 将SPI1配置为主机、全双工、8位、MSB优先、模式0、软件NSS；
       DMA连续搬运48字节，应用再按每3字节重组一个24位转换码。
    6. 设置驱动初始化完成标志，调用bsp_ads1278_sync()将PH9拉低
       一段时间后恢复高电平，使两片ADS1278的数字滤波器同步。

    二、连续采集一帧数据：
    1. 初始化DMA0_CH2作为SPI1_TX、DMA0_CH3作为SPI1_RX，并准备两个
       32字节Cache行对齐的64字节接收缓冲。
    2. 初始化或应用取走上一帧后，预装48个全零TX字节，并把RX DMA
       指向下一只乒乓缓冲；TX/RX计数均固定为48字节。
    3. PE15/DRDY#真实下降沿触发EXTI15；中断先满足数据建立保护时间，
       再设置忙状态并启动MSTART。
    4. SPI连续输出16×24=384个SCLK，RX DMA把16个转换码写入当前缓冲。
    5. 本帧DMA期间保持DRDY EXTI监测；下一DRDY到来时若RX仍有剩余，
       表示384位尚未读完，当前帧锁存无效并在DMA结束后整帧丢弃；若
       RX已经归零，则只是DMA完成中断尚未执行的边界竞争，上一帧正常
       收尾，并把当前DRDY直接作为下一帧起点。
    6. DMA0_CH3完成中断停止本帧、维护D-Cache、发布完整缓冲和sequence，
       并关闭DRDY EXTI，避免产生52.7kHz空采集中断。
    7. 应用层调用bsp_ads1278_get_latest_frame()；驱动复制最近完整帧并
       自动请求下一帧，下一次真实DRDY下降沿再启动DMA。
    8. bsp_ads1278_read_frame()/read_raw()保留为兼容接口，内部同样只复制
       最近完成的DMA帧，不再直接轮询或操作SPI。

    三、电压换算：
    1. 应用层需要ADC输入端电压时，对每个原始码调用
       bsp_ads1278_code_to_uv()。
    2. 按“code × VREF / 2^23”计算AINP-AINN差分电压，当前VREF
       标称值为2,500,000uV。
    3. 该结果只是ADS1278输入引脚处的差分电压；继电器端实际电压
       还需要在应用测量层结合模拟前端增益、采样电阻和标定参数换算。

    \par 菊花链数据顺序
    ADS1278-2 DOUT1连接ADS1278-1 DIN，MCU从ADS1278-1 DOUT1读取。
    因此前24字节为ADS1278-1的CH1~CH8，后24字节为ADS1278-2的
    CH1~CH8；每个通道均按高字节、中字节、低字节顺序输出。
*/

#include "bsp_ads1278.h"         /* ADS1278板级驱动对外接口。 */
#include "gd32h7xx.h"            /* GD32H7外设寄存器及标准外设库接口。 */
#include <stddef.h>               /* NULL定义。 */

/* 每个DMA缓冲为16×4=64字节，正好覆盖两个Cortex-M7 D-Cache行。 */
#define BSP_ADS1278_DMA_BUFFER_BYTES            64U

/* 24位二补码的正比例分母2^23，用于将转换码换算为输入端电压。 */
#define BSP_ADS1278_POSITIVE_FULL_SCALE_CODE    8388608LL

/* 驱动初始化标志：成功完成时钟、GPIO和SPI配置后置1。 */
static uint8_t s_ads1278_initialized;

/* 成功读取帧的累计序号；初始化时清零，失败读取不递增。 */
static uint32_t s_ads1278_sequence;

/* 最近一次已经交付给应用的帧序号，防止旧帧被反复当作新采样打印。 */
static uint32_t s_ads1278_delivered_sequence;

/* 最近一次SPI读取的诊断快照，供实板调试接口读取。 */
static bsp_ads1278_diag_t s_ads1278_diag;

/*
 * DMA缓冲必须32字节对齐，避免Cache维护误伤相邻全局变量。
 * 每帧有48个有效字节，缓冲补齐到64字节（两个Cache行）。
 * TX缓冲只含零值；RX使用乒乓缓冲，DMA永远不会覆盖最近正在复制的帧。
 */
__ALIGNED(32) static uint8_t s_ads1278_dma_tx[BSP_ADS1278_DMA_BUFFER_BYTES];
__ALIGNED(32) static uint8_t s_ads1278_dma_rx[2U][BSP_ADS1278_DMA_BUFFER_BYTES];

/* 以下变量同时由中断和任务访问，必须使用volatile并在复制时建立临界区。 */
static volatile uint8_t s_ads1278_dma_busy;
static volatile uint8_t s_ads1278_dma_armed;
static volatile uint8_t s_ads1278_dma_write_index;
static volatile uint8_t s_ads1278_dma_complete_index;
static volatile uint8_t s_ads1278_dma_has_frame;
/* 当前DMA只用于清除旧DRDY时置1；该帧完成后不得发布给应用。 */
static volatile uint8_t s_ads1278_dma_discard_frame;
/* 当前完整读取期间再次出现DRDY时置1，禁止发布已经跨帧的数据。 */
static volatile uint8_t s_ads1278_dma_frame_invalid;
/* 跨帧或DMA异常后置1，由任务上下文统一发送SYNC并重新预装DMA。 */
static volatile uint8_t s_ads1278_resync_pending;
/* 统一启动函数累计执行次数，用于区分“未触发”和“启动后未搬运”。 */
static volatile uint32_t s_ads1278_dma_start_count;
static volatile uint32_t s_ads1278_dma_overrun;
static volatile uint32_t s_ads1278_dma_error;
static volatile uint32_t s_ads1278_overrun_rx_remaining;
static volatile uint32_t s_ads1278_overrun_tx_remaining;
static volatile uint32_t s_ads1278_overrun_spi_status;
/* DMA跑满48字节后，因帧内DRDY证据而被明确丢弃的事务累计数。 */
static volatile uint32_t s_ads1278_invalid_frame_drop_count;
/* 连续跨越下一DRDY边界的事务数；用于识别不可由软件重试修复的吞吐不匹配。 */
static volatile uint32_t s_ads1278_consecutive_overrun_count;
/* 达到连续跨帧门限后锁存，重新初始化驱动前禁止发布采样帧。 */
static volatile uint8_t s_ads1278_timing_mismatch_latched;
/* 整帧合理性过滤累计丢弃的撕裂帧数量，仅任务上下文访问。 */
static uint32_t s_ads1278_frame_reject_count;
/* 16个原始24位字全部为零的伪帧累计数量，仅任务上下文访问。 */
static uint32_t s_ads1278_all_zero_reject_count;
/* armed等待期间DRDY持续为高的起始时间，固定单位为毫秒。 */
static uint32_t s_ads1278_armed_silent_since_ms;
/* 置1表示静默计时已经开始，避免系统时间为0时产生歧义。 */
static uint8_t s_ads1278_armed_silent_timing;
/* DRDY静默自愈累计发出的SYNC脉冲次数。 */
static uint32_t s_ads1278_silence_recover_count;
/* DMA硬错误或DRDY静默后通过SYNC重新建立转换相位的累计次数。 */
static uint32_t s_ads1278_resync_count;

/* 本文件内部辅助函数声明，不暴露给应用层。 */
static bsp_ads1278_status_t bsp_ads1278_clock_init(void);
static void bsp_ads1278_gpio_init(void);
static void bsp_ads1278_spi_init(void);
static void bsp_ads1278_dma_init(void);
static void bsp_ads1278_exti_init(void);
static void bsp_ads1278_dma_arm(uint8_t buffer_index);
static void bsp_ads1278_start_armed_transfer(void);
static void bsp_ads1278_rearm_after_discard(uint8_t buffer_index);
static void bsp_ads1278_schedule_resync(void);
static uint8_t bsp_ads1278_resync_and_arm(void);
static void bsp_ads1278_mark_frame_invalid(uint32_t rx_remaining,
                                           uint32_t tx_remaining);
static void bsp_ads1278_stop_on_timing_mismatch(void);

/*!
    \brief      配置ADS1278串行读取所需的SPI1内核时钟
    \details    使用25MHz HXTAL配置独立PLL2P=54MHz，再经SPI预分频得到
                27MHz SCLK。该时钟只用于MCU的SPI1外设；ADS1278外部
                MCLK由板上27MHz时钟源提供。
    \retval     BSP_ADS1278_OK 时钟配置并稳定
    \retval     BSP_ADS1278_ERROR_CLOCK PLL参数无效或PLL2未稳定
*/
static bsp_ads1278_status_t bsp_ads1278_clock_init(void)
{
    /*
     * HXTAL=25MHz，PLL2 VCO = 25 / 5 * 54 = 270MHz，
     * PLL2P = 270 / 5 = 54MHz，SPI1 /2 = 27MHz。
     * 384 个 SCLK 用时约 14.22us，小于高分辨率模式的 18.96us
     * 采样周期；fSCLK/fCLK=1，符合 ADS1278 推荐时钟比例。
     */
    /* PLL2当前专用于ADS1278，修改参数前先关闭PLL2。 */
    rcu_osci_off(RCU_PLL2_CK);
    if(ERROR == rcu_pll2_config(BSP_ADS1278_CONFIG_PLL2_PSC,
                                BSP_ADS1278_CONFIG_PLL2_N,
                                BSP_ADS1278_CONFIG_PLL2_P,
                                BSP_ADS1278_CONFIG_PLL2_Q,
                                BSP_ADS1278_CONFIG_PLL2_R)) {
        return BSP_ADS1278_ERROR_CLOCK;
    }

    /* 声明PLL输入频率范围和VCO范围，使硬件采用正确的工作档位。 */
    rcu_pll_input_output_clock_range_config(IDX_PLL2,
                                            RCU_PLL2RNG_4M_8M,
                                            RCU_PLL2VCO_150M_420M);
    /* 仅启用本模块使用的PLL2P输出，然后启动PLL并等待锁定。 */
    rcu_pll_clock_output_enable(RCU_PLL2P);
    rcu_osci_on(RCU_PLL2_CK);
    if(ERROR == rcu_osci_stab_wait(RCU_PLL2_CK)) {
        return BSP_ADS1278_ERROR_CLOCK;
    }

    /* 将SPI1内核时钟源切换到已配置完成的PLL2P。 */
    rcu_spi_clock_config(BSP_ADS1278_CONFIG_SPI_INDEX,
                         BSP_ADS1278_CONFIG_SPI_CLOCK_SOURCE);
    return BSP_ADS1278_OK;
}

/*!
    \brief      初始化SCLK、DOUT、SYNC#和DRDY#引脚
    \details    SCLK与DOUT配置为SPI1复用功能；SYNC#配置为推挽输出且
                默认保持高电平；DRDY#配置为无上下拉输入并采用轮询读取。
*/
static void bsp_ads1278_gpio_init(void)
{
    /* 打开四组信号所在GPIO端口的外设时钟。 */
    rcu_periph_clock_enable(BSP_ADS1278_CONFIG_SCLK_CLOCK);
    rcu_periph_clock_enable(BSP_ADS1278_CONFIG_DOUT_CLOCK);
    rcu_periph_clock_enable(BSP_ADS1278_CONFIG_SYNC_CLOCK);
    rcu_periph_clock_enable(BSP_ADS1278_CONFIG_DRDY_CLOCK);

    /* PB10：SPI1_SCK，推挽高速输出，无内部上下拉。 */
    gpio_af_set(BSP_ADS1278_CONFIG_SCLK_PORT,
                BSP_ADS1278_CONFIG_SPI_GPIO_AF,
                BSP_ADS1278_CONFIG_SCLK_PIN);
    gpio_mode_set(BSP_ADS1278_CONFIG_SCLK_PORT,
                  GPIO_MODE_AF,
                  GPIO_PUPD_NONE,
                  BSP_ADS1278_CONFIG_SCLK_PIN);
    gpio_output_options_set(BSP_ADS1278_CONFIG_SCLK_PORT,
                            GPIO_OTYPE_PP,
                            GPIO_OSPEED_100_220MHZ,
                            BSP_ADS1278_CONFIG_SCLK_PIN);

    /* PC2：SPI1_MISO，只作为ADS1278菊花链数据输入。 */
    gpio_af_set(BSP_ADS1278_CONFIG_DOUT_PORT,
                BSP_ADS1278_CONFIG_SPI_GPIO_AF,
                BSP_ADS1278_CONFIG_DOUT_PIN);
    gpio_mode_set(BSP_ADS1278_CONFIG_DOUT_PORT,
                  GPIO_MODE_AF,
                  GPIO_PUPD_NONE,
                  BSP_ADS1278_CONFIG_DOUT_PIN);

    /*
     * PH9：两片ADS1278共用SYNC#。先写高电平输出锁存器，再切换为
     * 输出模式，避免初始化过程中产生非预期的低脉冲。
     */
    gpio_bit_set(BSP_ADS1278_CONFIG_SYNC_PORT, BSP_ADS1278_CONFIG_SYNC_PIN);
    gpio_mode_set(BSP_ADS1278_CONFIG_SYNC_PORT,
                  GPIO_MODE_OUTPUT,
                  GPIO_PUPD_NONE,
                  BSP_ADS1278_CONFIG_SYNC_PIN);
    gpio_output_options_set(BSP_ADS1278_CONFIG_SYNC_PORT,
                            GPIO_OTYPE_PP,
                            GPIO_OSPEED_100_220MHZ,
                            BSP_ADS1278_CONFIG_SYNC_PIN);

    /*
     * 本阶段使用轮询 DRDY，不启用 EXTI。高分辨率模式下 DRDY 频率约
     * 52.7kHz，在 DMA/消费任务接入前打开中断会造成无意义的中断负载。
     */
    gpio_mode_set(BSP_ADS1278_CONFIG_DRDY_PORT,
                  GPIO_MODE_INPUT,
                  GPIO_PUPD_NONE,
                  BSP_ADS1278_CONFIG_DRDY_PIN);
}

/*!
    \brief      将SPI1配置为ADS1278同步串行数据读取主机
    \details    使用8位、MSB优先、模式0、软件NSS、全双工配置。ADS1278
                没有命令输入，主机由TX DMA按SPI包空间请求写入零值，产生
                读取DOUT所需的SCLK（见bsp_ads1278_start_armed_transfer）。
                实板对比结论：全双工模式数据位对齐正确；只接收（MRU）
                模式在实板上出现整帧数据×2~×4的位错位（疑似RO模式与
                MRXD采样延迟的交互），因此保持全双工。
                MASP保持关闭（SPI_CONTINUOUS）：MASP的自动挂起会在
                挂起/恢复时因内部同步延迟泄漏下一帧的几个位（手册原文），
                对ADS1278这种无帧同步的连续位流会永久破坏位对齐（实板
                观察到整帧数据×2的1位移位）。
*/
static void bsp_ads1278_spi_init(void)
{
    spi_parameter_struct spi_init_struct;

    /* 使能SPI时钟并复位外设，清除上一次异常可能遗留的FIFO状态。 */
    rcu_periph_clock_enable(BSP_ADS1278_CONFIG_SPI_CLOCK);
    spi_i2s_deinit(BSP_ADS1278_CONFIG_SPI);

    /* 从库默认值开始设置，避免结构体未初始化字段影响外设行为。 */
    spi_struct_para_init(&spi_init_struct);
    spi_init_struct.device_mode = SPI_MASTER;
    spi_init_struct.trans_mode = SPI_TRANSMODE_FULLDUPLEX;
    spi_init_struct.data_size = BSP_ADS1278_CONFIG_SPI_DATA_SIZE;
    spi_init_struct.nss = SPI_NSS_SOFT;
    spi_init_struct.endian = SPI_ENDIAN_MSB;
    spi_init_struct.clock_polarity_phase = SPI_CK_PL_LOW_PH_1EDGE;
    spi_init_struct.prescale = BSP_ADS1278_CONFIG_SPI_PRESCALE;
    spi_init(BSP_ADS1278_CONFIG_SPI, &spi_init_struct);

    /* MASP必须保持关闭：自动挂起的位泄漏会破坏ADS1278的位流对齐。 */
    spi_suspend_mode_config(BSP_ADS1278_CONFIG_SPI, SPI_CONTINUOUS);

    /*
     * ADS1278在SCLK下降沿更新DOUT。27MHz时半周期只有约18.52ns，
     * 小于ADS1278规定的DOUT最大传播时间26ns；若仍在未延迟的上升沿
     * 采样，GD32可能读到上一位，使正数转换码表现为整体右移一位。
     *
     * GD32H7的MRXD配置值N代表N+1个延迟单元，每单元常温典型约
     * 0.5ns。设置23得到约12ns附加延迟，将采样点移动到下降沿后的
     * 约30.52ns，兼顾DOUT有效时间和下一下降沿前的时序余量。
     * 此配置必须在SPI未开始通信时完成，且不改变Mode 0本身。
     */
    spi_master_receive_clock_delay_set(
        BSP_ADS1278_CONFIG_SPI,
        BSP_ADS1278_CONFIG_RX_DELAY_UNITS);

    /*
     * Note 4: SPI改为8bit搬运粒度，线上仍是连续384个SCLK。
     * 这样避免GD32H7的24bit数据宽度与32bit DMA寄存器访问组合在
     * 实板上出现“DOUT已翻转、DMA缓冲却全零”。每通道仍按MSB优先
     * 的3个字节合成一个24bit二补码，不改变ADS1278 FORMAT=001。
     */
    spi_word_access_disable(BSP_ADS1278_CONFIG_SPI);
    spi_byte_access_enable(BSP_ADS1278_CONFIG_SPI);

    /* RX FIFO中存在1个完整8bit数据帧时即置RP标志。 */
    spi_fifo_threshold_level_set(BSP_ADS1278_CONFIG_SPI, SPI_FIFO_TH_01DATA);

    /* 软件NSS模式下保持内部NSS为高，防止SPI主机模式故障。 */
    spi_nss_internal_high(BSP_ADS1278_CONFIG_SPI);
    spi_enable(BSP_ADS1278_CONFIG_SPI);
}

/*!
    \brief      配置SPI1发送和接收DMA通道
    \details    RX使用DMA0_CH3从RDATA取回48个8bit字节；TX使用
                DMA0_CH2向TDATA逐字节写入48个零值。SPI的TP
                请求负责约束TX DMA写入节奏，避免CPU连续写满FIFO后丢失
                后续虚拟字，保证每帧稳定产生384个SCLK。
*/
static void bsp_ads1278_dma_init(void)
{
    dma_single_data_parameter_struct dma_init_struct;

    rcu_periph_clock_enable(BSP_ADS1278_CONFIG_DMA_CLOCK);
    rcu_periph_clock_enable(BSP_ADS1278_CONFIG_DMAMUX_CLOCK);

    dma_deinit(BSP_ADS1278_CONFIG_DMA, BSP_ADS1278_CONFIG_DMA_TX_CHANNEL);
    dma_deinit(BSP_ADS1278_CONFIG_DMA, BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);

    dma_single_data_para_struct_init(&dma_init_struct);
    dma_init_struct.request = BSP_ADS1278_CONFIG_DMA_TX_REQUEST;
    dma_init_struct.direction = DMA_MEMORY_TO_PERIPH;
    dma_init_struct.memory0_addr = (uint32_t)s_ads1278_dma_tx;
    dma_init_struct.memory_inc = DMA_MEMORY_INCREASE_ENABLE;
    dma_init_struct.periph_memory_width = DMA_PERIPH_WIDTH_8BIT;
    dma_init_struct.number = BSP_ADS1278_SPI_TRANSFER_COUNT;
    dma_init_struct.periph_addr = (uint32_t)&SPI_TDATA(BSP_ADS1278_CONFIG_SPI);
    dma_init_struct.periph_inc = DMA_PERIPH_INCREASE_DISABLE;
    dma_init_struct.priority = DMA_PRIORITY_HIGH;
    dma_single_data_mode_init(BSP_ADS1278_CONFIG_DMA,
                              BSP_ADS1278_CONFIG_DMA_TX_CHANNEL,
                              &dma_init_struct);

    dma_init_struct.request = BSP_ADS1278_CONFIG_DMA_RX_REQUEST;
    dma_init_struct.direction = DMA_PERIPH_TO_MEMORY;
    dma_init_struct.memory0_addr = (uint32_t)s_ads1278_dma_rx[0U];
    dma_init_struct.periph_addr = (uint32_t)&SPI_RDATA(BSP_ADS1278_CONFIG_SPI);
    dma_init_struct.priority = DMA_PRIORITY_ULTRA_HIGH;
    dma_single_data_mode_init(BSP_ADS1278_CONFIG_DMA,
                              BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                              &dma_init_struct);

    /*
     * 只启用RX整帧完成中断。DMA错误标志由任务侧诊断接口读取，不允许
     * 错误源反复进入高优先级中断，否则USB、网络和LED任务都会被饿死。
     */
    dma_interrupt_enable(BSP_ADS1278_CONFIG_DMA,
                         BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                         DMA_INT_FTF);

    /* DMA直接访问RAM，启用前必须把CPU Cache中的TX零数组写回实际RAM。 */
    SCB_CleanDCache_by_Addr(s_ads1278_dma_tx, BSP_ADS1278_DMA_BUFFER_BYTES);
    SCB_CleanDCache_by_Addr(s_ads1278_dma_rx[0U], BSP_ADS1278_DMA_BUFFER_BYTES);
    SCB_InvalidateDCache_by_Addr(s_ads1278_dma_rx[0U], BSP_ADS1278_DMA_BUFFER_BYTES);
    SCB_CleanDCache_by_Addr(s_ads1278_dma_rx[1U], BSP_ADS1278_DMA_BUFFER_BYTES);
    SCB_InvalidateDCache_by_Addr(s_ads1278_dma_rx[1U], BSP_ADS1278_DMA_BUFFER_BYTES);
    __DSB();

    /*
     * 全双工模式下RX DMA请求由DP（双工包）事件触发，要求DMATEN与
     * DMAREN同时为1；TX DMA则在TP表示FIFO存在包空间时写入下一个
     * 8位虚拟字节，两条DMA链共同完成一帧全双工读取。
     */
    spi_dma_enable(BSP_ADS1278_CONFIG_SPI, SPI_DMA_RECEIVE);
    spi_dma_enable(BSP_ADS1278_CONFIG_SPI, SPI_DMA_TRANSMIT);

    nvic_irq_enable(BSP_ADS1278_CONFIG_DMA_RX_IRQn,
                    BSP_ADS1278_CONFIG_DMA_IRQ_PRIORITY,
                    0U);
}

/*!
    \brief      为下一次16通道传输预装TX/RX DMA参数
    \details    RX DMA先准备接收缓冲并使能，TX DMA预装48个零字节的地址
                和计数。DRDY到来后先开放TX DMA把首字节装入SPI发送FIFO，
                再置MSTART连续完成384位菊花链读取。
*/
static void bsp_ads1278_dma_arm(uint8_t buffer_index)
{
    s_ads1278_dma_armed = 0U;

    dma_channel_disable(BSP_ADS1278_CONFIG_DMA, BSP_ADS1278_CONFIG_DMA_TX_CHANNEL);
    dma_channel_disable(BSP_ADS1278_CONFIG_DMA, BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);

    dma_flag_clear(BSP_ADS1278_CONFIG_DMA,
                   BSP_ADS1278_CONFIG_DMA_TX_CHANNEL,
                   DMA_FLAG_FEE | DMA_FLAG_SDE | DMA_FLAG_TAE |
                   DMA_FLAG_HTF | DMA_FLAG_FTF);
    dma_flag_clear(BSP_ADS1278_CONFIG_DMA,
                   BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                   DMA_FLAG_FEE | DMA_FLAG_SDE | DMA_FLAG_TAE |
                   DMA_FLAG_HTF | DMA_FLAG_FTF);

    /* 某些异常/重装路径可能改变通道中断位，每次装载都显式恢复FTF中断。 */
    dma_interrupt_enable(BSP_ADS1278_CONFIG_DMA,
                         BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                         DMA_INT_FTF);
    NVIC_ClearPendingIRQ(BSP_ADS1278_CONFIG_DMA_RX_IRQn);

    s_ads1278_dma_write_index = buffer_index & 1U;
    dma_memory_address_config(BSP_ADS1278_CONFIG_DMA,
                              BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                              DMA_MEMORY_0,
                              (uint32_t)s_ads1278_dma_rx[s_ads1278_dma_write_index]);
    dma_transfer_number_config(BSP_ADS1278_CONFIG_DMA,
                               BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                               BSP_ADS1278_SPI_TRANSFER_COUNT);
    dma_memory_address_config(BSP_ADS1278_CONFIG_DMA,
                              BSP_ADS1278_CONFIG_DMA_TX_CHANNEL,
                              DMA_MEMORY_0,
                              (uint32_t)s_ads1278_dma_tx);
    /* TX DMA负责全部48个虚拟字节，禁止DRDY中断再临时写入首字。 */
    dma_transfer_number_config(BSP_ADS1278_CONFIG_DMA,
                               BSP_ADS1278_CONFIG_DMA_TX_CHANNEL,
                               BSP_ADS1278_SPI_TRANSFER_COUNT);

    /* RX目标Cache行在DMA写入期间不得保留CPU侧旧副本。 */
    SCB_InvalidateDCache_by_Addr(
        s_ads1278_dma_rx[s_ads1278_dma_write_index],
        BSP_ADS1278_DMA_BUFFER_BYTES);
    __DSB();

    /*
     * Note 7: 每一笔完整DMA事务都从干净的ET/TC状态开始。该清除不能只
     * 放在旧DRDY清理函数中，因为DMA异常恢复路径也可能留下结束标志。
     * 同时逐字排空上一会话遗留在RX FIFO中的字（中止的会话可能遗留），
     * 否则新会话的RX DMA会先取到旧字导致整帧错位。排空采用直接读
     * RDATA的方式（手册：读取RxFIFO后通信恢复）；不用SPIEN开关清FIFO
     * （实板确认SPIEN开关后新会话完全不产生SCLK）。
     */
    spi_master_transfer_start(BSP_ADS1278_CONFIG_SPI, SPI_TRANS_IDLE);
    spi_i2s_flag_clear(BSP_ADS1278_CONFIG_SPI, SPI_STATC_ETC);
    /* 清除上一会话可能遗留的接收溢出错误标志。 */
    spi_i2s_flag_clear(BSP_ADS1278_CONFIG_SPI, SPI_STATC_RXORERRC);
    __DSB();
    while(0U != (SPI_STAT(BSP_ADS1278_CONFIG_SPI) & SPI_STAT_RWNE)) {
        /*
         * Note 8: SPI已启用BYTEN，必须用8位总线访问逐字节弹出RX FIFO。
         * SPI_RDATA宏是REG32；此前直接读取会以32位访问一次弹出最多4个
         * 字节，异常中止后若FIFO只剩1~3字节，下一会话可能在帧首混入
         * 一个旧的24位包，表现为CH01随机且CH02~CH16整体后移一通道。
         */
        (void)(*((volatile uint8_t *)&SPI_RDATA(BSP_ADS1278_CONFIG_SPI)));
    }
    spi_current_data_num_config(BSP_ADS1278_CONFIG_SPI,
                                BSP_ADS1278_SPI_TRANSFER_COUNT);

    /*
     * Note 5: RX DMA必须在DRDY到来前使能；TX DMA只完成地址和48字节计数
     * 预装，暂不使能。TX DMA将在DRDY ISR内紧邻MSTART之前开放，使TP
     * 请求先把首字节装入TX FIFO，再由MSTART启动时钟。禁止先MSTART后
     * 供数，否则SPI可能在发送FIFO为空的窗口启动一个无效包，导致RX帧
     * 首增加24位残留数据，最终造成通道整体后移。
     */
    dma_channel_enable(BSP_ADS1278_CONFIG_DMA, BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);

    /* 确保RX通道和TX/RX计数准备完成后才允许DRDY启动事务。 */
    __DSB();
    s_ads1278_dma_busy = 0U;
    s_ads1278_dma_armed = 1U;
}

/*!
    \brief      直接启动已经预装完成的48字节SPI读取事务
    \details    仅由真实DRDY下降沿ISR调用。调用前RX DMA、TX DMA参数和
                SPI计数必须已经由bsp_ads1278_dma_arm()装载完成。
*/
static void bsp_ads1278_start_armed_transfer(void)
{
    uint32_t setup_loop;

    if((0U == s_ads1278_initialized) ||
       (0U == s_ads1278_dma_armed) ||
       (0U != s_ads1278_dma_busy)) {
        return;
    }

    s_ads1278_dma_busy = 1U;
    s_ads1278_dma_armed = 0U;

    /* 满足DRDY有效到首个SCLK之间的最小建立时间，循环长度固定且很短。 */
    for(setup_loop = 0U;
        setup_loop < BSP_ADS1278_CONFIG_DRDY_SETUP_LOOPS;
        setup_loop++) {
        __NOP();
    }

    /*
     * Note 6: DRDY中断先使能已经完整配置的TX DMA，再置MSTART；不轮询
     * TP、不访问TDATA、不重新配置DMA地址和计数。该顺序与GD32H7官方
     * 全双工DMA示例一致：DMA预先填充TX FIFO，MSTART只负责开始移位。
     * 27MHz下384个SCLK约14.22us，52.734kSPS转换周期约18.96us，仅有
     * 约4.74us启动裕量；把所有可变操作移到预装阶段后，首个SCLK延迟只
     * 剩固定中断响应和上述建立时间，避免读取跨越下一次DRDY。
     */
    dma_channel_enable(BSP_ADS1278_CONFIG_DMA,
                       BSP_ADS1278_CONFIG_DMA_TX_CHANNEL);
    /* 确保TX DMA使能写入总线后，MSTART才允许SPI开始产生首个SCLK。 */
    __DSB();
    spi_master_transfer_start(BSP_ADS1278_CONFIG_SPI, SPI_TRANS_START);
    __DSB();
    s_ads1278_dma_start_count++;
}

/*!
    \brief      丢弃旧帧后重新预装DMA，并等待下一次真实DRDY下降沿
    \details    当应用请求采样时DRDY已经为低，当前帧起始时刻未知，只能先
                完整移出并丢弃。丢弃事务的第一个SCLK会释放DRDY为高；本函数
                在DMA完成中断内立即重新预装同一缓冲，使下一次DRDY下降沿可
                启动一笔相位确定的有效帧。若预装期间下一下降沿已经发生且
                EXTI没有留下挂起位，则继续移出并丢弃当前旧帧，绝不在正常
                抽取路径中发送SYNC重启ADS1278数字滤波器。
    \param[in]  buffer_index 丢弃事务使用的DMA缓冲索引
*/
static void bsp_ads1278_rearm_after_discard(uint8_t buffer_index)
{
    /* 重装期间先屏蔽DRDY中断；EXTI边沿标志仍用于记录这段窗口内的下降沿。 */
    exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);

    s_ads1278_dma_busy = 0U;
    s_ads1278_dma_discard_frame = 0U;
    s_ads1278_dma_frame_invalid = 0U;
    bsp_ads1278_dma_arm(buffer_index);

    /*
     * Note 7: 必须先完成DMA预装，再开放DRDY下降沿。不能在此处再次清除
     * EXTI标志，否则会丢掉预装窗口内已经到达的真实转换边沿。
     */
    if((RESET == gpio_input_bit_get(BSP_ADS1278_CONFIG_DRDY_PORT,
                                    BSP_ADS1278_CONFIG_DRDY_PIN)) &&
       (RESET == exti_interrupt_flag_get(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE))) {
        /* 下降沿早于预装且没有挂起证据：本帧仍属于旧帧，只移出、不发布。 */
        s_ads1278_dma_discard_frame = 1U;
        bsp_ads1278_start_armed_transfer();
    }

    /*
     * 状态判断和可能的直接启动完成后才开放高优先级DRDY中断，避免ISR在
     * armed/busy/discard三个标志更新之间抢占，误把有效新帧标成丢弃帧。
     */
    exti_interrupt_enable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    __DSB();
}

/*!
    \brief      将当前DMA事务标记为跨DRDY边界的无效帧
    \details    该函数只记录同一事务的第一次帧内DRDY，并保存当时的DMA
                剩余计数。连续达到门限后锁存吞吐不匹配，清除已发布但尚未
                取走的旧帧，防止应用继续使用通道错位数据。
    \param[in]  rx_remaining DRDY下降沿时RX DMA剩余字节数
    \param[in]  tx_remaining DRDY下降沿时TX DMA剩余字节数
*/
static void bsp_ads1278_mark_frame_invalid(uint32_t rx_remaining,
                                           uint32_t tx_remaining)
{
    if(0U != s_ads1278_dma_frame_invalid) {
        return;
    }

    s_ads1278_dma_frame_invalid = 1U;
    s_ads1278_overrun_rx_remaining = rx_remaining;
    s_ads1278_overrun_tx_remaining = tx_remaining;
    s_ads1278_overrun_spi_status = SPI_STAT(BSP_ADS1278_CONFIG_SPI);
    s_ads1278_dma_overrun++;
    s_ads1278_consecutive_overrun_count++;

    /*
     * Note 8: 连续帧内DRDY说明“转换周期 < 384位串行读取时间”。该条件
     * 无法通过DMA重试修复；锁存后只保留诊断，不再把任何帧交付应用。
     */
    if(s_ads1278_consecutive_overrun_count >=
       BSP_ADS1278_CONFIG_TIMING_MISMATCH_LIMIT) {
        s_ads1278_timing_mismatch_latched = 1U;
        s_ads1278_dma_has_frame = 0U;
    }
}

/*!
    \brief      吞吐时序不匹配锁存后停止ADS1278采集硬件
    \details    连续帧内DRDY达到门限后，继续追赶转换边沿只会制造更多无效
                DMA事务，并占用高优先级中断。该函数关闭DRDY EXTI、停止
                SPI及双DMA，同时清除所有可发布状态；恢复采集必须重新调用
                bsp_ads1278_init()，确保硬件MODE/CLKDIV已核对后再开始。
*/
static void bsp_ads1278_stop_on_timing_mismatch(void)
{
    exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    dma_channel_disable(BSP_ADS1278_CONFIG_DMA,
                        BSP_ADS1278_CONFIG_DMA_TX_CHANNEL);
    dma_channel_disable(BSP_ADS1278_CONFIG_DMA,
                        BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
    spi_master_transfer_start(BSP_ADS1278_CONFIG_SPI, SPI_TRANS_IDLE);
    s_ads1278_dma_busy = 0U;
    s_ads1278_dma_armed = 0U;
    s_ads1278_dma_discard_frame = 0U;
    s_ads1278_dma_frame_invalid = 0U;
    s_ads1278_dma_has_frame = 0U;
    s_ads1278_resync_pending = 0U;
    __DSB();
}

/*!
    \brief      标记需要在任务上下文重建ADS1278转换相位
    \details    仅供DMA硬错误或DRDY长时间静默等无法依靠下一真实边沿恢复的
                故障使用。中断上下文只停止当前SPI/DMA并置位请求，不执行
                SYNC延时、不重新启动DMA，避免故障时形成高优先级追帧风暴。
*/
static void bsp_ads1278_schedule_resync(void)
{
    exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    dma_channel_disable(BSP_ADS1278_CONFIG_DMA, BSP_ADS1278_CONFIG_DMA_TX_CHANNEL);
    dma_channel_disable(BSP_ADS1278_CONFIG_DMA, BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
    spi_master_transfer_start(BSP_ADS1278_CONFIG_SPI, SPI_TRANS_IDLE);
    s_ads1278_dma_busy = 0U;
    s_ads1278_dma_armed = 0U;
    s_ads1278_dma_discard_frame = 0U;
    s_ads1278_dma_frame_invalid = 0U;
    s_ads1278_resync_pending = 1U;
}

/*!
    \brief      在任务上下文发送SYNC并重新预装下一帧
    \retval     1U 已完成一次同步重建
    \retval     0U 当前没有同步请求或驱动正忙
*/
static uint8_t bsp_ads1278_resync_and_arm(void)
{
    uint32_t primask;
    uint8_t buffer_index;

    primask = __get_PRIMASK();
    __disable_irq();
    if((0U == s_ads1278_initialized) ||
       (0U == s_ads1278_resync_pending) ||
       (0U != s_ads1278_dma_busy)) {
        if(0U == primask) {
            __enable_irq();
        }
        return 0U;
    }

    buffer_index = s_ads1278_dma_write_index;
    s_ads1278_resync_pending = 0U;
    exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    if(0U == primask) {
        __enable_irq();
    }

    /*
     * Note 7: SYNC只在任务上下文执行。SYNC低脉冲重启两片数字滤波器，
     * 使下一次DRDY成为可确定的新转换边沿，而不是继续读取相位未知的旧帧。
     */
    bsp_ads1278_sync();

    primask = __get_PRIMASK();
    __disable_irq();
    bsp_ads1278_dma_arm(buffer_index);
    s_ads1278_dma_discard_frame = 0U;
    s_ads1278_dma_frame_invalid = 0U;
    s_ads1278_resync_pending = 0U;
    exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    exti_interrupt_enable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    s_ads1278_resync_count++;
    if(0U == primask) {
        __enable_irq();
    }
    return 1U;
}

/*!
    \brief      配置PE15为DRDY#下降沿外部中断
*/
static void bsp_ads1278_exti_init(void)
{
    rcu_periph_clock_enable(RCU_SYSCFG);
    syscfg_exti_line_config(BSP_ADS1278_CONFIG_DRDY_EXTI_PORT,
                            BSP_ADS1278_CONFIG_DRDY_EXTI_PIN);
    exti_init(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE,
              EXTI_INTERRUPT,
              EXTI_TRIG_FALLING);
    exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    /* 初始化阶段只建立映射，应用明确请求首帧之前保持EXTI屏蔽。 */
    exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    exti_software_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    nvic_irq_enable(BSP_ADS1278_CONFIG_DRDY_EXTI_IRQn,
                    BSP_ADS1278_CONFIG_DRDY_IRQ_PRIORITY,
                    0U);
}

/*!
    \brief      初始化ADS1278板级驱动
    \details    清空软件状态后依次初始化时钟、GPIO和SPI，最后发送一次
                SYNC#脉冲同步两片ADC。只有全部完成才设置初始化标志。
*/
bsp_ads1278_status_t bsp_ads1278_init(void)
{
    bsp_ads1278_status_t status;

    /* 每次初始化都从确定的软件状态开始。 */
    s_ads1278_initialized = 0U;
    s_ads1278_sequence = 0U;
    s_ads1278_delivered_sequence = 0U;
    s_ads1278_dma_busy = 0U;
    s_ads1278_dma_armed = 0U;
    s_ads1278_dma_write_index = 0U;
    s_ads1278_dma_complete_index = 0U;
    s_ads1278_dma_has_frame = 0U;
    s_ads1278_dma_discard_frame = 0U;
    s_ads1278_dma_frame_invalid = 0U;
    s_ads1278_resync_pending = 0U;
    s_ads1278_dma_overrun = 0U;
    s_ads1278_dma_error = 0U;
    s_ads1278_overrun_rx_remaining = 0U;
    s_ads1278_overrun_tx_remaining = 0U;
    s_ads1278_overrun_spi_status = 0U;
    s_ads1278_invalid_frame_drop_count = 0U;
    s_ads1278_consecutive_overrun_count = 0U;
    s_ads1278_timing_mismatch_latched = 0U;
    s_ads1278_frame_reject_count = 0U;
    s_ads1278_all_zero_reject_count = 0U;
    s_ads1278_armed_silent_since_ms = 0U;
    s_ads1278_armed_silent_timing = 0U;
    s_ads1278_silence_recover_count = 0U;
    s_ads1278_resync_count = 0U;
    s_ads1278_diag.phase = BSP_ADS1278_DIAG_PHASE_NONE;
    s_ads1278_diag.byte_index = 0U;
    s_ads1278_diag.spi_status = 0U;

    status = bsp_ads1278_clock_init();
    if(BSP_ADS1278_OK != status) {
        return status;
    }

    /* GPIO必须先于SPI使能配置，确保复用信号电气状态正确。 */
    bsp_ads1278_gpio_init();
    bsp_ads1278_spi_init();
    bsp_ads1278_dma_init();

    /* sync()会检查此标志，所以先置位再发送同步脉冲。 */
    s_ads1278_initialized = 1U;
    bsp_ads1278_sync();

    /* 只配置EXTI映射；首帧由应用延时后显式请求，便于定位启动阶段故障。 */
    bsp_ads1278_exti_init();
    return BSP_ADS1278_OK;
}

/*!
    \brief      产生一次低有效SYNC#同步脉冲
    \details    volatile循环和__NOP()保证延时不会被编译器优化删除。
*/
void bsp_ads1278_sync(void)
{
    volatile uint32_t delay_loop;

    if(0U == s_ads1278_initialized) {
        return;
    }

    /* 两片ADS1278共用SYNC#，因此一次脉冲可同时重启数字滤波器。 */
    gpio_bit_reset(BSP_ADS1278_CONFIG_SYNC_PORT, BSP_ADS1278_CONFIG_SYNC_PIN);
    for(delay_loop = 0U; delay_loop < BSP_ADS1278_CONFIG_SYNC_DELAY_LOOPS; delay_loop++) {
        __NOP();
    }
    gpio_bit_set(BSP_ADS1278_CONFIG_SYNC_PORT, BSP_ADS1278_CONFIG_SYNC_PIN);
}

/*!
    \brief      返回低有效DRDY#的数据就绪状态
*/
uint8_t bsp_ads1278_data_ready(void)
{
    if(0U == s_ads1278_initialized) {
        return 0U;
    }

    return (RESET == gpio_input_bit_get(BSP_ADS1278_CONFIG_DRDY_PORT,
                                        BSP_ADS1278_CONFIG_DRDY_PIN)) ? 1U : 0U;
}

/*!
    \brief      在任务侧处理故障同步重建和遗漏的DRDY边沿
    \details    只有DMA硬错误或DRDY长时间静默才发送SYNC并重新预装DMA。
                若发生旧帧读取或真实跨帧，则完成并丢弃当前事务，重新预装
                DMA后等待下一次真实下降沿，不重启ADS1278数字滤波器。
    \param[in]  now_ms 当前单调递增系统时间，固定单位为毫秒，允许回绕
*/
uint8_t bsp_ads1278_service(uint32_t now_ms)
{
    uint32_t primask;

    if(0U != s_ads1278_resync_pending) {
        s_ads1278_armed_silent_timing = 0U;
        return bsp_ads1278_resync_and_arm();
    }

    primask = __get_PRIMASK();
    __disable_irq();
    if((0U != s_ads1278_initialized) &&
       (0U != s_ads1278_dma_armed) &&
       (0U == s_ads1278_dma_busy) &&
       (RESET == gpio_input_bit_get(BSP_ADS1278_CONFIG_DRDY_PORT,
                                    BSP_ADS1278_CONFIG_DRDY_PIN)) &&
       (RESET == exti_interrupt_flag_get(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE))) {
        /*
         * Note 8: 低电平且无EXTI挂起说明当前帧的下降沿已经错过。完整移出
         * 该旧帧并标记丢弃，使DRDY恢复为高；DMA完成后立即等待下一真实
         * 下降沿。正常抽取不发送SYNC，避免周期性重启数字滤波器。
         */
        s_ads1278_dma_discard_frame = 1U;
        bsp_ads1278_start_armed_transfer();
    }
    if(0U == primask) {
        __enable_irq();
    }

    /*
     * Note 9: DRDY持续为高时按真实毫秒计时。此前按service()调用次数
     * 计数，实际任务会在一个系统毫秒内调用多次，导致约0.8ms就发送一次
     * SYNC；两片ADS1278数字滤波器被持续重启，DRDY无法完成一次转换，
     * 最终表现为armed=1、RX/TX均为48且SCLK永不启动。
     *
     * 当前只有连续静默达到明确超时后才走统一同步重建路径。无符号减法
     * 可自然处理32位毫秒时间回绕；SYNC完成后重新开始一段完整等待窗口。
     */
    if((0U != s_ads1278_initialized) &&
       (0U != s_ads1278_dma_armed) &&
       (0U == s_ads1278_dma_busy) &&
       (SET == gpio_input_bit_get(BSP_ADS1278_CONFIG_DRDY_PORT,
                                  BSP_ADS1278_CONFIG_DRDY_PIN))) {
        if(0U == s_ads1278_armed_silent_timing) {
            s_ads1278_armed_silent_since_ms = now_ms;
            s_ads1278_armed_silent_timing = 1U;
        } else if((uint32_t)(now_ms - s_ads1278_armed_silent_since_ms) >=
                  BSP_ADS1278_CONFIG_SILENCE_RECOVER_MS) {
            s_ads1278_armed_silent_timing = 0U;
            s_ads1278_silence_recover_count++;
            primask = __get_PRIMASK();
            __disable_irq();
            bsp_ads1278_schedule_resync();
            if(0U == primask) {
                __enable_irq();
            }
            return bsp_ads1278_resync_and_arm();
        }
    } else {
        s_ads1278_armed_silent_timing = 0U;
    }
    return 0U;
}

/*!
    \brief      DRDY#下降沿中断服务入口
    \details    RX DMA、TX DMA参数和SPI计数已经准备完成；此处清除EXTI、
                锁定忙状态，先开放TX DMA预填首字节，再启动SPI主传输。
                48个虚拟发送字节随后由TX DMA按TP请求自动补充。
*/
void bsp_ads1278_drdy_irq_handler(void)
{
    uint8_t completed_index;
    uint8_t has_error;
    uint8_t publish_frame;
    uint8_t was_invalid_frame;
    uint8_t next_index;
    uint32_t rx_remaining;
    uint32_t tx_remaining;

    if(RESET == exti_interrupt_flag_get(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE)) {
        return;
    }
    exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);

    if(0U != s_ads1278_dma_busy) {
        rx_remaining = dma_transfer_number_get(
            BSP_ADS1278_CONFIG_DMA,
            BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
        tx_remaining = dma_transfer_number_get(
            BSP_ADS1278_CONFIG_DMA,
            BSP_ADS1278_CONFIG_DMA_TX_CHANNEL);

        /*
         * Note 1: RX=0表示16通道共48字节已经全部搬完，也就是384个SCLK
         * 已经结束。此时busy仍为1只说明DMA完成中断尚未获得CPU，并不代表
         * 新DRDY落在上一帧内部。必须先正常发布上一完整帧，再把当前DRDY
         * 作为下一帧的精确起点；否则会把正常的中断先后竞态误锁存为时序
         * 不匹配，最终关闭SCLK并造成采集永久停止。
         */
        if(0U == rx_remaining) {
            has_error = 0U;
            if((RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                                      BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                                      DMA_FLAG_FEE)) ||
               (RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                                      BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                                      DMA_FLAG_SDE)) ||
               (RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                                      BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                                      DMA_FLAG_TAE))) {
                has_error = 1U;
            }

            completed_index = s_ads1278_dma_write_index;
            dma_interrupt_flag_clear(BSP_ADS1278_CONFIG_DMA,
                                     BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                                     DMA_INT_FLAG_FTF);
            NVIC_ClearPendingIRQ(BSP_ADS1278_CONFIG_DMA_RX_IRQn);
            spi_master_transfer_start(BSP_ADS1278_CONFIG_SPI, SPI_TRANS_IDLE);
            was_invalid_frame = s_ads1278_dma_frame_invalid;
            publish_frame = ((0U == has_error) &&
                             (0U == s_ads1278_dma_discard_frame) &&
                             (0U == s_ads1278_dma_frame_invalid) &&
                             (0U == s_ads1278_timing_mismatch_latched)) ? 1U : 0U;

            if(0U != publish_frame) {
                s_ads1278_dma_complete_index = completed_index;
                s_ads1278_sequence++;
                s_ads1278_dma_has_frame = 1U;
                s_ads1278_diag.phase = BSP_ADS1278_DIAG_PHASE_NONE;
                s_ads1278_diag.byte_index = BSP_ADS1278_FRAME_BYTES;
                s_ads1278_diag.spi_status = SPI_STAT(BSP_ADS1278_CONFIG_SPI);
                s_ads1278_consecutive_overrun_count = 0U;
            } else if(0U != has_error) {
                s_ads1278_dma_error++;
            }
            if((0U == has_error) && (0U != was_invalid_frame)) {
                s_ads1278_invalid_frame_drop_count++;
            }
            s_ads1278_dma_busy = 0U;

            if(0U != s_ads1278_timing_mismatch_latched) {
                bsp_ads1278_stop_on_timing_mismatch();
                return;
            }
            if(0U != has_error) {
                bsp_ads1278_schedule_resync();
                return;
            }

            /* 有效帧切换到另一缓冲；丢弃帧可安全复用当前缓冲。 */
            next_index = (0U != publish_frame) ?
                         (completed_index ^ 1U) : completed_index;
            s_ads1278_dma_discard_frame = 0U;
            s_ads1278_dma_frame_invalid = 0U;
            bsp_ads1278_dma_arm(next_index);
            bsp_ads1278_start_armed_transfer();
            return;
        }

        /*
         * Note 2: DMA忙期间再次出现DRDY且RX仍有剩余，才说明384位读取
         * 确实跨越了下一帧边界。先保存现场并标记本帧无效。
         * 只累计一次并关闭EXTI，禁止第二次启动MSTART覆盖正在接收的缓冲。
         */
        bsp_ads1278_mark_frame_invalid(rx_remaining, tx_remaining);
        if(0U != s_ads1278_timing_mismatch_latched) {
            s_ads1278_invalid_frame_drop_count++;
            bsp_ads1278_stop_on_timing_mismatch();
            return;
        }
        exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
        return;
    }

    if((0U == s_ads1278_initialized) || (0U == s_ads1278_dma_armed)) {
        /* 未装载DMA时出现的边沿不属于跨帧，直接忽略。 */
        exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
        return;
    }

    /* 真实下降沿只负责调用统一启动函数；完整传输期间继续监测下一DRDY。 */
    bsp_ads1278_start_armed_transfer();
}

/*!
    \brief      SPI1 RX DMA完成/错误中断服务入口
    \details    完整48字节接收完成后发布当前乒乓缓冲，并立即预装另一缓冲。
                中断内不做电压换算、不打印日志，也不调用FreeRTOS接口。
*/
void bsp_ads1278_dma_rx_irq_handler(void)
{
    uint8_t completed_index;
    uint8_t has_error = 0U;
    uint8_t next_drdy_pending = 0U;
    uint8_t next_index;
    uint8_t publish_frame;
    uint8_t was_invalid_frame;
    uint32_t rx_remaining;

    /* 错误中断未使能；这里读取原始标志，用于处理与FTF同时出现的异常。 */
    if((RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                              BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                              DMA_FLAG_FEE)) ||
       (RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                              BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                              DMA_FLAG_SDE)) ||
       (RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                              BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                              DMA_FLAG_TAE))) {
        has_error = 1U;
    }

    if(RESET != dma_interrupt_flag_get(BSP_ADS1278_CONFIG_DMA,
                                       BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                                       DMA_INT_FLAG_FTF)) {
        /*
         * Note 3: DMA完成与下一次DRDY可能同时挂起。进入完成路径后先屏蔽
         * DRDY，再同时检查EXTI和RX剩余计数：RX=0说明384个时钟已经结束，
         * 该挂起边沿属于下一完整帧，只需在发布上一帧后立即启动下一帧；
         * 只有RX仍大于0时，才是上一读取真正跨越了转换边界。
         */
        exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
        if(RESET != exti_interrupt_flag_get(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE)) {
            rx_remaining = dma_transfer_number_get(
                BSP_ADS1278_CONFIG_DMA,
                BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
            if(0U == rx_remaining) {
                next_drdy_pending = 1U;
            } else {
                bsp_ads1278_mark_frame_invalid(
                    rx_remaining,
                    dma_transfer_number_get(BSP_ADS1278_CONFIG_DMA,
                                            BSP_ADS1278_CONFIG_DMA_TX_CHANNEL));
            }
        }
        exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
        dma_interrupt_flag_clear(BSP_ADS1278_CONFIG_DMA,
                                 BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                                 DMA_INT_FLAG_FTF);

        spi_master_transfer_start(BSP_ADS1278_CONFIG_SPI, SPI_TRANS_IDLE);
        completed_index = s_ads1278_dma_write_index;
        was_invalid_frame = s_ads1278_dma_frame_invalid;
        publish_frame = ((0U == has_error) &&
                         (0U == s_ads1278_dma_discard_frame) &&
                         (0U == s_ads1278_dma_frame_invalid) &&
                         (0U == s_ads1278_timing_mismatch_latched)) ? 1U : 0U;

        /* 中断只发布缓冲；D-Cache失效操作延后到任务复制数据时执行。 */
        if(0U != publish_frame) {
            s_ads1278_dma_complete_index = completed_index;
            s_ads1278_sequence++;
            s_ads1278_dma_has_frame = 1U;
            s_ads1278_diag.phase = BSP_ADS1278_DIAG_PHASE_NONE;
            s_ads1278_diag.byte_index = BSP_ADS1278_FRAME_BYTES;
            s_ads1278_diag.spi_status = SPI_STAT(BSP_ADS1278_CONFIG_SPI);
            s_ads1278_consecutive_overrun_count = 0U;
        } else if(0U != has_error) {
            s_ads1278_dma_error++;
        }
        if((0U == has_error) && (0U != was_invalid_frame)) {
            s_ads1278_invalid_frame_drop_count++;
        }

        /*
         * Note 4: 有效帧由应用取走后再请求。启动时主动读取到的旧帧可以
         * 直接丢弃；但384位读取尚未结束就出现新的DRDY下降沿属于异常帧，
         * 必须等待本次48字节DMA完整结束后整帧丢弃，绝不能发布给应用。
         * 两类丢弃均重新预装DMA并等待下一真实DRDY，不发送SYNC重启数字
         * 滤波器；只有DMA硬错误才进入任务侧SYNC重建路径。
         */
        s_ads1278_dma_busy = 0U;
        if(0U != s_ads1278_timing_mismatch_latched) {
            bsp_ads1278_stop_on_timing_mismatch();
            return;
        }

        /*
         * DMA完成中断落后于下一DRDY时，不丢失该边沿：先预装空闲缓冲，
         * 再重新开放EXTI并直接启动当前新帧。EXTI挂起位已在上方清除，
         * 因此不会对同一DRDY重复启动两次。
         */
        if((0U != next_drdy_pending) && (0U == has_error)) {
            next_index = (0U != publish_frame) ?
                         (completed_index ^ 1U) : completed_index;
            s_ads1278_dma_discard_frame = 0U;
            s_ads1278_dma_frame_invalid = 0U;
            bsp_ads1278_dma_arm(next_index);
            exti_interrupt_enable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
            __DSB();
            bsp_ads1278_start_armed_transfer();
            return;
        }
        if(0U == publish_frame) {
            if((0U == has_error) &&
               ((0U != s_ads1278_dma_discard_frame) ||
                 (0U != s_ads1278_dma_frame_invalid) ||
                 (0U != s_ads1278_timing_mismatch_latched))) {
                bsp_ads1278_rearm_after_discard(completed_index);
            } else {
                bsp_ads1278_schedule_resync();
            }
        }
        return;
    }

    /* 异常中断没有完整帧可发布，结束SPI并重新准备当前缓冲等待下一次DRDY。 */
    if(0U != has_error) {
        s_ads1278_dma_error++;
        exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
        exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
        spi_master_transfer_start(BSP_ADS1278_CONFIG_SPI, SPI_TRANS_IDLE);
        s_ads1278_dma_busy = 0U;
        bsp_ads1278_schedule_resync();
    }
}

/*!
    \brief      为下一次DRDY下降沿预装一帧DMA请求
*/
uint8_t bsp_ads1278_request_frame(void)
{
    uint32_t primask;
    uint8_t next_index;

    if((0U == s_ads1278_initialized) ||
       (0U != s_ads1278_timing_mismatch_latched)) {
        return 0U;
    }

    primask = __get_PRIMASK();
    __disable_irq();
    if((0U != s_ads1278_dma_busy) || (0U != s_ads1278_dma_armed)) {
        if(0U == primask) {
            __enable_irq();
        }
        return 0U;
    }

    exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);

    next_index = (0U != s_ads1278_dma_has_frame) ?
                 (s_ads1278_dma_complete_index ^ 1U) : 0U;
    bsp_ads1278_dma_arm(next_index);
    s_ads1278_dma_frame_invalid = 0U;

    /*
     * Note 9: 先预装TX/RX DMA，再清EXTI并使能下降沿。若随后读到DRDY低：
     * - EXTI已有挂起：下降沿发生在本临界区窗口内，退出后由ISR正常启动；
     * - EXTI无挂起：低电平早已存在，完整移出当前旧帧但不发布；DMA完成
     *   后重新预装并等待下一次真实DRDY下降沿。
     * 这样既不漏新边沿，也不会周期性SYNC重启两片ADC数字滤波器。
     */
    exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    exti_interrupt_enable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    __DSB();
    s_ads1278_dma_discard_frame = 0U;
    if((RESET == gpio_input_bit_get(BSP_ADS1278_CONFIG_DRDY_PORT,
                                    BSP_ADS1278_CONFIG_DRDY_PIN)) &&
       (RESET == exti_interrupt_flag_get(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE))) {
        s_ads1278_dma_discard_frame = 1U;
        bsp_ads1278_start_armed_transfer();
    }
    if(0U == primask) {
        __enable_irq();
    }
    return 1U;
}

/*!
    \brief      获取最近完成的DMA采样帧
*/
bsp_ads1278_status_t bsp_ads1278_get_latest_frame(bsp_ads1278_frame_t *frame)
{
    uint32_t raw[BSP_ADS1278_CHANNEL_COUNT];
    uint32_t byte_offset;
    uint32_t primask;
    uint32_t channel;
    uint32_t sequence;
    uint8_t buffer_index;
    uint8_t dma_error_flags = 0U;
    uint8_t next_drdy_pending = 0U;
    uint8_t next_index;
    uint8_t publish_frame = 0U;
    uint8_t was_discard_frame = 0U;
    uint8_t was_invalid_frame = 0U;

    if(NULL == frame) {
        return BSP_ADS1278_ERROR_ARGUMENT;
    }
    if(0U == s_ads1278_initialized) {
        return BSP_ADS1278_ERROR_NOT_INITIALIZED;
    }

    /*
     * 完成中断是正常发布路径；此处提供任务侧兜底。实板已观察到第二帧
     * RX计数归零且无DMA错误，但FTF中断未清busy。计数归零说明48个
     * 8bit字节已经全部搬运，可在临界区内安全发布该完整缓冲。
     * TX/RX均由DMA搬运；RX计数归零是接收帧完整的最终依据，TX剩余值
     * 作为诊断信息保留，不在完成中断短窗口中额外阻塞等待。
     */
    primask = __get_PRIMASK();
    __disable_irq();
    if((0U != s_ads1278_dma_busy) &&
       (0U == dma_transfer_number_get(BSP_ADS1278_CONFIG_DMA,
                                       BSP_ADS1278_CONFIG_DMA_RX_CHANNEL))) {
        if(RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                                 BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                                 DMA_FLAG_FEE)) {
            dma_error_flags |= 1U;
        }
        if(RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                                 BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                                 DMA_FLAG_SDE)) {
            dma_error_flags |= 2U;
        }
        if(RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                                 BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                                 DMA_FLAG_TAE)) {
            dma_error_flags |= 4U;
        }

        /*
         * Note 5: 任务兜底与DMA ISR使用同一边界规则。进入本分支已经确认
         * RX剩余为0，即384个SCLK和48字节搬运均已完成。此时若EXTI挂起，
         * 它属于下一帧的DRDY，而不是上一帧内部的越界证据；记录该边沿，
         * 发布上一帧后立即启动下一笔，不能误设frame_invalid。
         */
        exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
        if(RESET != exti_interrupt_flag_get(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE)) {
            next_drdy_pending = 1U;
        }
        was_discard_frame = s_ads1278_dma_discard_frame;
        was_invalid_frame = s_ads1278_dma_frame_invalid;
        exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
        spi_master_transfer_start(BSP_ADS1278_CONFIG_SPI, SPI_TRANS_IDLE);
        dma_flag_clear(BSP_ADS1278_CONFIG_DMA,
                       BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                       DMA_FLAG_FTF);
        publish_frame = ((0U == dma_error_flags) &&
                         (0U == s_ads1278_dma_discard_frame) &&
                         (0U == s_ads1278_dma_frame_invalid) &&
                         (0U == s_ads1278_timing_mismatch_latched)) ? 1U : 0U;
        if(0U != publish_frame) {
            s_ads1278_dma_complete_index = s_ads1278_dma_write_index;
            s_ads1278_sequence++;
            s_ads1278_dma_has_frame = 1U;
            s_ads1278_diag.phase = BSP_ADS1278_DIAG_PHASE_NONE;
            s_ads1278_diag.byte_index = BSP_ADS1278_FRAME_BYTES;
            s_ads1278_diag.spi_status = SPI_STAT(BSP_ADS1278_CONFIG_SPI);
            s_ads1278_consecutive_overrun_count = 0U;
        } else if(0U != dma_error_flags) {
            s_ads1278_dma_error++;
        }
        if((0U == dma_error_flags) && (0U != was_invalid_frame)) {
            s_ads1278_invalid_frame_drop_count++;
        }
        s_ads1278_dma_busy = 0U;
        if(0U != s_ads1278_timing_mismatch_latched) {
            bsp_ads1278_stop_on_timing_mismatch();
        } else if(0U != dma_error_flags) {
            bsp_ads1278_schedule_resync();
        } else if(0U != next_drdy_pending) {
            /* 当前挂起DRDY正是下一帧起点，使用空闲缓冲立即续接采集。 */
            next_index = (0U != publish_frame) ?
                         (s_ads1278_dma_write_index ^ 1U) :
                         s_ads1278_dma_write_index;
            s_ads1278_dma_discard_frame = 0U;
            s_ads1278_dma_frame_invalid = 0U;
            bsp_ads1278_dma_arm(next_index);
            exti_interrupt_enable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
            __DSB();
            bsp_ads1278_start_armed_transfer();
        } else if((0U != was_discard_frame) ||
                  (0U != was_invalid_frame) ||
                  (0U != s_ads1278_timing_mismatch_latched)) {
            /*
             * DMA中断尚未来得及处理时，任务兜底对旧帧和真实跨帧统一采用
             * 无SYNC恢复：重新预装并等待下一真实DRDY下降沿。
             */
            bsp_ads1278_rearm_after_discard(s_ads1278_dma_write_index);
        }
    }
    if(0U == primask) {
        __enable_irq();
    }

    /*
     * Note 6: 吞吐不匹配锁存后，即使任务此前尚未来得及取走一帧，也禁止
     * 继续复制旧的complete缓冲。锁存本身会清has_frame；这里再作一次
     * 显式门禁，防止中断与任务交错时历史发布状态泄漏到业务层。
     */
    if((0U != s_ads1278_timing_mismatch_latched) ||
       (0U == s_ads1278_dma_has_frame)) {
        return BSP_ADS1278_ERROR_NO_DATA;
    }

    /*
     * 只在复制64字节期间屏蔽中断，防止高采样率下DMA ISR再次发布/复用缓冲。
     * 保留调用前PRIMASK状态，避免在本来已关中断的上下文中错误开中断。
     */
    primask = __get_PRIMASK();
    __disable_irq();
    if(0U != s_ads1278_timing_mismatch_latched) {
        s_ads1278_dma_has_frame = 0U;
        if(0U == primask) {
            __enable_irq();
        }
        return BSP_ADS1278_ERROR_NO_DATA;
    }
    buffer_index = s_ads1278_dma_complete_index;
    sequence = s_ads1278_sequence;
    if(sequence == s_ads1278_delivered_sequence) {
        if(0U == primask) {
            __enable_irq();
        }
        return BSP_ADS1278_ERROR_NO_DATA;
    }
    SCB_InvalidateDCache_by_Addr(s_ads1278_dma_rx[buffer_index],
                                BSP_ADS1278_DMA_BUFFER_BYTES);
    __DSB();
    for(channel = 0U; channel < BSP_ADS1278_CHANNEL_COUNT; channel++) {
        byte_offset = channel * BSP_ADS1278_BYTES_PER_CHANNEL;

        raw[channel] =
            ((uint32_t)s_ads1278_dma_rx[buffer_index][byte_offset] << 16U) |
            ((uint32_t)s_ads1278_dma_rx[buffer_index][byte_offset + 1U] << 8U) |
            (uint32_t)s_ads1278_dma_rx[buffer_index][byte_offset + 2U];
    }
    if(0U == primask) {
        __enable_irq();
    }

    for(channel = 0U; channel < BSP_ADS1278_CHANNEL_COUNT; channel++) {
        if(0U != (raw[channel] & 0x00800000UL)) {
            raw[channel] |= 0xFF000000UL;
        }
        frame->channel[channel] = (int32_t)raw[channel];
    }

    /*
     * Note 10: 16个原始24位字全部为0不符合本板当前模拟前端特征。
     * 全零帧不得写入SDRAM或进入指标计算；但数据内容异常不是SPI
     * 时序跨界的硬证据，因此只丢弃本帧并请求下一帧，不发送SYNC
     * 重启两片ADC数字滤波器。
     */
    {
        uint32_t nonzero_channels = 0U;

        for(channel = 0U; channel < BSP_ADS1278_CHANNEL_COUNT; channel++) {
            if(0U != raw[channel]) {
                nonzero_channels++;
            }
        }
        if(0U == nonzero_channels) {
            s_ads1278_all_zero_reject_count++;
            s_ads1278_delivered_sequence = sequence;
            (void)bsp_ads1278_request_frame();
            return BSP_ADS1278_ERROR_NO_DATA;
        }
    }

    /*
     * 整帧合理性过滤：菊花链位错位或跨转换撕裂帧在实板表现为大量通道
     * 同时跳到接近±满量程的规则化大数（实测±2499mV级突发）；物理输入
     * 不可能同时有这么多通道超过约2.34V（触点开路约0.42V、恒流监测约
     * 0.47V）。命中后只丢弃本帧并请求下一帧，不改变采集节奏；计数经
     * 诊断接口暴露，用于评估撕裂发生率并指导根因定位。
     */
    {
        uint32_t large_channels = 0U;

        for(channel = 0U; channel < BSP_ADS1278_CHANNEL_COUNT; channel++) {
            int32_t value = frame->channel[channel];
            uint32_t magnitude = (value < 0) ? (uint32_t)(-value)
                                             : (uint32_t)value;
            if(magnitude > BSP_ADS1278_CONFIG_FRAME_REJECT_CODE) {
                large_channels++;
            }
        }
        if(large_channels >= BSP_ADS1278_CONFIG_FRAME_REJECT_CHANNELS) {
            s_ads1278_frame_reject_count++;
            frame->sequence = sequence;
            s_ads1278_delivered_sequence = sequence;
            (void)bsp_ads1278_request_frame();
            return BSP_ADS1278_ERROR_NO_DATA;
        }
    }

    frame->sequence = sequence;
    s_ads1278_delivered_sequence = sequence;

    /* 取走一帧后才请求下一帧，避免空闲期间产生52.7kHz EXTI和DMA中断。 */
    (void)bsp_ads1278_request_frame();
    return BSP_ADS1278_OK;
}

uint32_t bsp_ads1278_dma_overrun_count(void)
{
    return s_ads1278_dma_overrun;
}

uint32_t bsp_ads1278_dma_error_count(void)
{
    return s_ads1278_dma_error;
}

void bsp_ads1278_get_dma_diag(bsp_ads1278_dma_diag_t *diag)
{
    uint8_t error_flags = 0U;

    if(NULL == diag) {
        return;
    }
    if(RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                             BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                             DMA_FLAG_FEE)) {
        error_flags |= 1U;
    }
    if(RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                             BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                             DMA_FLAG_SDE)) {
        error_flags |= 2U;
    }
    if(RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                             BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                             DMA_FLAG_TAE)) {
        error_flags |= 4U;
    }

    diag->busy = s_ads1278_dma_busy;
    diag->armed = s_ads1278_dma_armed;
    diag->has_frame = s_ads1278_dma_has_frame;
    diag->error_flags = error_flags;
    diag->discard_frame = s_ads1278_dma_discard_frame;
    diag->frame_invalid = s_ads1278_dma_frame_invalid;
    diag->resync_pending = s_ads1278_resync_pending;
    diag->timing_mismatch_latched = s_ads1278_timing_mismatch_latched;
    diag->rx_remaining = dma_transfer_number_get(
        BSP_ADS1278_CONFIG_DMA,
        BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
    diag->tx_remaining = dma_transfer_number_get(
        BSP_ADS1278_CONFIG_DMA,
        BSP_ADS1278_CONFIG_DMA_TX_CHANNEL);
    diag->spi_status = SPI_STAT(BSP_ADS1278_CONFIG_SPI);
    diag->spi_curcnum = SPI_CTL1(BSP_ADS1278_CONFIG_SPI) & 0xFFFFU;
    diag->start_count = s_ads1278_dma_start_count;
    diag->overrun_rx_remaining = s_ads1278_overrun_rx_remaining;
    diag->overrun_tx_remaining = s_ads1278_overrun_tx_remaining;
    diag->overrun_spi_status = s_ads1278_overrun_spi_status;
    diag->invalid_frame_drop_count = s_ads1278_invalid_frame_drop_count;
    diag->consecutive_overrun_count = s_ads1278_consecutive_overrun_count;
    diag->frame_reject_count = s_ads1278_frame_reject_count;
    diag->all_zero_reject_count = s_ads1278_all_zero_reject_count;
    diag->silence_recover_count = s_ads1278_silence_recover_count;
    diag->resync_count = s_ads1278_resync_count;
}

/*!
    \brief      强制恢复卡死的SPI/DMA采集事务
    \details    应用任务检测到busy长时间未结束（正常一帧仅约14.22us）时
                调用。函数停止当前DMA与EXTI，完整重新初始化SPI外设，并
                通过SYNC重建转换相位后等待新的DRDY下降沿。被中断的半帧
                不发布给应用。
*/
void bsp_ads1278_recover_stalled(void)
{
    uint32_t primask;

    if(0U == s_ads1278_initialized) {
        return;
    }

    primask = __get_PRIMASK();
    __disable_irq();
    exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);

    /* 停止可能仍在等待的DMA通道，并清除全部标志与挂起。 */
    dma_channel_disable(BSP_ADS1278_CONFIG_DMA, BSP_ADS1278_CONFIG_DMA_TX_CHANNEL);
    dma_channel_disable(BSP_ADS1278_CONFIG_DMA, BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
    dma_flag_clear(BSP_ADS1278_CONFIG_DMA,
                   BSP_ADS1278_CONFIG_DMA_TX_CHANNEL,
                   DMA_FLAG_FEE | DMA_FLAG_SDE | DMA_FLAG_TAE |
                   DMA_FLAG_HTF | DMA_FLAG_FTF);
    dma_flag_clear(BSP_ADS1278_CONFIG_DMA,
                   BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                   DMA_FLAG_FEE | DMA_FLAG_SDE | DMA_FLAG_TAE |
                   DMA_FLAG_HTF | DMA_FLAG_FTF);
    NVIC_ClearPendingIRQ(BSP_ADS1278_CONFIG_DMA_RX_IRQn);

    spi_master_transfer_start(BSP_ADS1278_CONFIG_SPI, SPI_TRANS_IDLE);

    s_ads1278_dma_busy = 0U;
    s_ads1278_dma_armed = 0U;
    s_ads1278_dma_frame_invalid = 0U;
    s_ads1278_dma_discard_frame = 0U;
    s_ads1278_resync_pending = 1U;

    /*
     * 卡死后直接重置SPI外设保证下一次会话从干净状态开始。
     * spi_i2s_deinit会同时清掉SPI的DMA请求使能位，必须在spi_init后
     * 恢复，否则RX DMA不会再收到SPI接收请求（全双工模式需DMATEN与
     * DMAREN同时置位，见bsp_ads1278_dma_init）。
     */
    bsp_ads1278_spi_init();
    spi_dma_enable(BSP_ADS1278_CONFIG_SPI, SPI_DMA_RECEIVE);
    spi_dma_enable(BSP_ADS1278_CONFIG_SPI, SPI_DMA_TRANSMIT);
    if(0U == primask) {
        __enable_irq();
    }

    /* 重新发送SYNC并预装DMA，禁止沿用卡死事务的转换相位。 */
    (void)bsp_ads1278_resync_and_arm();
}

/*!
    \brief      兼容旧接口，复制最近完成的DMA帧并打包为48字节
    \details    此函数不再直接操作SPI，也不会与连续DMA采集争用外设。
*/
bsp_ads1278_status_t bsp_ads1278_read_raw(uint8_t *data, uint32_t timeout_loop)
{
    bsp_ads1278_frame_t frame;
    bsp_ads1278_status_t status;
    uint32_t index;

    if(NULL == data) {
        return BSP_ADS1278_ERROR_ARGUMENT;
    }
    (void)timeout_loop;
    status = bsp_ads1278_get_latest_frame(&frame);
    if(BSP_ADS1278_OK != status) {
        return status;
    }

    for(index = 0U; index < BSP_ADS1278_CHANNEL_COUNT; index++) {
        uint32_t raw = (uint32_t)frame.channel[index] & 0x00FFFFFFUL;
        data[index * BSP_ADS1278_BYTES_PER_CHANNEL] = (uint8_t)(raw >> 16U);
        data[index * BSP_ADS1278_BYTES_PER_CHANNEL + 1U] = (uint8_t)(raw >> 8U);
        data[index * BSP_ADS1278_BYTES_PER_CHANNEL + 2U] = (uint8_t)raw;
    }
    return BSP_ADS1278_OK;
}

/*!
    \brief      复制最近一次SPI读取诊断信息
*/
void bsp_ads1278_get_diag(bsp_ads1278_diag_t *diag)
{
    if(NULL != diag) {
        *diag = s_ads1278_diag;
    }
}

/*!
    \brief      根据外部MCLK和模式分频系数计算每通道采样率
    \details    先乘1000保留三位小数；使用uint64_t避免中间乘法溢出。
*/
uint32_t bsp_ads1278_sample_rate_sps_x1000(void)
{
    return (uint32_t)(((uint64_t)BSP_ADS1278_CONFIG_MCLK_HZ * 1000ULL) /
                      BSP_ADS1278_CONFIG_DATA_RATE_DIVIDER);
}

/*!
    \brief      将符号扩展后的ADS1278转换码换算为ADC输入端微伏值
*/
int32_t bsp_ads1278_code_to_uv(int32_t code)
{
    int64_t scaled_uv;

    /*
     * ADS1278满量程是±VREF，正满量程的比例分母为2^23=8,388,608。
     * 当前参考电压由REF5025提供，BSP_ADS1278_CONFIG_VREF_UV的
     * 标称配置为2,500,000uV，因此理想换算关系为：
     *
     *     AINP-AINN(uV) = code × 2,500,000 / 8,388,608
     *
     * code最大绝对值约为8.39M，与2.5M相乘会超过32位有符号整数
     * 范围，所以乘法和除法过程必须使用int64_t。
     */
    scaled_uv = (int64_t)code * (int64_t)BSP_ADS1278_CONFIG_VREF_UV;

    /*
     * C语言整数除法会丢弃小数。除法前加上半个分母，实现最接近
     * 整数微伏的四舍五入。负数需要减去半个分母，使零点两侧采用
     * 对称的舍入规则，避免产生方向不同的量化偏差。
     */
    if(scaled_uv >= 0LL) {
        scaled_uv += BSP_ADS1278_POSITIVE_FULL_SCALE_CODE / 2LL;
    } else {
        scaled_uv -= BSP_ADS1278_POSITIVE_FULL_SCALE_CODE / 2LL;
    }

    /*
     * 除以2^23得到微伏值。结果理论范围约为-2,500,000uV至
     * +2,500,000uV，能够安全存入int32_t。
     *
     * 注意：返回值仅表示ADC输入引脚差分电压。比如触点采集通道
     * 前端INA818约有101.2倍增益，如需得到继电器端实际压降，应在
     * 应用测量层结合通道增益、零点和标定参数继续换算。
     */
    return (int32_t)(scaled_uv / BSP_ADS1278_POSITIVE_FULL_SCALE_CODE);
}

/*!
    \brief      读取并解码一个完整16通道采样帧
    \details    原始数据按菊花链输出顺序每3字节解码为一个通道；仅在
                全帧读取成功后更新帧序号。
*/
bsp_ads1278_status_t bsp_ads1278_read_frame(bsp_ads1278_frame_t *frame, uint32_t timeout_loop)
{
    /* 保留旧函数签名兼容现有应用；DMA模式不再使用轮询超时参数。 */
    (void)timeout_loop;
    return bsp_ads1278_get_latest_frame(frame);
}

/*!
    \brief      解码一个MSB优先的24位二补码
    \details    先拼接为无符号24位数；若bit23为1，则将高8位置1，完成
                从24位到32位的二补码符号扩展。
*/
int32_t bsp_ads1278_decode_s24(const uint8_t data[3])
{
    uint32_t raw;

    if(NULL == data) {
        return 0;
    }

    /* data[0]为最高字节，data[2]为最低字节。 */
    raw = ((uint32_t)data[0] << 16U) |
          ((uint32_t)data[1] << 8U) |
          (uint32_t)data[2];

    /* bit23为符号位：负数需要把bit31~bit24全部补1。 */
    if(0U != (raw & 0x00800000U)) {
        raw |= 0xFF000000U;
    }
    return (int32_t)raw;
}
