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
    5. 将SPI1配置为主机、全双工、24位、MSB优先、模式0、软件NSS，
       使每个SPI数据帧恰好对齐一个ADS1278通道的24位转换码。
    6. 设置驱动初始化完成标志，调用bsp_ads1278_sync()将PH9拉低
       一段时间后恢复高电平，使两片ADS1278的数字滤波器同步。

    二、连续采集一帧数据：
    1. 初始化DMA0_CH2作为SPI1_TX、DMA0_CH3作为SPI1_RX，并准备两个
       32字节Cache行对齐的64字节接收缓冲。
    2. 初始化或应用取走上一帧后，把16个全零24bit虚拟帧装入SPI TX
       FIFO，并把RX DMA指向下一只乒乓缓冲。
    3. PE15/DRDY#真实下降沿触发EXTI15；中断先满足数据建立保护时间，
       再设置忙状态并启动MSTART。
    4. SPI连续输出16×24=384个SCLK，RX DMA把16个转换码写入当前缓冲。
    5. 本帧DMA期间保持DRDY EXTI监测；若下一次DRDY早于DMA完成到达，
       只累计跨帧次数并关闭EXTI，不会重启或覆盖当前DMA。
    6. DMA0_CH3完成中断停止本帧、维护D-Cache、发布完整缓冲和sequence，
       并关闭DRDY EXTI，避免产生52.7kHz空采集中断。
    7. DMA完成ISR立即预装下一只缓冲；应用层调用
       bsp_ads1278_get_latest_frame()时只复制最近完整帧，不参与DMA重装。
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
#define BSP_ADS1278_DMA_BUFFER_BYTES            (BSP_ADS1278_SPI_FRAME_COUNT * sizeof(uint32_t))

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
 * TX缓冲只含16个零值；RX使用乒乓缓冲，DMA永远不会覆盖最近正在复制的帧。
 */
/*
 * Note 10: 总线隔离联调：缓冲地址由Bus.sct的ADS1278_DMA区域决定。
 * A版使用0x30007F00，B版使用0x2407FF00；两版均从普通RW/ZI中
 * 保留排除0x2407FF00~0x2407FFFF，避免普通变量布局随实验变化。
 * 仅迁移TX/RX缓冲，保持现有Cache维护、SPI/DMA参数和ISR不变；
 * 完成网络开启/关闭的同负载A/B验证后，再决定是否固化此布局。
 */
__ALIGNED(32) static uint32_t s_ads1278_dma_tx[BSP_ADS1278_SPI_FRAME_COUNT]
    __attribute__((section(".ads1278_dma"), zero_init));
__ALIGNED(32) static uint32_t s_ads1278_dma_rx[2U][BSP_ADS1278_SPI_FRAME_COUNT]
    __attribute__((section(".ads1278_dma"), zero_init));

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
/* 当前事务一旦出现DMA硬错误，在完整恢复和重新装载前绝不允许发布。 */
static volatile uint8_t s_ads1278_dma_transaction_error;
/* 跨帧或DMA错误后置1，由任务上下文完整复位SPI并重建通道边界。 */
static volatile uint8_t s_ads1278_hard_recover_pending;
/* 统一启动函数累计执行次数，用于区分“未触发”和“启动后未搬运”。 */
static volatile uint32_t s_ads1278_dma_start_count;
/* DRDY下降沿模N游标，跳帧模式下判定目标边沿；只在armed空闲路径递增。 */
static volatile uint32_t s_ads1278_drdy_edge_seq;
static volatile uint32_t s_ads1278_dma_overrun;
static volatile uint32_t s_ads1278_dma_error;
static volatile uint32_t s_ads1278_dma_fee_count;
static volatile uint32_t s_ads1278_dma_sde_count;
static volatile uint32_t s_ads1278_dma_tae_count;
static volatile uint32_t s_ads1278_overrun_rx_remaining;
static volatile uint32_t s_ads1278_overrun_tx_remaining;
static volatile uint32_t s_ads1278_overrun_spi_status;
/* 首次TAE快照一旦有效，恢复过程不再覆盖。 */
static volatile uint8_t s_ads1278_tae_snapshot_valid;
static volatile uint32_t s_ads1278_tae_chctl;
static volatile uint32_t s_ads1278_tae_chcnt;
static volatile uint32_t s_ads1278_tae_paddr;
static volatile uint32_t s_ads1278_tae_maddr;
static volatile uint32_t s_ads1278_tae_chfctl;
static volatile uint32_t s_ads1278_tae_dmamux;
static volatile uint32_t s_ads1278_tae_spi_ctl0;
static volatile uint32_t s_ads1278_tae_spi_cfg0;
static volatile uint32_t s_ads1278_tae_spi_status;
static volatile uint32_t s_ads1278_tae_spi_cnum;

#if (BSP_ADS1278_CONFIG_GAP_DIAG_ENABLE != 0U)
/* Note 12: 0=待捕获，1=写入中，2=冻结。只在init复位，不随恢复覆盖。 */
static volatile uint32_t s_ads1278_gap_state;
static volatile uint32_t s_ads1278_gap_tracking;
static volatile uint32_t s_ads1278_gap_last_start;
static volatile uint32_t s_ads1278_gap_last_rx_irq;
static volatile uint32_t s_ads1278_gap_rx_irq_count;
static uint32_t s_ads1278_gap_cycles_per_us;
static uint32_t s_ads1278_gap_threshold_cycles;
static bsp_ads1278_gap_diag_t s_ads1278_first_gap;

