#include "bsp_core_board.h"
#include "bsp_sdram.h"
#include "bsp_code_flash.h"
#include "bsp_data_flash.h"
#include "bsp_led.h"
#include "gd32h7xx_misc.h"

/*
 * 配置固定内存属性。ENET0 DMA描述符和收发缓冲严格采用GD32官方ENET示例
 * 推荐属性；外置SDRAM供CPU采样缓冲使用，设置为可缓存且禁止执行。
 * 若后续DMA直接访问SDRAM，必须维护Cache一致性。
 */
static void bsp_core_board_mpu_config(void)
{
    mpu_region_init_struct mpu_init_struct;

    mpu_region_struct_para_init(&mpu_init_struct);
    ARM_MPU_SetRegion(0U, 0U);

    mpu_init_struct.region_base_address = 0x30000000U;
    /*
     * 区域0：ENET0专用0x30000000~0x30003FFF，共16KB。
     * 必须保持可缓冲、不可缓存、非共享、TEX0，与官方驱动的DMA描述符布局
     * 完全一致。禁止把ENET0/1合并成32KB并配置成TEX1共享内存，避免
     * MAC DMA启动后出现总线属性不匹配和异常访问。
     */
    mpu_init_struct.region_size = MPU_REGION_SIZE_16KB;
    mpu_init_struct.access_permission = MPU_AP_FULL_ACCESS;
    mpu_init_struct.access_bufferable = MPU_ACCESS_BUFFERABLE;
    mpu_init_struct.access_cacheable = MPU_ACCESS_NON_CACHEABLE;
    mpu_init_struct.access_shareable = MPU_ACCESS_NON_SHAREABLE;
    mpu_init_struct.region_number = MPU_REGION_NUMBER0;
    mpu_init_struct.subregion_disable = MPU_SUBREGION_ENABLE;
    mpu_init_struct.instruction_exec = MPU_INSTRUCTION_EXEC_PERMIT;
    mpu_init_struct.tex_type = MPU_TEX_TYPE0;
    mpu_region_config(&mpu_init_struct);
    mpu_region_enable();

    mpu_init_struct.region_base_address = BSP_SDRAM_BASE_ADDRESS;
    mpu_init_struct.region_size = MPU_REGION_SIZE_32MB;
    mpu_init_struct.access_permission = MPU_AP_FULL_ACCESS;
    mpu_init_struct.access_bufferable = MPU_ACCESS_BUFFERABLE;
    mpu_init_struct.access_cacheable = MPU_ACCESS_CACHEABLE;
    mpu_init_struct.access_shareable = MPU_ACCESS_NON_SHAREABLE;
    mpu_init_struct.region_number = MPU_REGION_NUMBER1;
    mpu_init_struct.subregion_disable = MPU_SUBREGION_ENABLE;
    mpu_init_struct.instruction_exec = MPU_INSTRUCTION_EXEC_NOT_PERMIT;
    mpu_init_struct.tex_type = MPU_TEX_TYPE0;
    mpu_region_config(&mpu_init_struct);
    mpu_region_enable();

    ARM_MPU_Enable(MPU_MODE_PRIV_DEFAULT);
}

void bsp_core_board_early_init(void)
{
    /*
     * Note 1: FreeRTOS按4位抢占优先级解释BASEPRI阈值。若保持GD32库首次
     * nvic_irq_enable()自动选择的PRE2_SUB2，ADS1278配置值2/3会被编码为
     * 实际优先级8/12，随后被BASEPRI=5的任务临界区屏蔽，形成约1ms的
     * DRDY正常但SCLK停顿。必须在SysTick、USB和所有外设IRQ配置前固定为
     * 4位抢占、0位子优先级，使DMA=2、DRDY=3始终高于RTOS屏蔽阈值。
     */
    nvic_priority_group_set(NVIC_PRIGROUP_PRE4_SUB0);
    bsp_core_board_mpu_config();
    SCB_EnableICache();
    SCB_EnableDCache();
#if (__FPU_PRESENT == 1) && (__FPU_USED == 1)
    SCB->CPACR |= ((3UL << (10U * 2U)) | (3UL << (11U * 2U)));
    /* CPACR修改后执行同步屏障，确保后续任务首次执行浮点指令时FPU已生效。 */
    __DSB();
    __ISB();
#endif
}

void bsp_core_board_init(void)
{
    bsp_led_init();

#if (BSP_CORE_BOARD_SDRAM_INIT_ENABLE != 0U)
    (void)bsp_sdram_init();
#endif
#if (BSP_CORE_BOARD_CODE_FLASH_INIT_ENABLE != 0U)
    (void)bsp_code_flash_init();
#endif
#if (BSP_CORE_BOARD_DATA_FLASH_INIT_ENABLE != 0U)
    (void)bsp_data_flash_init();
#endif
}
