#include "bsp_sdram.h"
#include "gd32h7xx.h"
#include <stddef.h>

/*
 * W9825G6KH-6I 初始化步骤：
 * 1. 配置 EXMC 地址、数据、Bank、时钟和控制信号 GPIO；
 * 2. 配置 13 位行地址、9 位列地址、4 Bank、16 位数据总线及时序参数；
 * 3. 发送 Clock Enable，等待 SDRAM 时钟稳定；
 * 4. 发送 Precharge All，关闭所有已打开的行；
 * 5. 连续执行 8 次 Auto Refresh；
 * 6. 写入模式寄存器（突发长度 1、顺序突发、CAS=3、单次写突发）；
 * 7. 设置周期刷新计数器；
 * 8. 执行带 D-Cache 清理/失效处理的非破坏性自检。
 */

#define BSP_SDRAM_TIMEOUT                 0x0000FFFFUL /* EXMC 忙状态轮询上限。 */
#define BSP_SDRAM_TEST_WORDS              64U         /* 64×4=256 字节自检窗口。 */
#define BSP_SDRAM_REFRESH_COUNT           566U        /* 75MHz SDCLK 下约 7.81us 刷新间隔。 */

/* SDRAM 模式寄存器各字段，最终通过按位或组合为一次 Load Mode 命令。 */
#define SDRAM_MODE_BURST_LENGTH_1         0x0000U
#define SDRAM_MODE_BURST_SEQUENTIAL       0x0000U
#define SDRAM_MODE_CAS_LATENCY_3          0x0030U
#define SDRAM_MODE_STANDARD               0x0000U
#define SDRAM_MODE_WRITE_BURST_SINGLE     0x0200U

/* 仅在 EXMC 初始化和数据自检都成功后置 1。 */
static uint8_t s_sdram_ready;

/*
 * 等待 EXMC SDRAM Device0 离开忙状态。
 * 返回 1 表示控制器可以接收下一条命令，返回 0 表示轮询超时。
 */
static uint8_t bsp_sdram_wait_ready(void)
{
    uint32_t timeout = BSP_SDRAM_TIMEOUT;

    while((RESET != exmc_flag_get(EXMC_SDRAM_DEVICE0, EXMC_SDRAM_FLAG_NREADY)) &&
          (timeout > 0U)) {
        timeout--;
    }
    return (timeout > 0U) ? 1U : 0U;
}