static void bsp_ads1278_gap_probe(bsp_ads1278_gap_source_t source)
{
    uint32_t now;
    uint32_t last_start;
    uint32_t start_count;
    uint32_t primask;
    uint32_t basepri;
    uint32_t ipsr;

    if((0U != s_ads1278_gap_state) || (0U == s_ads1278_gap_tracking)) {
        return;
    }
    start_count = s_ads1278_dma_start_count;
    last_start = s_ads1278_gap_last_start;
    now = DWT->CYCCNT;
    /* 无符号减法允许CYCCNT回绕；正常探测间隔须小于一个回绕周期。 */
    if((uint32_t)(now - last_start) < s_ads1278_gap_threshold_cycles) {
        return;
    }
    primask = __get_PRIMASK();
    basepri = __get_BASEPRI();
    ipsr = __get_IPSR();
    /*
     * Note 13: 任务和嵌套ISR只抢占一次写入权，不加全局关中断、不自旋。
     * 抢占失败留给下一观察入口重试；写入期间其他入口跳过。
     */
    if(__LDREXW(&s_ads1278_gap_state) != 0U) {
        __CLREX();
        return;
    }
    if(__STREXW(1U, &s_ads1278_gap_state) != 0U) {
        return;
    }
    __DMB();
    /* 避免任务被正常新帧抢占后，把旧last_start误判为空窗。 */
    if((start_count != s_ads1278_dma_start_count) ||
       (last_start != s_ads1278_gap_last_start)) {
        __DMB();
        s_ads1278_gap_state = 0U;
        return;
    }

    s_ads1278_first_gap.source = (uint32_t)source;
    s_ads1278_first_gap.since_start_cycles = now - last_start;
    s_ads1278_first_gap.cycles_per_us = s_ads1278_gap_cycles_per_us;
    s_ads1278_first_gap.start_count = start_count;
    s_ads1278_first_gap.sequence = s_ads1278_sequence;
    s_ads1278_first_gap.rx_irq_count = s_ads1278_gap_rx_irq_count;
    s_ads1278_first_gap.since_rx_irq_cycles = now - s_ads1278_gap_last_rx_irq;
    s_ads1278_first_gap.overrun_count = s_ads1278_dma_overrun;
    s_ads1278_first_gap.primask = primask;
    s_ads1278_first_gap.basepri = basepri;
    s_ads1278_first_gap.ipsr = ipsr;
    s_ads1278_first_gap.busy = s_ads1278_dma_busy;
    s_ads1278_first_gap.armed = s_ads1278_dma_armed;
    s_ads1278_first_gap.invalid = s_ads1278_dma_frame_invalid;
    s_ads1278_first_gap.discard = s_ads1278_dma_discard_frame;
    s_ads1278_first_gap.hard_pending = s_ads1278_hard_recover_pending;
    s_ads1278_first_gap.drdy_level =
        (RESET != gpio_input_bit_get(BSP_ADS1278_CONFIG_DRDY_PORT,
                                     BSP_ADS1278_CONFIG_DRDY_PIN)) ? 1U : 0U;
    s_ads1278_first_gap.rx_remaining = DMA_CHCNT(BSP_ADS1278_CONFIG_DMA,
                                                BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
    s_ads1278_first_gap.tx_remaining = DMA_CHCNT(BSP_ADS1278_CONFIG_DMA,
                                                BSP_ADS1278_CONFIG_DMA_TX_CHANNEL);
    s_ads1278_first_gap.rx_ctl = DMA_CHCTL(BSP_ADS1278_CONFIG_DMA,
                                         BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
    s_ads1278_first_gap.tx_ctl = DMA_CHCTL(BSP_ADS1278_CONFIG_DMA,
                                         BSP_ADS1278_CONFIG_DMA_TX_CHANNEL);
    s_ads1278_first_gap.dma_intf0 = DMA_INTF0(BSP_ADS1278_CONFIG_DMA);
    s_ads1278_first_gap.spi_status = SPI_STAT(BSP_ADS1278_CONFIG_SPI);
    s_ads1278_first_gap.spi_ctl0 = SPI_CTL0(BSP_ADS1278_CONFIG_SPI);
    s_ads1278_first_gap.spi_cnum = SPI_CTL1(BSP_ADS1278_CONFIG_SPI) & 0xFFFFU;
    s_ads1278_first_gap.exti_enable =
        (EXTI_INTEN0 & BSP_ADS1278_CONFIG_DRDY_EXTI_LINE) ? 1U : 0U;
    s_ads1278_first_gap.exti_pending =
        (EXTI_PD0 & BSP_ADS1278_CONFIG_DRDY_EXTI_LINE) ? 1U : 0U;
    s_ads1278_first_gap.nvic_enable =
        NVIC_GetEnableIRQ(BSP_ADS1278_CONFIG_DMA_RX_IRQn) |
        (NVIC_GetEnableIRQ(BSP_ADS1278_CONFIG_DRDY_EXTI_IRQn) << 1U);
    s_ads1278_first_gap.nvic_pending =
        NVIC_GetPendingIRQ(BSP_ADS1278_CONFIG_DMA_RX_IRQn) |
        (NVIC_GetPendingIRQ(BSP_ADS1278_CONFIG_DRDY_EXTI_IRQn) << 1U);
    s_ads1278_first_gap.nvic_active =
        NVIC_GetActive(BSP_ADS1278_CONFIG_DMA_RX_IRQn) |
        (NVIC_GetActive(BSP_ADS1278_CONFIG_DRDY_EXTI_IRQn) << 1U);
    s_ads1278_first_gap.changed =
        ((start_count != s_ads1278_dma_start_count) ||
         (s_ads1278_first_gap.rx_irq_count != s_ads1278_gap_rx_irq_count) ||
         (s_ads1278_first_gap.overrun_count != s_ads1278_dma_overrun) ||
         (s_ads1278_first_gap.rx_remaining != DMA_CHCNT(BSP_ADS1278_CONFIG_DMA,
                                                       BSP_ADS1278_CONFIG_DMA_RX_CHANNEL)) ||
         (s_ads1278_first_gap.tx_remaining != DMA_CHCNT(BSP_ADS1278_CONFIG_DMA,
                                                       BSP_ADS1278_CONFIG_DMA_TX_CHANNEL))) ? 1U : 0U;
    __DMB();
    s_ads1278_gap_state = 2U;
}
#endif

/* 本文件内部辅助函数声明，不暴露给应用层。 */
static bsp_ads1278_status_t bsp_ads1278_clock_init(void);
static void bsp_ads1278_gpio_init(void);
static void bsp_ads1278_spi_init(void);
static void bsp_ads1278_dma_init(void);
static void bsp_ads1278_exti_init(void);
static void bsp_ads1278_dma_arm(uint8_t buffer_index);
static void bsp_ads1278_dma_arm_lite(uint8_t buffer_index);
static void bsp_ads1278_dma_tx_stop(void);
static void bsp_ads1278_dma_rx_stop(void);
static void bsp_ads1278_start_armed_transfer(void);
static void bsp_ads1278_resume_armed(uint8_t discard_if_low);
static uint8_t bsp_ads1278_kick_completed_rx_irq(void);
static void bsp_ads1278_recover_after_invalid_frame(uint8_t buffer_index);
static void bsp_ads1278_count_dma_error(uint8_t error_flags);
static void bsp_ads1278_capture_first_tae(void);

/* error_flags: bit0=FEE、bit1=SDE、bit2=TAE。 */
static void bsp_ads1278_count_dma_error(uint8_t error_flags)
{
    if(0U != (error_flags & 0x01U)) {
        s_ads1278_dma_fee_count++;
    }
    if(0U != (error_flags & 0x02U)) {
        s_ads1278_dma_sde_count++;
    }
    if(0U != (error_flags & 0x04U)) {
        s_ads1278_dma_tae_count++;
    }
}

/* Note 9: 必须在停DMA、清标志和复位SPI之前锁存TAE现场。 */
static void bsp_ads1278_capture_first_tae(void)
{
    if(0U != s_ads1278_tae_snapshot_valid) {
        return;
    }

    s_ads1278_tae_chctl = DMA_CHCTL(BSP_ADS1278_CONFIG_DMA,
                                    BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
    s_ads1278_tae_chcnt = DMA_CHCNT(BSP_ADS1278_CONFIG_DMA,
                                    BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
    s_ads1278_tae_paddr = DMA_CHPADDR(BSP_ADS1278_CONFIG_DMA,
                                      BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
    s_ads1278_tae_maddr = DMA_CHM0ADDR(BSP_ADS1278_CONFIG_DMA,
                                       BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
    s_ads1278_tae_chfctl = DMA_CHFCTL(BSP_ADS1278_CONFIG_DMA,
                                      BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
    s_ads1278_tae_dmamux = DMAMUX_RM_CH3CFG;
    s_ads1278_tae_spi_ctl0 = SPI_CTL0(BSP_ADS1278_CONFIG_SPI);
    s_ads1278_tae_spi_cfg0 = SPI_CFG0(BSP_ADS1278_CONFIG_SPI);
    s_ads1278_tae_spi_status = SPI_STAT(BSP_ADS1278_CONFIG_SPI);
    s_ads1278_tae_spi_cnum = SPI_CTL1(BSP_ADS1278_CONFIG_SPI) & 0xFFFFU;
    __DMB();
    s_ads1278_tae_snapshot_valid = 1U;
}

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
    \details    使用24位、MSB优先、模式0、软件NSS、全双工配置。ADS1278
                没有命令输入，主机用TX DMA发送零值帧产生读取DOUT所需的
                SCLK（见bsp_ads1278_start_armed_transfer的Note 5）。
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
     * 当前SPI数据宽度为24bit，spi_i2s_data_transmit()/receive()通过
     * 32bit的TDATA/RDATA寄存器访问一个完整数据帧。必须启用WORDEN，
     * 否则GD32H7可能按默认半字访问解释这次写入：TP仍然为1，但发送
     * FIFO没有得到有效的24bit帧，主机也就不会输出SCLK，最终表现为
     * 首帧RP超时（phase=2、byte=0、SPI_STAT仅TP置位）。
     */
    spi_byte_access_disable(BSP_ADS1278_CONFIG_SPI);
    spi_word_access_enable(BSP_ADS1278_CONFIG_SPI);

    /* RX FIFO中存在1个完整24bit数据帧时即置RP标志。 */
    spi_fifo_threshold_level_set(BSP_ADS1278_CONFIG_SPI, SPI_FIFO_TH_01DATA);

    /* 软件NSS模式下保持内部NSS为高，防止SPI主机模式故障。 */
    spi_nss_internal_high(BSP_ADS1278_CONFIG_SPI);
    spi_enable(BSP_ADS1278_CONFIG_SPI);
}

/*!
    \brief      配置SPI1发送和接收DMA通道
    \details    RX使用DMA0_CH3从RDATA取回16个32bit容器，实际有效数据在
                低24位；首个零值24bit帧由CPU写入，TX DMA发送余下15帧，
                合计产生384个SCLK。RX在等待DRDY期间预先使能，TX DMA只在
                SPI启动且首字写入后使能。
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
    dma_init_struct.memory0_addr = (uint32_t)&s_ads1278_dma_tx[1U];
    dma_init_struct.memory_inc = DMA_MEMORY_INCREASE_ENABLE;
    dma_init_struct.periph_memory_width = DMA_PERIPH_WIDTH_32BIT;
    dma_init_struct.number = BSP_ADS1278_SPI_FRAME_COUNT - 1U;
    dma_init_struct.periph_addr = (uint32_t)&SPI_TDATA(BSP_ADS1278_CONFIG_SPI);
    dma_init_struct.periph_inc = DMA_PERIPH_INCREASE_DISABLE;
    dma_init_struct.priority = DMA_PRIORITY_HIGH;
    dma_single_data_mode_init(BSP_ADS1278_CONFIG_DMA,
                              BSP_ADS1278_CONFIG_DMA_TX_CHANNEL,
                              &dma_init_struct);

    dma_init_struct.request = BSP_ADS1278_CONFIG_DMA_RX_REQUEST;
    dma_init_struct.direction = DMA_PERIPH_TO_MEMORY;
    dma_init_struct.memory0_addr = (uint32_t)s_ads1278_dma_rx[0U];
    dma_init_struct.number = BSP_ADS1278_SPI_FRAME_COUNT;
    dma_init_struct.periph_addr = (uint32_t)&SPI_RDATA(BSP_ADS1278_CONFIG_SPI);
    dma_init_struct.priority = DMA_PRIORITY_ULTRA_HIGH;
    dma_single_data_mode_init(BSP_ADS1278_CONFIG_DMA,
                              BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                              &dma_init_struct);

    /* TAE必须立即收敛传输，避免等待20ms任务侧超时才处理。 */
    dma_interrupt_enable(BSP_ADS1278_CONFIG_DMA,
                         BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                         DMA_INT_FTF | DMA_INT_TAE);

    /* DMA直接访问RAM，启用前必须把CPU Cache中的TX零数组写回实际RAM。 */
    SCB_CleanDCache_by_Addr(s_ads1278_dma_tx, BSP_ADS1278_DMA_BUFFER_BYTES);
    SCB_CleanDCache_by_Addr(s_ads1278_dma_rx[0U], BSP_ADS1278_DMA_BUFFER_BYTES);
    SCB_InvalidateDCache_by_Addr(s_ads1278_dma_rx[0U], BSP_ADS1278_DMA_BUFFER_BYTES);
    SCB_CleanDCache_by_Addr(s_ads1278_dma_rx[1U], BSP_ADS1278_DMA_BUFFER_BYTES);
    SCB_InvalidateDCache_by_Addr(s_ads1278_dma_rx[1U], BSP_ADS1278_DMA_BUFFER_BYTES);
    __DSB();

    /* 全双工TX/RX双DMA均保持请求使能，通道启停由每笔事务状态机控制。 */
    spi_dma_enable(BSP_ADS1278_CONFIG_SPI, SPI_DMA_RECEIVE);
    spi_dma_enable(BSP_ADS1278_CONFIG_SPI, SPI_DMA_TRANSMIT);

    nvic_irq_enable(BSP_ADS1278_CONFIG_DMA_RX_IRQn,
                    BSP_ADS1278_CONFIG_DMA_IRQ_PRIORITY,
                    0U);
}

/*
 * Note 8: 重装CH3前先切断SPI RX DMA请求，再等待CHEN真正清零。
 * GD32H7的dma_channel_disable()只写CHEN，不保证本次总线访问已经
 * 完成；在此窗口修改MADDR/CNT或复位SPI可能产生TAE。
 */
static void bsp_ads1278_dma_rx_stop(void)
{
    spi_dma_disable(BSP_ADS1278_CONFIG_SPI, SPI_DMA_RECEIVE);
    __DSB();
    dma_channel_disable(BSP_ADS1278_CONFIG_DMA,
                        BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
    while(0U != (DMA_CHCTL(BSP_ADS1278_CONFIG_DMA,
                           BSP_ADS1278_CONFIG_DMA_RX_CHANNEL) &
                 DMA_CHXCTL_CHEN)) {
        __NOP();
    }
    __DSB();
}

/* Note 9: TX通道重装前同样等待CHEN真正清零，禁止活动事务中修改CNT。 */
static void bsp_ads1278_dma_tx_stop(void)
{
    dma_channel_disable(BSP_ADS1278_CONFIG_DMA,
                        BSP_ADS1278_CONFIG_DMA_TX_CHANNEL);
    while(0U != (DMA_CHCTL(BSP_ADS1278_CONFIG_DMA,
                           BSP_ADS1278_CONFIG_DMA_TX_CHANNEL) &
                 DMA_CHXCTL_CHEN)) {
        __NOP();
    }
    __DSB();
}

/*!
    \brief      为下一次16通道传输预装DMA参数和RX通道
    \details    本函数预装TX/RX两条DMA通道，只提前使能RX；DRDY到来后
                启动SPI并使能TX DMA，保证首个SCLK之前接收通道已经就绪。
*/
static void bsp_ads1278_dma_arm(uint8_t buffer_index)
{
    s_ads1278_dma_armed = 0U;

    bsp_ads1278_dma_tx_stop();
    bsp_ads1278_dma_rx_stop();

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
                         DMA_INT_FTF | DMA_INT_TAE);
    NVIC_ClearPendingIRQ(BSP_ADS1278_CONFIG_DMA_RX_IRQn);

    s_ads1278_dma_write_index = buffer_index & 1U;
    dma_memory_address_config(BSP_ADS1278_CONFIG_DMA,
                              BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                              DMA_MEMORY_0,
                              (uint32_t)s_ads1278_dma_rx[s_ads1278_dma_write_index]);
    dma_transfer_number_config(BSP_ADS1278_CONFIG_DMA,
                               BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                               BSP_ADS1278_SPI_FRAME_COUNT);
    dma_memory_address_config(BSP_ADS1278_CONFIG_DMA,
                              BSP_ADS1278_CONFIG_DMA_TX_CHANNEL,
                              DMA_MEMORY_0,
                              (uint32_t)&s_ads1278_dma_tx[1U]);
    dma_transfer_number_config(BSP_ADS1278_CONFIG_DMA,
                               BSP_ADS1278_CONFIG_DMA_TX_CHANNEL,
                               BSP_ADS1278_SPI_FRAME_COUNT - 1U);
    s_ads1278_dma_transaction_error = 0U;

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
        (void)SPI_RDATA(BSP_ADS1278_CONFIG_SPI);
    }
    spi_current_data_num_config(BSP_ADS1278_CONFIG_SPI,
                                BSP_ADS1278_SPI_FRAME_COUNT);
    dma_channel_enable(BSP_ADS1278_CONFIG_DMA, BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
    __DSB();
    spi_dma_enable(BSP_ADS1278_CONFIG_SPI, SPI_DMA_RECEIVE);

    /* 确保RX和传输计数准备完成后，DRDY中断才允许启动SPI和TX DMA。 */
    __DSB();
    s_ads1278_dma_busy = 0U;
    s_ads1278_dma_armed = 1U;
}

/*
 * 连续采集稳态重装：上一帧已经完整结束，FIFO没有残留，只更新下一只
 * 乒乓缓冲、16个24bit接收计数和SPI会话长度。该路径必须在下一DRDY前
 * 的约4.78us空窗内完成，不能执行全量异常恢复和电平追读。
 */
static void bsp_ads1278_dma_arm_lite(uint8_t buffer_index)
{
    s_ads1278_dma_armed = 0U;
    bsp_ads1278_dma_tx_stop();
    bsp_ads1278_dma_rx_stop();
    dma_flag_clear(BSP_ADS1278_CONFIG_DMA,
                   BSP_ADS1278_CONFIG_DMA_TX_CHANNEL,
                   DMA_FLAG_FEE | DMA_FLAG_SDE | DMA_FLAG_TAE |
                   DMA_FLAG_HTF | DMA_FLAG_FTF);
    dma_flag_clear(BSP_ADS1278_CONFIG_DMA,
                   BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                   DMA_FLAG_FEE | DMA_FLAG_SDE | DMA_FLAG_TAE |
                   DMA_FLAG_HTF | DMA_FLAG_FTF);

    s_ads1278_dma_write_index = buffer_index & 1U;
    dma_memory_address_config(BSP_ADS1278_CONFIG_DMA,
                              BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                              DMA_MEMORY_0,
                              (uint32_t)s_ads1278_dma_rx[s_ads1278_dma_write_index]);
    dma_transfer_number_config(BSP_ADS1278_CONFIG_DMA,
                               BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                               BSP_ADS1278_SPI_FRAME_COUNT);
    dma_memory_address_config(BSP_ADS1278_CONFIG_DMA,
                              BSP_ADS1278_CONFIG_DMA_TX_CHANNEL,
                              DMA_MEMORY_0,
                              (uint32_t)&s_ads1278_dma_tx[1U]);
    dma_transfer_number_config(BSP_ADS1278_CONFIG_DMA,
                               BSP_ADS1278_CONFIG_DMA_TX_CHANNEL,
                               BSP_ADS1278_SPI_FRAME_COUNT - 1U);
    s_ads1278_dma_transaction_error = 0U;
    SCB_InvalidateDCache_by_Addr(
        s_ads1278_dma_rx[s_ads1278_dma_write_index],
        BSP_ADS1278_DMA_BUFFER_BYTES);
    spi_current_data_num_config(BSP_ADS1278_CONFIG_SPI,
                                BSP_ADS1278_SPI_FRAME_COUNT);
    dma_channel_enable(BSP_ADS1278_CONFIG_DMA,
                       BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
    __DSB();
    spi_dma_enable(BSP_ADS1278_CONFIG_SPI, SPI_DMA_RECEIVE);
    s_ads1278_dma_discard_frame = 0U;
    s_ads1278_dma_frame_invalid = 0U;
    s_ads1278_dma_busy = 0U;
    s_ads1278_dma_armed = 1U;
}

/*!
    \brief      直接启动已经预装完成的16字SPI读取事务
    \details    真实DRDY下降沿ISR和“请求时DRDY已经为低”的任务路径共用
                本函数，避免依赖EXTI SWIEV软件请求。调用前RX DMA和SPI
                计数必须已经由bsp_ads1278_dma_arm()装载完成。
*/
static void bsp_ads1278_start_armed_transfer(void)
{
    uint32_t setup_loop;

    if((0U == s_ads1278_initialized) ||
       (0U == s_ads1278_dma_armed) ||
       (0U != s_ads1278_dma_busy)) {
        return;
    }

#if (BSP_ADS1278_CONFIG_GAP_DIAG_ENABLE != 0U)
    bsp_ads1278_gap_probe(BSP_ADS1278_GAP_START);
#endif
    s_ads1278_dma_busy = 1U;
    s_ads1278_dma_armed = 0U;

    /* 满足DRDY有效到首个SCLK之间的数据建立时间。 */
    for(setup_loop = 0U;
        setup_loop < BSP_ADS1278_CONFIG_DRDY_SETUP_LOOPS;
        setup_loop++) {
        __NOP();
    }

    /*
     * Note 5: RX已预先使能。置MSTART后由CPU立即写入首个零值24bit帧，
     * 消除首个TX DMA请求的启动延迟；随后TX DMA连续发送余下15帧。
     * SPI CNUM和RX DMA仍为16帧，菊花链总长度保持384bit不变。
     */
    spi_master_transfer_start(BSP_ADS1278_CONFIG_SPI, SPI_TRANS_START);
    spi_i2s_data_transmit(BSP_ADS1278_CONFIG_SPI, 0U);
    __DSB();
    dma_channel_enable(BSP_ADS1278_CONFIG_DMA,
                       BSP_ADS1278_CONFIG_DMA_TX_CHANNEL);
    __DSB();
    s_ads1278_dma_start_count++;
#if (BSP_ADS1278_CONFIG_GAP_DIAG_ENABLE != 0U)
    if(2U != s_ads1278_gap_state) {
        s_ads1278_gap_last_start = DWT->CYCCNT;
        s_ads1278_gap_tracking = 1U;
    }
#endif
}

/*
 * 重装后恢复DRDY监测。若DRDY已经为低，就不会再产生新的下降沿：此时
 * 必须立即启动一笔读取。异常帧之后的低电平属于未知相位，只丢弃；正常
 * 完成后的低电平是重装窗口内刚到达的新边沿，可以作为有效帧起点。
 * 正常路径(discard_if_low=0)保留交接窗口内已经挂起的有效边沿；异常
 * 路径才清除未知相位挂起并按当前电平执行丢弃读取，见函数内Note 16。
 */
static void bsp_ads1278_resume_armed(uint8_t discard_if_low)
{
    /*
     * Note 16: 正常发布路径不得清除EXTI挂起位。若新的DRDY边沿恰好落在
     * DMA完成与轻量重装之间，该挂起位就是下一帧的唯一启动依据；清除它
     * 会留下armed=1、EXTI无挂起的空窗。正常路径只确保EXTI处于使能态，
     * 并由已经挂起或后续目标边沿启动。异常丢弃路径才清除未知相位挂起，
     * 再通过当前低电平立即启动丢弃读取。
     */
    if(0U == discard_if_low) {
        exti_interrupt_enable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
        __DSB();
        return;
    }

    exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    exti_interrupt_enable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    __DSB();

    if(RESET == gpio_input_bit_get(BSP_ADS1278_CONFIG_DRDY_PORT,
                                   BSP_ADS1278_CONFIG_DRDY_PIN)) {
        s_ads1278_dma_frame_invalid = 0U;
        s_ads1278_dma_discard_frame = discard_if_low;
        bsp_ads1278_start_armed_transfer();
        exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    }
}

/*
 * Note 11: DMA计数归零与FTF中断进入之间存在很窄的交接窗口。实板曾出现
 * FTF标志已经置位、但NVIC没有及时进入CH3中断，导致DRDY被屏蔽约2ms。
 * 本函数只重新挂起RX DMA中断，完整帧发布和下一帧重装仍由CH3 ISR唯一
 * 执行，避免重新引入DRDY与DMA两个发布入口的竞争。
 */
static uint8_t bsp_ads1278_kick_completed_rx_irq(void)
{
    if((0U == s_ads1278_dma_busy) ||
       (0U != dma_transfer_number_get(BSP_ADS1278_CONFIG_DMA,
                                      BSP_ADS1278_CONFIG_DMA_RX_CHANNEL))) {
        return 0U;
    }

    __DSB();
    if(RESET == dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                             BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                             DMA_FLAG_FTF)) {
        return 0U;
    }

    NVIC_SetPendingIRQ(BSP_ADS1278_CONFIG_DMA_RX_IRQn);
    __DSB();
    return 1U;
}

/*!
    \brief      丢弃异常帧后继续清除旧DRDY，并最终等待新的下降沿
    \details    SPI传输长度始终保持16个24位字。若完整丢弃帧结束时DRDY
                仍为低，说明读取跨过了下一转换边界，再丢弃一帧；每次读取
                14.22us、小于18.96us转换周期，起始相位会逐次提前，最终可在
                一个转换周期内完整结束并转入等待真实新下降沿状态。
*/
static void bsp_ads1278_recover_after_invalid_frame(uint8_t buffer_index)
{
    uint32_t primask;
    uint32_t poll;

    /*
     * 恢复流程可能被DRDY ISR（优先级3）抢占：若ISR在“dma_arm置armed”
     * 与“frame_invalid清零”之间、或在读电平之后插入启动，会留下
     * invalid=1/armed=1等不一致状态并再次死锁。整个恢复序列必须在
     * 关中断临界区内原子完成；此期间真实DRDY边沿只会置起挂起位，
     * 退出临界区后ISR再按新的busy/armed状态执行。
     */
    primask = __get_PRIMASK();
    __disable_irq();

    bsp_ads1278_dma_arm(buffer_index);
    s_ads1278_dma_frame_invalid = 0U;
    s_ads1278_dma_start_count = 0U;

    /*
     * 与request_frame相同的顺序约束：先使能EXTI、后读取DRDY电平，
     * 消除“读电平”与“使能”之间漏掉下降沿的窗口，避免恢复流程
     * 再次陷入armed等待死锁。
     */
    exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    exti_interrupt_enable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);

    s_ads1278_dma_discard_frame =
        (RESET == gpio_input_bit_get(BSP_ADS1278_CONFIG_DRDY_PORT,
                                     BSP_ADS1278_CONFIG_DRDY_PIN)) ? 1U : 0U;
    if(0U != s_ads1278_dma_discard_frame) {
        /* DRDY当前已经为低，直接启动丢弃帧，不再绕行软件EXTI。 */
        bsp_ads1278_start_armed_transfer();
        /* 清除“使能”与“读电平”窗口内产生的挂起，防止被误判为跨帧。 */
        exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
        if(0U == primask) {
            __enable_irq();
        }
        return;
    }

    if(0U == primask) {
        __enable_irq();
    }

    /*
     * discard=0：进入armed等待真实下降沿。正常时DRDY ISR会在一个转换
     * 周期(约18.96us)内启动读取；实板仍偶发观察到该边沿丢失后
     * armed=1永久等待。因此退出临界区后做电平轮询兜底：若电平已经
     * 变低而传输仍未启动，则直接启动读取，杜绝armed等待死锁。
     */
    for(poll = 0U;
         poll < BSP_ADS1278_CONFIG_DRDY_LEVEL_POLL_LOOPS;
         poll++) {
        if(0U != s_ads1278_dma_busy) {
            /* DRDY ISR已正常启动读取，轮询立即退出。 */
            break;
        }
        if(RESET == gpio_input_bit_get(BSP_ADS1278_CONFIG_DRDY_PORT,
                                       BSP_ADS1278_CONFIG_DRDY_PIN)) {
            bsp_ads1278_start_armed_transfer();
            exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
            break;
        }
        __NOP();
    }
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
    s_ads1278_dma_transaction_error = 0U;
    s_ads1278_hard_recover_pending = 0U;
    s_ads1278_dma_overrun = 0U;
    s_ads1278_dma_error = 0U;
    s_ads1278_dma_fee_count = 0U;
    s_ads1278_dma_sde_count = 0U;
    s_ads1278_dma_tae_count = 0U;
    s_ads1278_overrun_rx_remaining = 0U;
    s_ads1278_overrun_tx_remaining = 0U;
    s_ads1278_overrun_spi_status = 0U;
    s_ads1278_drdy_edge_seq = 0U;
    s_ads1278_tae_snapshot_valid = 0U;
    s_ads1278_diag.phase = BSP_ADS1278_DIAG_PHASE_NONE;
    s_ads1278_diag.byte_index = 0U;
    s_ads1278_diag.spi_status = 0U;

#if (BSP_ADS1278_CONFIG_GAP_DIAG_ENABLE != 0U)
    s_ads1278_gap_state = 0U;
    s_ads1278_gap_tracking = 0U;
    s_ads1278_gap_last_start = 0U;
    s_ads1278_gap_last_rx_irq = 0U;
    s_ads1278_gap_rx_irq_count = 0U;
    s_ads1278_gap_cycles_per_us = SystemCoreClock / 1000000U;
    if(0U == s_ads1278_gap_cycles_per_us) {
        s_ads1278_gap_cycles_per_us = 1U;
    }
    s_ads1278_gap_threshold_cycles =
        s_ads1278_gap_cycles_per_us * BSP_ADS1278_CONFIG_GAP_DIAG_US;
    /* Note 14: 只开启DWT计数，绝不清零CYCCNT，避免影响AMC既有时间基准。 */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
#endif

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
    \brief      DRDY#下降沿中断服务入口
    \details    RX DMA和TX参数已准备完成；此处清除EXTI、锁定忙状态，
                先启动SPI主传输，再使能TX DMA写入16个虚拟24位帧。
*/
void bsp_ads1278_drdy_irq_handler(void)
{
    uint32_t primask;
    uint32_t rx_remaining;
    uint32_t tx_remaining;

    if(RESET == exti_interrupt_flag_get(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE)) {
        return;
    }
#if (BSP_ADS1278_CONFIG_GAP_DIAG_ENABLE != 0U)
    bsp_ads1278_gap_probe(BSP_ADS1278_GAP_DRDY);
#endif
    exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);

    if(0U != s_ads1278_dma_busy) {
        /*
         * Note 1: DMA IRQ优先级高于DRDY IRQ。若在读取busy/RX之后被DMA
         * ISR抢占，DMA会完成重装并置armed=1；DRDY ISR恢复后若继续使用
         * 旧快照写invalid并关闭EXTI，就会制造armed=1、EXTI_EN=0死锁。
         * 这里用极短PRIMASK原子区重新确认busy/RX并提交跨帧状态，绝不在
         * 其中做Cache、复制、打印或等待。若DMA已完成，退出后只补挂其
         * 完成中断，不再写任何采集状态。
         */
        rx_remaining = 0U;
        primask = __get_PRIMASK();
        __disable_irq();
        if(0U != s_ads1278_dma_busy) {
            rx_remaining = dma_transfer_number_get(
                BSP_ADS1278_CONFIG_DMA,
                BSP_ADS1278_CONFIG_DMA_RX_CHANNEL);
            if(0U != rx_remaining) {
                tx_remaining = dma_transfer_number_get(
                    BSP_ADS1278_CONFIG_DMA,
                    BSP_ADS1278_CONFIG_DMA_TX_CHANNEL);
                s_ads1278_dma_frame_invalid = 1U;
                if(0U == s_ads1278_dma_discard_frame) {
                    s_ads1278_overrun_rx_remaining = rx_remaining;
                    s_ads1278_overrun_tx_remaining = tx_remaining;
                    s_ads1278_overrun_spi_status = SPI_STAT(BSP_ADS1278_CONFIG_SPI);
                    s_ads1278_dma_overrun++;
                }
                /* 真实跨帧才屏蔽EXTI，DMA完成ISR负责重装并恢复。 */
                exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
            }
        }
        if(0U == primask) {
            __enable_irq();
        }

        if(0U == rx_remaining) {
            (void)bsp_ads1278_kick_completed_rx_irq();
        }
        return;
    }

    if(0U == s_ads1278_initialized) {
        /* 初始化完成前保持DRDY屏蔽。 */
        exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
        return;
    }
    if(0U == s_ads1278_dma_armed) {
        /*
         * Note 18: DMA重装瞬态收到的边沿只清挂起并返回，不能永久关闭
         * EXTI。重装完成后的正常路径会保留后续边沿并启动下一笔事务。
         */
        return;
    }

    /* 真实下降沿只负责调用统一启动函数；完整传输期间继续监测下一DRDY。 */
#if (BSP_ADS1278_CONFIG_FRAME_SKIP_INTERVAL > 1U)
    /*
     * Note 15: 跳帧判决。非目标边沿保持armed直接返回：ADC输出寄存器
     * 在下一帧边界自动重装，跳过的帧无需任何处理，也不会在片内积累
     * 状态。游标为自由运行模N计数，不要求与帧序号或恢复流程对齐。
     */
    if((++s_ads1278_drdy_edge_seq %
        BSP_ADS1278_CONFIG_FRAME_SKIP_INTERVAL) != 0U) {
        return;
    }
#endif
    bsp_ads1278_start_armed_transfer();
}

/*!
    \brief      SPI1 RX DMA完成/错误中断服务入口
    \details    完整16字接收完成后发布当前乒乓缓冲，并立即预装另一缓冲。
                中断内不做电压换算、不打印日志，也不调用FreeRTOS接口。
*/
void bsp_ads1278_dma_rx_irq_handler(void)
{
    uint8_t completed_index;
    uint8_t error_flags = 0U;
    uint8_t publish_frame;

#if (BSP_ADS1278_CONFIG_GAP_DIAG_ENABLE != 0U)
    bsp_ads1278_gap_probe(BSP_ADS1278_GAP_DMA);
    if(2U != s_ads1278_gap_state) {
        s_ads1278_gap_last_rx_irq = DWT->CYCCNT;
        s_ads1278_gap_rx_irq_count++;
    }
#endif

    /* 读取原始错误标志，用于区分FEE/SDE/TAE并处理组合事件。 */
    if((RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                              BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                              DMA_FLAG_FEE)) ||
       (RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                              BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                              DMA_FLAG_SDE)) ||
       (RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                              BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                              DMA_FLAG_TAE))) {
        if(RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                                 BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                                 DMA_FLAG_FEE)) {
            error_flags |= 0x01U;
        }
        if(RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                                 BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                                 DMA_FLAG_SDE)) {
            error_flags |= 0x02U;
        }
        if(RESET != dma_flag_get(BSP_ADS1278_CONFIG_DMA,
                                 BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                                 DMA_FLAG_TAE)) {
            error_flags |= 0x04U;
        }
    }
    if(0U != (error_flags & 0x04U)) {
        bsp_ads1278_capture_first_tae();
    }
    if(0U != error_flags) {
        s_ads1278_dma_transaction_error = 1U;
    }

    if(RESET != dma_interrupt_flag_get(BSP_ADS1278_CONFIG_DMA,
                                       BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                                       DMA_INT_FLAG_FTF)) {
        /*
         * Note 19: DMA IRQ优先级高于DRDY IRQ，正常发布期间无需屏蔽EXTI。
         * 保留此窗口到来的DRDY挂起位，待轻量重装完成并退出本ISR后处理。
         */
        dma_interrupt_flag_clear(BSP_ADS1278_CONFIG_DMA,
                                 BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                                 DMA_INT_FLAG_FTF);

        spi_master_transfer_start(BSP_ADS1278_CONFIG_SPI, SPI_TRANS_IDLE);
        completed_index = s_ads1278_dma_write_index;
        publish_frame = ((0U == error_flags) &&
                         (0U == s_ads1278_dma_transaction_error) &&
                         (0U == s_ads1278_dma_discard_frame) &&
                         (0U == s_ads1278_dma_frame_invalid)) ? 1U : 0U;

        /* 中断只发布缓冲；D-Cache失效操作延后到任务复制数据时执行。 */
        if(0U != publish_frame) {
            s_ads1278_dma_complete_index = completed_index;
            s_ads1278_sequence++;
            s_ads1278_dma_has_frame = 1U;
            s_ads1278_diag.phase = BSP_ADS1278_DIAG_PHASE_NONE;
            s_ads1278_diag.byte_index = BSP_ADS1278_FRAME_BYTES;
            s_ads1278_diag.spi_status = SPI_STAT(BSP_ADS1278_CONFIG_SPI);
        } else if(0U != error_flags) {
            s_ads1278_dma_error++;
            bsp_ads1278_count_dma_error(error_flags);
        }

        if(0U != publish_frame) {
            /* 正常帧保持轻量乒乓重装，不影响52.7kSPS连续路径。 */
            bsp_ads1278_dma_arm_lite((uint8_t)(completed_index ^ 1U));
            bsp_ads1278_resume_armed(0U);
        } else if(0U != error_flags) {
            /*
             * DMA硬错误可能留下24位TX/RX FIFO残字，必须由任务执行完整
             * SPI/SYNC边界重建，防止通道发生永久循环移位。
             */
            exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
            exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
            bsp_ads1278_dma_tx_stop();
            bsp_ads1278_dma_rx_stop();
            dma_flag_clear(BSP_ADS1278_CONFIG_DMA,
                           BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                           DMA_FLAG_FEE | DMA_FLAG_SDE | DMA_FLAG_TAE);
            s_ads1278_dma_busy = 0U;
            s_ads1278_dma_armed = 0U;
            s_ads1278_hard_recover_pending = 1U;
        } else {
            /* 普通跨帧/丢弃不复位数字滤波器，轻量重装后追到下一真实边沿。 */
            bsp_ads1278_dma_arm_lite((uint8_t)(completed_index ^ 1U));
            bsp_ads1278_resume_armed(1U);
        }
        return;
    }

    /* 异常中断没有完整帧可发布，结束SPI并重新准备当前缓冲等待下一次DRDY。 */
    if(0U != error_flags) {
        s_ads1278_dma_error++;
        bsp_ads1278_count_dma_error(error_flags);
        exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
        exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
        spi_master_transfer_start(BSP_ADS1278_CONFIG_SPI, SPI_TRANS_IDLE);
        bsp_ads1278_dma_tx_stop();
        bsp_ads1278_dma_rx_stop();
        dma_flag_clear(BSP_ADS1278_CONFIG_DMA,
                       BSP_ADS1278_CONFIG_DMA_RX_CHANNEL,
                       DMA_FLAG_FEE | DMA_FLAG_SDE | DMA_FLAG_TAE);
        s_ads1278_dma_busy = 0U;
        s_ads1278_dma_armed = 0U;
        s_ads1278_hard_recover_pending = 1U;
    }
}

