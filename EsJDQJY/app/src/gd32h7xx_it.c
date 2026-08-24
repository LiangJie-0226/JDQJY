#include "gd32h7xx_it.h"
#include "usb_debug.h"
#include "systick.h"
#include "bsp_led.h"
#include "bsp_ads1278.h"
#include "bsp_amc131m02.h"
#include "bsp_relay_control.h"
#include "bsp_edge_capture.h"
#include "gd32h7xx_enet.h"
#include "gd32h7xx_enet_eval.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

extern xSemaphoreHandle g_rx_semaphore;

void vPortSVCHandler(void);
void xPortPendSVHandler(void);
void xPortSysTickHandler(void);

/*
 * 异常现场保存在普通RAM中，连接Keil调试器暂停后可直接查看该全局变量。
 * CFSR可区分存储、总线和用法错误，BFAR/MMFAR在对应VALID位置位时有效。
 */
typedef struct
{
    volatile uint32_t code;
    volatile uint32_t cfsr;
    volatile uint32_t hfsr;
    volatile uint32_t dfsr;
    volatile uint32_t afsr;
    volatile uint32_t bfar;
    volatile uint32_t mmfar;
    volatile uint32_t icsr;
    volatile uint32_t stacked_r0;
    volatile uint32_t stacked_r1;
    volatile uint32_t stacked_r2;
    volatile uint32_t stacked_r3;
    volatile uint32_t stacked_r12;
    volatile uint32_t stacked_lr;
    volatile uint32_t stacked_pc;
    volatile uint32_t stacked_xpsr;
    volatile uint32_t enet_step;
} app_fault_snapshot_t;

app_fault_snapshot_t g_app_fault_snapshot;

static void fault_delay(uint32_t delay_count)
{
    for(volatile uint32_t i = 0U; i < delay_count; i++) {
        __NOP();
    }
}

static void fault_blink_loop(uint32_t fault_code)
{
    __disable_irq();

    /* CPU异常后不再信任业务状态机，立即强制断开NMOS和K0。 */
    bsp_relay_control_safe_off();
    g_app_fault_snapshot.code = fault_code;
    g_app_fault_snapshot.cfsr = SCB->CFSR;
    g_app_fault_snapshot.hfsr = SCB->HFSR;
    g_app_fault_snapshot.dfsr = SCB->DFSR;
    g_app_fault_snapshot.afsr = SCB->AFSR;
    g_app_fault_snapshot.bfar = SCB->BFAR;
    g_app_fault_snapshot.mmfar = SCB->MMFAR;
    g_app_fault_snapshot.icsr = SCB->ICSR;
    g_app_fault_snapshot.enet_step = g_enet_init_stage;

    bsp_led_run_off();
    while(1) {
        /* 闪fault_code次后长停顿，肉眼即可识别异常类型。 */
        for(uint32_t blink = 0U; blink < fault_code; blink++) {
            bsp_led_error_on();
            fault_delay(18000000U);
            bsp_led_error_off();
            fault_delay(18000000U);
        }
        fault_delay(90000000U);
    }
}

void NMI_Handler(void)
{
    fault_blink_loop(1U);
}

/*
 * Cortex-M异常入栈时，LR bit2决定使用MSP还是PSP。裸函数先取得异常栈帧
 * 地址，再跳到C函数保存PC/LR等现场，避免普通C函数序言改变栈内容。
 */
__attribute__((naked)) void HardFault_Handler(void)
{
    __ASM volatile(
        "TST lr, #4\n"
        "ITE EQ\n"
        "MRSEQ r0, MSP\n"
        "MRSNE r0, PSP\n"
        "B app_hard_fault_capture\n");
}

void app_hard_fault_capture(uint32_t *stacked_registers)
{
    if(NULL != stacked_registers) {
        g_app_fault_snapshot.stacked_r0 = stacked_registers[0U];
        g_app_fault_snapshot.stacked_r1 = stacked_registers[1U];
        g_app_fault_snapshot.stacked_r2 = stacked_registers[2U];
        g_app_fault_snapshot.stacked_r3 = stacked_registers[3U];
        g_app_fault_snapshot.stacked_r12 = stacked_registers[4U];
        g_app_fault_snapshot.stacked_lr = stacked_registers[5U];
        g_app_fault_snapshot.stacked_pc = stacked_registers[6U];
        g_app_fault_snapshot.stacked_xpsr = stacked_registers[7U];
    }
    fault_blink_loop(2U);
}