static void bsp_sdram_gpio_init(void)
{
    /* SDRAM 总线分布在 C~H 六组 GPIO，配置引脚前必须全部开启时钟。 */
    rcu_periph_clock_enable(RCU_GPIOC);
    rcu_periph_clock_enable(RCU_GPIOD);
    rcu_periph_clock_enable(RCU_GPIOE);
    rcu_periph_clock_enable(RCU_GPIOF);
    rcu_periph_clock_enable(RCU_GPIOG);
    rcu_periph_clock_enable(RCU_GPIOH);

    /* PC0/EXMC_D12 是特殊复用：使用 AF1，而不是其他 EXMC 引脚常用的 AF12。 */
    gpio_af_set(GPIOC, GPIO_AF_1, GPIO_PIN_0);
    gpio_mode_set(GPIOC, GPIO_MODE_AF, GPIO_PUPD_PULLUP, GPIO_PIN_0);
    gpio_output_options_set(GPIOC, GPIO_OTYPE_PP, GPIO_OSPEED_85MHZ, GPIO_PIN_0);

    /* PD0/1/8/9/10/14/15：D2、D3、D13~D15、D0、D1。 */
    gpio_af_set(GPIOD, GPIO_AF_12, GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_8 |
                GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_14 | GPIO_PIN_15);
    gpio_mode_set(GPIOD, GPIO_MODE_AF, GPIO_PUPD_PULLUP, GPIO_PIN_0 | GPIO_PIN_1 |
                  GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_14 | GPIO_PIN_15);
    gpio_output_options_set(GPIOD, GPIO_OTYPE_PP, GPIO_OSPEED_85MHZ, GPIO_PIN_0 |
                            GPIO_PIN_1 | GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 |
                            GPIO_PIN_14 | GPIO_PIN_15);

    /* PE0/1：NBL0/NBL1；PE7~PE14：D4~D11。 */
    gpio_af_set(GPIOE, GPIO_AF_12, GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_7 |
                GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_11 |
                GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14);
    gpio_mode_set(GPIOE, GPIO_MODE_AF, GPIO_PUPD_PULLUP, GPIO_PIN_0 | GPIO_PIN_1 |
                  GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 |
                  GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14);
    gpio_output_options_set(GPIOE, GPIO_OTYPE_PP, GPIO_OSPEED_85MHZ, GPIO_PIN_0 |
                            GPIO_PIN_1 | GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9 |
                            GPIO_PIN_10 | GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13 |
                            GPIO_PIN_14);

    /* PF0~PF5、PF12~PF15：A0~A9；PF11：SDNRAS。 */
    gpio_af_set(GPIOF, GPIO_AF_12, GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 |
                GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_11 |
                GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15);
    gpio_mode_set(GPIOF, GPIO_MODE_AF, GPIO_PUPD_PULLUP, GPIO_PIN_0 | GPIO_PIN_1 |
                  GPIO_PIN_2 | GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5 |
                  GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 |
                  GPIO_PIN_15);
    gpio_output_options_set(GPIOF, GPIO_OTYPE_PP, GPIO_OSPEED_85MHZ, GPIO_PIN_0 |
                            GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3 | GPIO_PIN_4 |
                            GPIO_PIN_5 | GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13 |
                            GPIO_PIN_14 | GPIO_PIN_15);

    /* PG0~PG2：A10~A12；PG4/5：BA0/BA1；PG8：SDCLK；PG15：SDNCAS。 */
    gpio_af_set(GPIOG, GPIO_AF_12, GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 |
                GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_8 | GPIO_PIN_15);
    gpio_mode_set(GPIOG, GPIO_MODE_AF, GPIO_PUPD_PULLUP, GPIO_PIN_0 | GPIO_PIN_1 |
                  GPIO_PIN_2 | GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_8 | GPIO_PIN_15);
    gpio_output_options_set(GPIOG, GPIO_OTYPE_PP, GPIO_OSPEED_85MHZ, GPIO_PIN_0 |
                            GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_4 | GPIO_PIN_5 |
                            GPIO_PIN_8 | GPIO_PIN_15);

    /* EXMC Device0 控制线：PH2=SDCKE0、PH3=SDNE0、PH5=SDNWE。 */
    gpio_af_set(GPIOH, GPIO_AF_12, GPIO_PIN_2 | GPIO_PIN_3 | GPIO_PIN_5);
    gpio_mode_set(GPIOH, GPIO_MODE_AF, GPIO_PUPD_PULLUP,
                  GPIO_PIN_2 | GPIO_PIN_3 | GPIO_PIN_5);
    gpio_output_options_set(GPIOH, GPIO_OTYPE_PP, GPIO_OSPEED_85MHZ,
                            GPIO_PIN_2 | GPIO_PIN_3 | GPIO_PIN_5);
}

/*
 * 向 SDRAM Device0 发送一条初始化命令。
 * command：Clock Enable、Precharge All、Auto Refresh 或 Load Mode Register。
 * refresh_number：Auto Refresh 命令需要连续执行的刷新次数。
 * mode：仅 Load Mode Register 使用，其余命令传 0。
 */
static bsp_sdram_status_t bsp_sdram_send_command(uint32_t command,
                                                  uint32_t refresh_number,
                                                  uint32_t mode)
{
    exmc_sdram_command_parameter_struct command_config;

    if(0U == bsp_sdram_wait_ready()) {
        return BSP_SDRAM_ERROR_TIMEOUT;
    }
    command_config.command = command;
    command_config.bank_select = EXMC_SDRAM_DEVICE0_SELECT;
    command_config.auto_refresh_number = refresh_number;
    command_config.mode_register_content = mode;
    exmc_sdram_command_config(&command_config);
    return BSP_SDRAM_OK;
}