/*!
    \brief      为下一次DRDY下降沿预装一帧DMA请求
*/
uint8_t bsp_ads1278_request_frame(void)
{
    uint32_t primask;
    uint8_t next_index;

    if(0U == s_ads1278_initialized) {
        return 0U;
    }

    primask = __get_PRIMASK();
    __disable_irq();
    if(0U != s_ads1278_dma_busy) {
        if(0U == primask) {
            __enable_irq();
        }
        return 0U;
    }
    if(0U != s_ads1278_dma_armed) {
        /* armed且DRDY已经为低时不会再有下降沿，启动丢弃读取解除死锁。 */
        if(RESET == gpio_input_bit_get(BSP_ADS1278_CONFIG_DRDY_PORT,
                                       BSP_ADS1278_CONFIG_DRDY_PIN)) {
            s_ads1278_dma_frame_invalid = 0U;
            s_ads1278_dma_discard_frame = 1U;
            bsp_ads1278_start_armed_transfer();
            exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
        }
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
     * Note 8: 先使能EXTI、后读取DRDY电平，再决定是否直接启动丢弃帧。
     * 1) 若先读电平再使能，两者之间到来的下降沿会因EXTI尚未使能而被
     *    漏掉：armed=1却永远等不到中断，而ADS1278在数据被读走前一直
     *    保持DRDY#为低，采集会永久死锁。先使能后，该窗口内的边沿要么
     *    置起挂起位由ISR正常启动，要么被下面的电平读取直接捕获，两种
     *    路径都不会漏掉本次转换。
     * 2) 请求时DRDY已经为低，当前固定16字DMA只负责清除旧状态，不会
     *    发布给应用；完成后由恢复状态机判断是否继续丢弃或等待新下降沿。
     */
    exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    exti_interrupt_enable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);

    s_ads1278_dma_discard_frame =
        (RESET == gpio_input_bit_get(BSP_ADS1278_CONFIG_DRDY_PORT,
                                     BSP_ADS1278_CONFIG_DRDY_PIN)) ? 1U : 0U;
    if(0U != s_ads1278_dma_discard_frame) {
        /* DRDY当前已经为低，直接启动丢弃帧，不依赖软件EXTI请求。 */
        bsp_ads1278_start_armed_transfer();
        /*
         * 启动后再次清挂起：若下降沿恰好落在“使能”与“读电平”之间，
         * 该挂起与刚读到的低电平是同一个数据就绪事件，避免ISR随后把
         * “刚启动、尚未搬运”的丢弃帧误判成跨帧。
         */
        exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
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
    uint32_t raw[BSP_ADS1278_SPI_FRAME_COUNT];
    uint32_t channel;
    uint32_t sequence;
    uint32_t sequence_after_copy;
    uint8_t buffer_index;
    uint8_t buffer_index_after_copy;
    uint8_t retry;

    if(NULL == frame) {
        return BSP_ADS1278_ERROR_ARGUMENT;
    }
    if(0U == s_ads1278_initialized) {
        return BSP_ADS1278_ERROR_NOT_INITIALIZED;
    }

    if(0U == s_ads1278_dma_has_frame) {
        return BSP_ADS1278_ERROR_NO_DATA;
    }

    /*
     * Note 12: ADC任务每1ms读取一次最新帧。旧实现用PRIMASK包住Cache失效
     * 和64字节复制，会周期性阻塞优先级2/3的DMA/DRDY并形成毫秒级SCLK
     * 空洞。这里利用乒乓缓冲做无锁快照：复制前后序号和完成缓冲一致才
     * 接受；若ISR在复制期间发布了新帧或开始复用该缓冲，就重新读取。
     */
    for(retry = 0U; retry < 3U; retry++) {
        buffer_index = s_ads1278_dma_complete_index;
        sequence = s_ads1278_sequence;
        __DMB();

        if(sequence == s_ads1278_delivered_sequence) {
            return BSP_ADS1278_ERROR_NO_DATA;
        }

        SCB_InvalidateDCache_by_Addr(s_ads1278_dma_rx[buffer_index],
                                    BSP_ADS1278_DMA_BUFFER_BYTES);
        __DSB();
        for(channel = 0U; channel < BSP_ADS1278_SPI_FRAME_COUNT; channel++) {
            raw[channel] = s_ads1278_dma_rx[buffer_index][channel] & 0x00FFFFFFUL;
        }
        __DMB();
        sequence_after_copy = s_ads1278_sequence;
        buffer_index_after_copy = s_ads1278_dma_complete_index;
        if((sequence == sequence_after_copy) &&
           (buffer_index == buffer_index_after_copy)) {
            break;
        }
    }

    if(retry >= 3U) {
        /* 采样连续抢占复制窗口时留待下一次1ms任务周期读取，不返回半帧。 */
        return BSP_ADS1278_ERROR_NO_DATA;
    }

    for(channel = 0U; channel < BSP_ADS1278_CHANNEL_COUNT; channel++) {
        if(0U != (raw[channel] & 0x00800000UL)) {
            raw[channel] |= 0xFF000000UL;
        }
        frame->channel[channel] = (int32_t)raw[channel];
    }
    frame->sequence = sequence;
    s_ads1278_delivered_sequence = sequence;

    /* 连续模式由DMA完成路径自动预装；应用只消费最近完成的帧。 */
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

uint8_t bsp_ads1278_service(void)
{
    if(0U == s_ads1278_initialized) {
        return 0U;
    }

#if (BSP_ADS1278_CONFIG_GAP_DIAG_ENABLE != 0U)
    /* 在补挂DMA中断或恢复硬件之前留存现场。 */
    bsp_ads1278_gap_probe(BSP_ADS1278_GAP_TASK);
#endif

    /*
     * 任务侧只补挂已经完成的RX DMA中断，不发布帧、不重装通道。即使DRDY
     * 交接中断没有进入，下一次任务轮询也能恢复，避免等待20ms硬恢复。
     */
    if(0U != s_ads1278_dma_busy) {
        return bsp_ads1278_kick_completed_rx_irq();
    }

    if(0U != s_ads1278_dma_armed) {
        /*
         * Note 17: 解锁armed态遗留死锁。空窗现场(2026-08-27，关网络
         * 任务固件)证实错误路径可把armed=1与EXTI屏蔽遗留在同一时刻：
         * DRDY硬件自由跑但边沿不再触发EXTI，armed将永久等待，LA表现
         * 为SCLK全程为零。此处只重挂EXTI、不启动读取：EXTI使能+armed
         * 时目标边沿最迟N×18.96us内必然到达，由ISR按跳帧判决正常启动。
         * 跳帧模式下armed+DRDY低电平是正常等待态，禁止在此启动丢弃读，
         * 否则每1ms一次的service会绕过跳帧判决持续制造读取。
         */
        if(0U == (EXTI_INTEN0 & BSP_ADS1278_CONFIG_DRDY_EXTI_LINE)) {
            exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
            exti_interrupt_enable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
            return 1U;
        }
        return 0U;
    }

    if(0U == s_ads1278_hard_recover_pending) {
        return 0U;
    }

    bsp_ads1278_recover_stalled();
    return 1U;
}

uint8_t bsp_ads1278_get_first_gap(bsp_ads1278_gap_diag_t *diag)
{
#if (BSP_ADS1278_CONFIG_GAP_DIAG_ENABLE != 0U)
    if((NULL == diag) || (2U != s_ads1278_gap_state)) {
        return 0U;
    }
    /* 发布后内容不再修改，任务复制无需关闭中断。 */
    __DMB();
    *diag = s_ads1278_first_gap;
    return 1U;
#else
    (void)diag;
    return 0U;
#endif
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
    diag->dma_fee_count = s_ads1278_dma_fee_count;
    diag->dma_sde_count = s_ads1278_dma_sde_count;
    diag->dma_tae_count = s_ads1278_dma_tae_count;
    diag->tae_snapshot_valid = s_ads1278_tae_snapshot_valid;
    diag->tae_chctl = s_ads1278_tae_chctl;
    diag->tae_chcnt = s_ads1278_tae_chcnt;
    diag->tae_paddr = s_ads1278_tae_paddr;
    diag->tae_maddr = s_ads1278_tae_maddr;
    diag->tae_chfctl = s_ads1278_tae_chfctl;
    diag->tae_dmamux = s_ads1278_tae_dmamux;
    diag->tae_spi_ctl0 = s_ads1278_tae_spi_ctl0;
    diag->tae_spi_cfg0 = s_ads1278_tae_spi_cfg0;
    diag->tae_spi_status = s_ads1278_tae_spi_status;
    diag->tae_spi_cnum = s_ads1278_tae_spi_cnum;
}

/*!
    \brief      强制恢复卡死的SPI/DMA采集事务
    \details    应用任务检测到busy长时间未结束（正常一帧仅约14.22us）时
                调用。函数停止当前DMA与EXTI，完整重新初始化SPI外设以脱离
                未知的会话卡死状态，再按DRDY当前电平重新预装并启动采集。
                被中断的半帧不发布给应用。
*/
void bsp_ads1278_recover_stalled(void)
{
    uint32_t primask;
    uint8_t buffer_index;

    if(0U == s_ads1278_initialized) {
        return;
    }

    primask = __get_PRIMASK();
    __disable_irq();
    exti_interrupt_disable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);

    /* 停止可能仍在等待的DMA通道，并清除全部标志与挂起。 */
    bsp_ads1278_dma_tx_stop();
    bsp_ads1278_dma_rx_stop();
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
    s_ads1278_hard_recover_pending = 0U;
    buffer_index = s_ads1278_dma_write_index;

    /*
     * 卡死后直接重置SPI外设保证下一次会话从干净状态开始。
     * spi_i2s_deinit会同时清掉SPI的DMA请求使能位，必须在spi_init后
     * 恢复，否则RX DMA不会再收到SPI接收请求（全双工模式需DMATEN与
     * DMAREN同时置位，见bsp_ads1278_dma_init）。
     */
    bsp_ads1278_spi_init();
    spi_dma_enable(BSP_ADS1278_CONFIG_SPI, SPI_DMA_RECEIVE);
    spi_dma_enable(BSP_ADS1278_CONFIG_SPI, SPI_DMA_TRANSMIT);
    /* SPI FIFO清空后同步两片数字滤波器，重新定义CH1帧起点。 */
    bsp_ads1278_sync();
    bsp_ads1278_dma_arm(buffer_index);
    s_ads1278_dma_frame_invalid = 0U;
    s_ads1278_dma_discard_frame = 0U;
    exti_interrupt_flag_clear(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    exti_interrupt_enable(BSP_ADS1278_CONFIG_DRDY_EXTI_LINE);
    __DSB();

    if(0U == primask) {
        __enable_irq();
    }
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