void MemManage_Handler(void)
{
    fault_blink_loop(3U);
}

void BusFault_Handler(void)
{
    fault_blink_loop(4U);
}

void UsageFault_Handler(void)
{
    fault_blink_loop(5U);
}

void SVC_Handler(void)
{
    vPortSVCHandler();
}

void DebugMon_Handler(void)
{
}

void PendSV_Handler(void)
{
    xPortPendSVHandler();
}

void SysTick_Handler(void)
{
    systick_increment();
    if(xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        xPortSysTickHandler();
    }
}

void USBHS0_IRQHandler(void)
{
    usb_debug_irq_handler();
}

/* PE15/DRDY#下降沿：BSP仅启动已经预装完成的SPI DMA帧。 */
void EXTI10_15_IRQHandler(void)
{
    bsp_ads1278_drdy_irq_handler();
}

/* SPI1 RX使用DMA0_CH3；完整帧发布和乒乓缓冲切换均由BSP完成。 */
void DMA0_Channel3_IRQHandler(void)
{
    bsp_ads1278_dma_rx_irq_handler();
}

/* AMC131M02异步模式入口；开关关闭时BSP处理函数为空操作。 */
void EXTI4_IRQHandler(void)
{
    bsp_amc131m02_drdy_irq_handler();
}

void DMA1_Channel1_IRQHandler(void)
{
    bsp_amc131m02_dma_rx_irq_handler();
}

/* TIMER0捕获CMP2_4、CMP4_1和CMP4_2的固定边沿。 */
void TIMER0_Channel_IRQHandler(void)
{
    bsp_edge_capture_timer_irq_handler(TIMER0);
}

/* TIMER2捕获CMP2_3、CMP3_1、CMP3_3和CMP3_4的固定边沿。 */
void TIMER2_IRQHandler(void)
{
    bsp_edge_capture_timer_irq_handler(TIMER2);
}

/* TIMER4捕获CMP1_2下降沿。 */
void TIMER4_IRQHandler(void)
{
    bsp_edge_capture_timer_irq_handler(TIMER4);
}

/* TIMER7捕获CMP3_2、CMP4_3和PH13线圈诊断边沿。 */
void TIMER7_Channel_IRQHandler(void)
{
    bsp_edge_capture_timer_irq_handler(TIMER7);
}

/* TIMER30捕获CMP2_2和经飞线进入PG7的CMP4_4。 */
void TIMER30_IRQHandler(void)
{
    bsp_edge_capture_timer_irq_handler(TIMER30);
}

/* TIMER41捕获经飞线进入PH6的CMP1_1和CMP1_4。 */
void TIMER41_IRQHandler(void)
{
    bsp_edge_capture_timer_irq_handler(TIMER41);
}

/* TIMER42捕获经飞线进入PH8的CMP1_3和CMP2_1。 */
void TIMER42_IRQHandler(void)
{
    bsp_edge_capture_timer_irq_handler(TIMER42);
}

void ENET0_IRQHandler(void)
{
    BaseType_t x_higher_priority_task_woken = pdFALSE;

    /* 清除 ENET0 DMA 接收/普通中断标志，避免中断风暴。 */
    enet_interrupt_flag_clear(ENET0, ENET_DMA_INT_FLAG_RS_CLR);
    enet_interrupt_flag_clear(ENET0, ENET_DMA_INT_FLAG_NI_CLR);

    /* 只在确实有帧等待接收时才释放信号量（与官网示例逻辑一致）。
       避免无帧时频繁唤醒 netconf_poll 任务，降低 CPU 占用。 */
    if(enet_rxframe_size_get(ENET0) > 1U) {
        if(g_rx_semaphore != NULL) {
            (void)xSemaphoreGiveFromISR(g_rx_semaphore, &x_higher_priority_task_woken);
        }
    }

    portYIELD_FROM_ISR(x_higher_priority_task_woken);
}