bsp_sdram_status_t bsp_sdram_init(void)
{
    exmc_sdram_parameter_struct config;
    exmc_sdram_timing_parameter_struct timing;
    bsp_sdram_status_t status;
    volatile uint32_t delay;
    uint32_t mode;

    /* 初始化开始即清除就绪标志，避免失败后业务层继续访问无效地址。 */
    s_sdram_ready = 0U;
    rcu_periph_clock_enable(RCU_EXMC);
    bsp_sdram_gpio_init();

    /*
     * 时序字段的单位都是 SDCLK 周期。当前使用较保守的参数，优先保证
     * 首版硬件稳定；实板通过长时间内存压力测试后可再评估是否提速。
     */
    exmc_sdram_struct_para_init(&config);
    timing.load_mode_register_delay = 2U;
    timing.exit_selfrefresh_delay = 12U;
    timing.row_address_select_delay = 8U;
    timing.auto_refresh_delay = 11U;
    timing.write_recovery_delay = 2U;
    timing.row_precharge_delay = 4U;
    timing.row_to_column_delay = 4U;

    /* W9825G6KH 组织方式：8192 行 × 512 列 × 4 Bank × 16bit。 */
    config.sdram_device = EXMC_SDRAM_DEVICE0;
    config.column_address_width = EXMC_SDRAM_COW_ADDRESS_9;
    config.row_address_width = EXMC_SDRAM_ROW_ADDRESS_13;
    config.data_width = EXMC_SDRAM_DATABUS_WIDTH_16B;
    config.internal_bank_number = EXMC_SDRAM_4_INTER_BANK;
    config.cas_latency = EXMC_CAS_LATENCY_3_SDCLK;
    config.write_protection = DISABLE;
    /* CK_EXMC=300MHz，四分频后 SDCLK=75MHz，低于 -6 等级器件的最高频率。 */
    config.sdclock_config = EXMC_SDCLK_PERIODS_4_CK_EXMC;
    config.burst_read_switch = ENABLE;
    config.pipeline_read_delay = EXMC_PIPELINE_DELAY_1_CK_EXMC;
    config.timing = &timing;
    exmc_sdram_init(&config);

    /* 步骤1：使 CKE 有效，让 SDRAM 接收并锁定外部时钟。 */
    status = bsp_sdram_send_command(EXMC_SDRAM_CLOCK_ENABLE,
                                    EXMC_SDRAM_AUTO_REFLESH_1_SDCLK, 0U);
    if(BSP_SDRAM_OK != status) {
        return status;
    }
    /* Clock Enable 后必须等待器件内部电源和时钟稳定。 */
    for(delay = 0U; delay < 600000U; delay++) {
        __NOP();
    }
    /* 步骤2：预充电所有 Bank，使所有行进入关闭状态。 */
    status = bsp_sdram_send_command(EXMC_SDRAM_PRECHARGE_ALL,
                                    EXMC_SDRAM_AUTO_REFLESH_1_SDCLK, 0U);
    if(BSP_SDRAM_OK != status) {
        return status;
    }
    /* 步骤3：执行器件要求的 8 次初始化自动刷新。 */
    status = bsp_sdram_send_command(EXMC_SDRAM_AUTO_REFRESH,
                                    EXMC_SDRAM_AUTO_REFLESH_8_SDCLK, 0U);
    if(BSP_SDRAM_OK != status) {
        return status;
    }

    /* 步骤4：组装并写入 SDRAM 模式寄存器。 */
    mode = SDRAM_MODE_BURST_LENGTH_1 | SDRAM_MODE_BURST_SEQUENTIAL |
           SDRAM_MODE_CAS_LATENCY_3 | SDRAM_MODE_STANDARD |
           SDRAM_MODE_WRITE_BURST_SINGLE;
    status = bsp_sdram_send_command(EXMC_SDRAM_LOAD_MODE_REGISTER,
                                    EXMC_SDRAM_AUTO_REFLESH_1_SDCLK, mode);
    if(BSP_SDRAM_OK != status) {
        return status;
    }
    /* 步骤5：启动正常运行期间的周期刷新，防止存储单元电荷丢失。 */
    exmc_sdram_refresh_count_set(BSP_SDRAM_REFRESH_COUNT);
    if(0U == bsp_sdram_wait_ready()) {
        return BSP_SDRAM_ERROR_TIMEOUT;
    }

    /* 先临时标记为可访问，自检函数才允许读写映射区；失败时会重新清零。 */
    s_sdram_ready = 1U;
    return bsp_sdram_self_test();
}

/*
 * 非破坏性快速自检：
 * - 仅检测映射起始处的 256 字节，不代表已经覆盖全部 32MB；
 * - 写入前保存原内容，验证结束后无论成功或失败都恢复；
 * - 测试图样同时包含固定模式和随地址变化的位，可发现常见数据线/地址线问题；
 * - SDRAM MPU 区域可缓存，因此必须 Clean 后再 Invalidate，确保回读真正来自
 *   外部 SDRAM，而不是直接命中 Cortex-M7 D-Cache。
 */
bsp_sdram_status_t bsp_sdram_self_test(void)
{
    volatile uint32_t *memory = (volatile uint32_t *)BSP_SDRAM_BASE_ADDRESS;
    uint32_t backup[BSP_SDRAM_TEST_WORDS];
    uint32_t index;
    uint32_t expected;
    bsp_sdram_status_t status = BSP_SDRAM_OK;

    if(0U == s_sdram_ready) {
        return BSP_SDRAM_ERROR_TEST;
    }
    /* 先备份原始内容，再写入随索引变化的测试图样。 */
    for(index = 0U; index < BSP_SDRAM_TEST_WORDS; index++) {
        backup[index] = memory[index];
        memory[index] = 0xA5A50000UL ^ (index * 0x01010101UL);
    }
    /* 把脏 Cache Line 写回 SDRAM，再失效 Cache，强制下一次读取走 EXMC 总线。 */
    SCB_CleanDCache_by_Addr((uint32_t *)memory, BSP_SDRAM_TEST_WORDS * sizeof(uint32_t));
    SCB_InvalidateDCache_by_Addr((uint32_t *)memory, BSP_SDRAM_TEST_WORDS * sizeof(uint32_t));

    /* 逐字比较，只要一个字不匹配就记录测试失败。 */
    for(index = 0U; index < BSP_SDRAM_TEST_WORDS; index++) {
        expected = 0xA5A50000UL ^ (index * 0x01010101UL);
        if(memory[index] != expected) {
            status = BSP_SDRAM_ERROR_TEST;
            break;
        }
    }
    /* 恢复备份内容，并将恢复结果从 D-Cache 写回外部 SDRAM。 */
    for(index = 0U; index < BSP_SDRAM_TEST_WORDS; index++) {
        memory[index] = backup[index];
    }
    SCB_CleanDCache_by_Addr((uint32_t *)memory, BSP_SDRAM_TEST_WORDS * sizeof(uint32_t));
    if(BSP_SDRAM_OK != status) {
        s_sdram_ready = 0U;
    }
    return status;
}

uint8_t bsp_sdram_ready(void)
{
    return s_sdram_ready;
}

void *bsp_sdram_address(uint32_t offset)
{
    /*
     * 只做边界与就绪检查，不做动态分配。多个业务模块共享 SDRAM 时必须由
     * 上层统一制定互不重叠的地址分区，不能各自从 offset=0 开始使用。
     */
    if((0U == s_sdram_ready) || (offset >= BSP_SDRAM_SIZE_BYTES)) {
        return NULL;
    }
    return (void *)(BSP_SDRAM_BASE_ADDRESS + offset);
}
