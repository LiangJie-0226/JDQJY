#include "app_task.h"
#include "app_net.h"
#include "app_adc_buffer.h"
#include "app_storage.h"
#include "app_coil_measure.h"
#include "app_relay_test.h"
#include "app_network_config.h"
#include "app_waveform.h"
#include "app_waveform_net.h"
#include "bsp_ads1278.h"
#include "bsp_amc131m02.h"
#include "bsp_sdram.h"
#include "bsp_code_flash.h"
#include "bsp_data_flash.h"
#include "bsp_led.h"
#include "bsp_relay_control.h"
#include "usb_debug.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdio.h>

static void app_led_task(void *argument);
static void app_usb_task(void *argument);
static void app_net_task(void *argument);
static const char *app_storage_status_text(app_storage_status_t status);

/* 任务创建失败位图：各位分别对应LED、USB、网络和ADC测试任务。 */
#define APP_TASK_CREATE_ERROR_LED                (1UL << 0U)
#define APP_TASK_CREATE_ERROR_USB                (1UL << 1U)
#define APP_TASK_CREATE_ERROR_NET                (1UL << 2U)
#define APP_TASK_CREATE_ERROR_ADC                (1UL << 3U)
#define APP_TASK_CREATE_ERROR_AMC131M02          (1UL << 4U)
#define APP_TASK_CREATE_ERROR_RELAY_TEST         (1UL << 5U)
#define APP_TASK_CREATE_ERROR_WAVEFORM          (1UL << 6U)

static uint32_t s_task_create_error_mask;
static size_t s_task_create_free_heap;
/** @brief 运行灯任务累计执行次数；只用于判断FreeRTOS调度是否仍在运行。 */
static volatile uint32_t s_led_heartbeat_count;
static void app_ads1278_task(void *argument);
static void app_amc131m02_task(void *argument);
#if ((APP_TASK_ADS1278_LOG_ENABLE != 0U) && \
     (APP_TASK_ADS1278_CHANNEL_LOG_ENABLE != 0U))
static void app_ads1278_log_channels(const bsp_ads1278_frame_t *frame);
#endif

/*
 * 将存储管理层状态码转换为便于现场调试的中文说明。
 * 日志同时保留数值状态码，便于根据枚举值和代码路径进一步定位故障。
 */
static const char *app_storage_status_text(app_storage_status_t status)
{
    switch(status) {
    case APP_STORAGE_OK:
        return "正常";
    case APP_STORAGE_ERROR_ARGUMENT:
        return "参数错误";
    case APP_STORAGE_ERROR_NOT_READY:
        return "设备或管理层未就绪";
    case APP_STORAGE_ERROR_MUTEX:
        return "互斥锁失败";
    case APP_STORAGE_ERROR_RANGE:
        return "数据超出分区范围";
    case APP_STORAGE_ERROR_ERASE:
        return "扇区擦除失败";
    case APP_STORAGE_ERROR_WRITE:
        return "数据写入失败";
    case APP_STORAGE_ERROR_READ:
        return "数据读取失败";
    case APP_STORAGE_ERROR_CRC:
        return "CRC校验失败";
    case APP_STORAGE_ERROR_FORMAT:
        return "记录格式无效";
    case APP_STORAGE_ERROR_BUFFER:
        return "SDRAM采样缓冲不可用";
    default:
        return "未知错误";
    }
}

/* 创建系统任务：这里仅负责把各功能任务启动起来，不写具体业务逻辑。 */
void app_tasks_create(void)
{
    BaseType_t create_status;
    uint8_t relay_test_ready;

    s_task_create_error_mask = 0U;

    /*
     * 产品功能任务创建前先把PG10(K0)和PG9(NMOS)配置为安全低电平。
     * 继电器控制属于功能板资源，因此不放入可跨项目复用的核心板初始化。
     */
    bsp_relay_control_init();

    /*
     * 在调度器启动前建立SDRAM环形缓冲、Flash互斥锁并执行保留扇区自检。
     * 初始化失败不阻断USB任务，确保仍可通过启动日志看到具体状态。
     */
    (void)app_storage_init();
    relay_test_ready = app_relay_test_init();
    if(relay_test_ready == 0U) {
        s_task_create_error_mask |= APP_TASK_CREATE_ERROR_RELAY_TEST;
        bsp_led_error_on();
    }

    /* ADS1278单任务联调：暂不创建LED任务，排除周期唤醒对采样时序的影响。 */
    create_status = xTaskCreate(app_led_task, "led_task", APP_TASK_LED_STACK_SIZE, NULL, APP_TASK_LED_PRIORITY, NULL);
    if(create_status != pdPASS) {
        s_task_create_error_mask |= APP_TASK_CREATE_ERROR_LED;
        bsp_led_error_on();
    }

    /* 三种继电器试验在独立任务执行，任何业务延时都不会阻塞网络和USB。 */
    if(relay_test_ready != 0U) {
        create_status = xTaskCreate(app_relay_test_task,
                                    "relay_test",
                                    APP_TASK_RELAY_TEST_STACK_SIZE,
                                    NULL,
                                    APP_TASK_RELAY_TEST_PRIORITY,
                                    NULL);
        if(create_status != pdPASS) {
            s_task_create_error_mask |= APP_TASK_CREATE_ERROR_RELAY_TEST;
            bsp_led_error_on();
        }
    }

    /* ADS1278单任务联调：暂不创建USB轮询任务，烧录后以逻辑分析仪为准。 */
    create_status = xTaskCreate(app_usb_task, "usb_task", APP_TASK_USB_STACK_SIZE, NULL, APP_TASK_USB_PRIORITY, NULL);
    if(create_status != pdPASS) {
        s_task_create_error_mask |= APP_TASK_CREATE_ERROR_USB;
        bsp_led_error_on();
    }

    /* ENET/lwIP轮询任务；TCP客户端由运行时开关独立控制。 */
    create_status = xTaskCreate(app_net_task, "net_task", APP_TASK_NET_STACK_SIZE, NULL, APP_TASK_NET_PRIORITY, NULL);
    if(create_status != pdPASS) {
        s_task_create_error_mask |= APP_TASK_CREATE_ERROR_NET;
        bsp_led_error_on();
    }

    /* ADS1278高速16通道采集任务。 */
    create_status = xTaskCreate(app_ads1278_task,
                                "ads1278",
                                APP_TASK_ADS1278_STACK_SIZE,
                                NULL,
                                APP_TASK_ADS1278_PRIORITY,
                                NULL);
    if(create_status != pdPASS) {
        s_task_create_error_mask |= APP_TASK_CREATE_ERROR_ADC;
        bsp_led_error_on();
    }

    /* AMC131M02隔离双通道线圈监测任务。 */
    create_status = xTaskCreate(app_amc131m02_task,
                                "amc131m02",
                                APP_TASK_AMC131M02_STACK_SIZE,
                                NULL,
                                APP_TASK_AMC131M02_PRIORITY,
                                NULL);
    if(create_status != pdPASS) {
        s_task_create_error_mask |= APP_TASK_CREATE_ERROR_AMC131M02;
        bsp_led_error_on();
    }

    /*
     * 16路波形校准：命令队列先行创建（网络分流器依赖），任务默认静默，
     * 仅0x08命令开启上送；试验忙时自动暂停，不影响既有采样与试验。
     */
    if(app_waveform_net_init() != 0U) {
        create_status = xTaskCreate(app_waveform_task,
                                    "waveform",
                                    APP_TASK_WAVEFORM_STACK_SIZE,
                                    NULL,
                                    APP_TASK_WAVEFORM_PRIORITY,
                                    NULL);
        if(create_status != pdPASS) {
            s_task_create_error_mask |= APP_TASK_CREATE_ERROR_WAVEFORM;
            bsp_led_error_on();
        }
    } else {
        s_task_create_error_mask |= APP_TASK_CREATE_ERROR_WAVEFORM;
        bsp_led_error_on();
    }

    /* 维护任务最后创建，优先保障原有采样、通信和试验任务。 */
    app_network_config_init();
    /* 在调度器启动前保存剩余堆空间，供USB启动日志判断任务是否因内存不足失败。 */
    s_task_create_free_heap = xPortGetFreeHeapSize();
    if(0U == s_task_create_error_mask) {
        bsp_led_error_off();
    }

}

/* LED 心跳任务：用于观察系统调度是否正常运行。 */
static void app_led_task(void *argument)
{
    TickType_t last_wake = xTaskGetTickCount();
    (void)argument;

    while(1) {
        bsp_led_run_toggle();
        s_led_heartbeat_count++;
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(APP_TASK_LED_BLINK_PERIOD_MS));
    }
}

/* USB 调试任务：周期性处理 USB CDC 收发和调试输出。 */
static void app_usb_task(void *argument)
{
    /*
     * ready_text 只在任务启动时格式化一次。除 USB CDC 就绪提示外，同时报告：
     * - SDRAM 是否通过初始化和非破坏性读写自检；
     * - Code/Data Flash 实际 JEDEC ID 以及是否与预期型号一致。
     * 该输出只读状态，不会触发 Flash 写入或擦除。
     */
    static char ready_text[512];
    uint8_t ready_reported = 0U;
    int ready_length;
    app_storage_status_t self_test_status;
#if (APP_TASK_SCHEDULER_DIAGNOSTIC_ENABLE != 0U)
    TickType_t last_diagnostic_tick = 0U;
    uint32_t last_led_count = 0U;
    static char diagnostic_text[192];
#endif
    (void)argument;

    self_test_status = app_storage_boot_self_test_status();
    ready_length = snprintf(ready_text,
                            sizeof(ready_text),
                            "\r\n[USB虚拟串口] PB14-DM PB15-DP 已就绪\r\n"
                            "[ADC] 4秒后启动ADS1278采样与SDRAM环形缓冲\r\n"
                            "[隔离ADC] 8.5秒后启动AMC131M02线圈监测\r\n"
                            "[存储] SDRAM=%s 代码Flash=0x%06lX(%s) 数据Flash=0x%06lX(%s)\r\n"
                            "[存储] 启动自检=%d（%s） 管理层=%s ADC缓冲=%lu/%lu帧\r\n"
                            "[系统] 任务创建错误位图=0x%02lX，剩余FreeRTOS堆=%lu字节"
                            "（位0=运行灯 位1=USB 位2=网络 位3=ADS1278 位4=AMC131M02 位5=试验任务）\r\n",
                            (0U != bsp_sdram_ready()) ? "正常" : "异常",
                            (unsigned long)bsp_code_flash_jedec_id(),
                            (0U != bsp_code_flash_ready()) ? "正常" : "异常",
                            (unsigned long)bsp_data_flash_jedec_id(),
                            (0U != bsp_data_flash_ready()) ? "正常" : "异常",
                            (int)self_test_status,
                            app_storage_status_text(self_test_status),
                            (0U != app_storage_ready()) ? "就绪" : "未就绪",
                            (unsigned long)app_adc_buffer_count(),
                            (unsigned long)app_adc_buffer_capacity(),
                            (unsigned long)s_task_create_error_mask,
                            (unsigned long)s_task_create_free_heap);

    while(1) {
        usb_debug_poll();
        /* USB 枚举完成且整条消息成功进入发送缓冲后，才标记为已经上报。 */
        if((ready_reported == 0U) && (usb_debug_ready() != 0U) &&
           (ready_length > 0) && ((uint32_t)ready_length < sizeof(ready_text))) {
            if(usb_debug_write((const uint8_t *)ready_text, (uint16_t)ready_length) ==
               (uint16_t)ready_length) {
                ready_reported = 1U;
            }
        }
#if (APP_TASK_SCHEDULER_DIAGNOSTIC_ENABLE != 0U)
        /*
         * Note 1: 该日志是临时上板定位关卡。若日志持续且增量约为4，调度器和
         * 运行灯任务正常，应继续检查PD6外部电路；2.5秒对应5次翻转，因此
         * 连续日志中的PD6电平也应交替。若日志停止，则定位为系统
         * tick、中断或高优先级任务阻塞，而不是AMC测量值换算问题。
         */
        if((ready_reported != 0U) &&
           ((xTaskGetTickCount() - last_diagnostic_tick) >=
            pdMS_TO_TICKS(APP_TASK_SCHEDULER_DIAGNOSTIC_PERIOD_MS))) {
            uint32_t current_led_count = s_led_heartbeat_count;
            bsp_amc131m02_health_t amc_health;
            int diagnostic_length;

            bsp_amc131m02_get_health(&amc_health);
            diagnostic_length = snprintf(
                diagnostic_text, sizeof(diagnostic_text),
                "[系统诊断] tick=%lu 运行灯计数=%lu 增量=%lu PD6=%u "
                "AMC样本序号=%lu\r\n",
                (unsigned long)xTaskGetTickCount(),
                (unsigned long)current_led_count,
                (unsigned long)(current_led_count - last_led_count),
                (unsigned int)bsp_led_run_level(),
                (unsigned long)amc_health.latest_sequence);
            if(diagnostic_length > 0) {
                (void)usb_debug_write(
                    (const uint8_t *)diagnostic_text,
                    (uint16_t)(((uint32_t)diagnostic_length < sizeof(diagnostic_text)) ?
                    (uint32_t)diagnostic_length : (sizeof(diagnostic_text) - 1U)));
            }
            last_led_count = current_led_count;
            last_diagnostic_tick = xTaskGetTickCount();
        }
#endif
        vTaskDelay(pdMS_TO_TICKS(APP_TASK_USB_POLL_PERIOD_MS));
    }
}

/*
 * 网络任务固定运行完整网络服务：app_net_init()依次建立ENET、lwIP网络接口、
 * TCP客户端和发送队列；app_net_poll()负责轮询收包、链路维护和TCP自动重连。
 * 当前ENET硬件中断仍关闭，所有网络操作集中在本任务中以轮询方式执行。
 */
static void app_net_task(void *argument)
{
#if (APP_LOG_NET_ENABLE != 0U)
    static const char init_failed_text[] =
        "[网络] 初始化失败，网络任务已停止；USB和运行灯继续工作\r\n";
#endif
    (void)argument;

    /* 等待系统外设和协议栈先稳定，再启动网络服务。 */
    vTaskDelay(pdMS_TO_TICKS(APP_TASK_NET_START_DELAY_MS));

    /*
     * 初始化失败后立即删除本任务，禁止继续轮询未初始化的netif和DMA描述符。
     * 网络故障不会主动点亮系统错误灯，USB和运行灯仍可继续用于诊断。
     */
    if(app_net_init() == 0U) {
#if (APP_LOG_NET_ENABLE != 0U)
        (void)usb_debug_write((const uint8_t *)init_failed_text,
                              (uint16_t)(sizeof(init_failed_text) - 1U));
#endif
        vTaskDelete(NULL);
        return;
    }

    while(1) {
        /* 轮询ENET/lwIP和TCP客户端；基础联调阶段不主动发送业务数据。 */
        app_net_poll();
        vTaskDelay(pdMS_TO_TICKS(APP_TASK_NET_POLL_PERIOD_MS));
    }
}

#if ((APP_TASK_ADS1278_LOG_ENABLE != 0U) && \
     (APP_TASK_ADS1278_CHANNEL_LOG_ENABLE != 0U))
/**
 * @brief 将ADS1278一帧16通道码值转换为mV并输出到USB虚拟串口。
 *
 * 该方法只负责上板诊断显示，不参与SDRAM缓存、接触电阻或试验指标计算。
 * 使用整数微伏格式化为三位小数，避免在嵌入式printf中启用浮点格式支持。
 *
 * @param frame ADS1278最新完整帧，包含CH01至CH16的24位有符号码值。
 */
static void app_ads1278_log_channels(const bsp_ads1278_frame_t *frame)
{
    static char line[512];
    size_t offset;
    uint32_t channel_index;

    if(NULL == frame) {
        return;
    }

    offset = (size_t)snprintf(line,
                              sizeof(line),
                              "[ADS1278] 帧=%lu",
                              (unsigned long)frame->sequence);
    if(offset >= sizeof(line)) {
        return;
    }

    for(channel_index = 0U; channel_index < BSP_ADS1278_CHANNEL_COUNT;
        ++channel_index) {
        int32_t voltage_uv;
        uint64_t absolute_uv;
        const char *sign;
        int append_length;

        voltage_uv = bsp_ads1278_code_to_uv(frame->channel[channel_index]);
        sign = (voltage_uv < 0) ? "-" : "";
        absolute_uv = (voltage_uv < 0) ?
                      (uint64_t)(-(int64_t)voltage_uv) :
                      (uint64_t)voltage_uv;

        append_length = snprintf(&line[offset],
                                 sizeof(line) - offset,
                                 " CH%02lu=%s%lu.%03lumV",
                                 (unsigned long)(channel_index + 1U),
                                 sign,
                                 (unsigned long)(absolute_uv / 1000ULL),
                                 (unsigned long)(absolute_uv % 1000ULL));
        if((append_length <= 0) ||
           ((size_t)append_length >= (sizeof(line) - offset))) {
            return;
        }
        offset += (size_t)append_length;
    }

    if((offset + 2U) >= sizeof(line)) {
        return;
    }
    line[offset++] = '\r';
    line[offset++] = '\n';
    line[offset] = '\0';
    (void)usb_debug_write((const uint8_t *)line, (uint16_t)offset);
}
#endif

/**
 * @brief ADS1278产品采样任务。
 *
 * 任务按固定周期读取双片ADS1278菊花链产生的16通道完整帧，并将新帧写入
 * SDRAM环形缓冲。串口日志统一由APP_TASK_ADS1278_LOG_ENABLE控制，关闭时
 * 采样、看门狗恢复与SDRAM缓存不受影响；日志周期独立于采样周期，避免USB
 * 输出占用每一帧的采样任务时间。
 *
 * @param argument FreeRTOS任务参数，当前未使用。
 */
#if ((APP_TASK_ADS1278_LOG_ENABLE != 0U) && \
     (BSP_ADS1278_CONFIG_GAP_DIAG_ENABLE != 0U))
/* Note 2: 仅任务输出冻结现场；每轮最多写一行，USB队列满时续传而不阻塞。 */
static void app_ads1278_log_first_gap(void)
{
    static bsp_ads1278_gap_diag_t gap;
    static char gap_line[288];
    static uint8_t captured;
    static uint8_t phase;
    static uint16_t length;
    static uint16_t offset;
    int formatted;

    if(phase >= 4U) {
        return;
    }
    if(0U == captured) {
        if(0U == bsp_ads1278_get_first_gap(&gap)) {
            return;
        }
        captured = 1U;
    }
    if(0U == length) {
        switch(phase) {
        case 0U:
            formatted = snprintf(gap_line, sizeof(gap_line),
                "[ADS1278][空窗首现场] src=%lu gap=%luus rxirq_age=%luus "
                "irq_n=%lu start=%lu seq=%lu cross=%lu changed=%lu\r\n",
                (unsigned long)gap.source,
                (unsigned long)(gap.since_start_cycles / gap.cycles_per_us),
                (unsigned long)((0U != gap.rx_irq_count) ?
                    gap.since_rx_irq_cycles / gap.cycles_per_us : 0U),
                (unsigned long)gap.rx_irq_count,
                (unsigned long)gap.start_count, (unsigned long)gap.sequence,
                (unsigned long)gap.overrun_count, (unsigned long)gap.changed);
            break;
        case 1U:
            formatted = snprintf(gap_line, sizeof(gap_line),
                "[ADS1278][空窗状态] busy=%lu armed=%lu invalid=%lu discard=%lu "
                "hard=%lu DRDY=%lu RX=%lu TX=%lu\r\n",
                (unsigned long)gap.busy, (unsigned long)gap.armed,
                (unsigned long)gap.invalid, (unsigned long)gap.discard,
                (unsigned long)gap.hard_pending, (unsigned long)gap.drdy_level,
                (unsigned long)gap.rx_remaining, (unsigned long)gap.tx_remaining);
            break;
        case 2U:
            formatted = snprintf(gap_line, sizeof(gap_line),
                "[ADS1278][空窗硬件] RXCTL=%08lX TXCTL=%08lX DMA0_INTF0=%08lX "
                "SPI=%08lX CTL0=%08lX CNUM=%lu\r\n",
                (unsigned long)gap.rx_ctl, (unsigned long)gap.tx_ctl,
                (unsigned long)gap.dma_intf0, (unsigned long)gap.spi_status,
                (unsigned long)gap.spi_ctl0, (unsigned long)gap.spi_cnum);
            break;
        default:
            formatted = snprintf(gap_line, sizeof(gap_line),
                "[ADS1278][空窗中断] EXTI15_EN=%lu PD=%lu NVIC_EN=%lX "
                "PEND=%lX ACTIVE=%lX PRIMASK=%lu BASEPRI=%02lX IPSR=%lu\r\n",
                (unsigned long)gap.exti_enable, (unsigned long)gap.exti_pending,
                (unsigned long)gap.nvic_enable, (unsigned long)gap.nvic_pending,
                (unsigned long)gap.nvic_active, (unsigned long)gap.primask,
                (unsigned long)gap.basepri, (unsigned long)gap.ipsr);
            break;
        }
        if(formatted <= 0) {
            return;
        }
        length = ((uint32_t)formatted < sizeof(gap_line)) ?
                 (uint16_t)formatted : (uint16_t)(sizeof(gap_line) - 1U);
    }
    offset += usb_debug_write((const uint8_t *)&gap_line[offset], length - offset);
    if(offset == length) {
        length = 0U;
        offset = 0U;
        phase++;
    }
}
#endif

static void app_ads1278_task(void *argument)
{
    bsp_ads1278_frame_t frame;
    bsp_ads1278_status_t status;
#if (APP_TASK_ADS1278_LOG_ENABLE != 0U)
    static char line[288];
    int length;
    uint16_t write_length;
#endif
    TickType_t now;
#if ((APP_TASK_ADS1278_LOG_ENABLE != 0U) && \
     (APP_TASK_ADS1278_CHANNEL_LOG_ENABLE != 0U))
    TickType_t last_channel_log_tick = 0U;
#endif
#if ((APP_TASK_ADS1278_LOG_ENABLE != 0U) && \
     (APP_TASK_ADS1278_OVERRUN_LOG_ENABLE != 0U))
    TickType_t last_overrun_log_tick = 0U;
#endif
    TickType_t busy_no_progress_tick = 0U;
    TickType_t last_recover_tick = 0U;
    uint32_t last_sequence = 0U;
#if ((APP_TASK_ADS1278_LOG_ENABLE != 0U) && \
     (APP_TASK_ADS1278_OVERRUN_LOG_ENABLE != 0U))
    uint32_t last_logged_overrun = 0U;
    uint32_t last_overrun_sequence = 0U;
#endif
#if (APP_TASK_ADS1278_LOG_ENABLE != 0U)
    uint8_t tae_snapshot_logged = 0U;
#endif
    uint32_t last_busy_start_count = 0U;
    uint32_t last_busy_rx_remaining = 0U;
    uint32_t last_busy_tx_remaining = 0U;

    (void)argument;
    /* 先让ENET/lwIP建立稳定链路，再启动ADC时钟和采样。 */
    vTaskDelay(pdMS_TO_TICKS(4000U));

    /*
     * ADS1278是产品功能外设，只在ADC任务真正启动时初始化。
     * 这样可以保证网络单模块联调时不会提前改变SPI1、PLL2和ADC GPIO，
     * 也避免ADC任务未创建时仍保留隐式硬件副作用。
     */
    status = bsp_ads1278_init();
    if(BSP_ADS1278_OK != status) {
#if (APP_TASK_ADS1278_LOG_ENABLE != 0U)
        length = snprintf(line,
                          sizeof(line),
                          "[ADS1278] 初始化失败，状态=%d\r\n",
                          (int)status);
        if(length > 0) {
            write_length = ((uint32_t)length < sizeof(line)) ?
                           (uint16_t)length :
                           (uint16_t)(sizeof(line) - 1U);
            (void)usb_debug_write((const uint8_t *)line, write_length);
        }
#endif
        bsp_led_error_on();
        vTaskDelete(NULL);
        return;
    }

    /* 给外设时钟和ADS1278数字滤波器预留稳定时间。 */
    vTaskDelay(pdMS_TO_TICKS(200U));
    (void)bsp_ads1278_request_frame();

    while(1) {
        now = xTaskGetTickCount();

        /* 跨帧或DMA错误后的SPI/FIFO/SYNC边界重建只能在任务上下文执行。 */
        (void)bsp_ads1278_service();
        status = bsp_ads1278_get_latest_frame(&frame);

#if ((APP_TASK_ADS1278_LOG_ENABLE != 0U) && \
     (BSP_ADS1278_CONFIG_GAP_DIAG_ENABLE != 0U))
        app_ads1278_log_first_gap();
#endif

#if (APP_TASK_ADS1278_LOG_ENABLE != 0U)
        if(0U == tae_snapshot_logged) {
            bsp_ads1278_dma_diag_t tae_diag;

            bsp_ads1278_get_dma_diag(&tae_diag);
            if(0U != tae_diag.tae_snapshot_valid) {
                tae_snapshot_logged = 1U;
                length = snprintf(
                    line, sizeof(line),
                    "[ADS1278][TAE首现场] CHCTL=%08lX CNT=%lu P=%08lX M=%08lX "
                    "FCTL=%08lX MUX=%08lX SPI_CTL0=%08lX CFG0=%08lX "
                    "STAT=%08lX CNUM=%lu\r\n",
                    (unsigned long)tae_diag.tae_chctl,
                    (unsigned long)tae_diag.tae_chcnt,
                    (unsigned long)tae_diag.tae_paddr,
                    (unsigned long)tae_diag.tae_maddr,
                    (unsigned long)tae_diag.tae_chfctl,
                    (unsigned long)tae_diag.tae_dmamux,
                    (unsigned long)tae_diag.tae_spi_ctl0,
                    (unsigned long)tae_diag.tae_spi_cfg0,
                    (unsigned long)tae_diag.tae_spi_status,
                    (unsigned long)tae_diag.tae_spi_cnum);
                if(length > 0) {
                    write_length = ((uint32_t)length < sizeof(line)) ?
                                   (uint16_t)length :
                                   (uint16_t)(sizeof(line) - 1U);
                    (void)usb_debug_write((const uint8_t *)line,
                                          write_length);
                }
            }
        }
#endif

        if(BSP_ADS1278_OK == status) {
            /* 任务周期快于新帧时不重复写入同一个sequence。 */
            if(frame.sequence != last_sequence) {
                last_sequence = frame.sequence;
                (void)app_adc_buffer_push(
                    &frame,
                    (uint32_t)(now * (TickType_t)portTICK_PERIOD_MS));
                /* 波形上送tap：默认静默时立即返回，不影响采样路径。 */
                app_waveform_on_frame(&frame);

#if ((APP_TASK_ADS1278_LOG_ENABLE != 0U) && \
     (APP_TASK_ADS1278_CHANNEL_LOG_ENABLE != 0U))
                /*
                 * 只对最新的新帧做限频打印；采样和SDRAM缓存不等待串口输出。
                 * TickType_t无符号回绕减法仍可正确计算经过时间。
                 */
                if((now - last_channel_log_tick) >=
                   pdMS_TO_TICKS(APP_TASK_ADS1278_CHANNEL_LOG_PERIOD_MS)) {
                    last_channel_log_tick = now;
                    app_ads1278_log_channels(&frame);
                }
#endif
            }
        } else if(BSP_ADS1278_ERROR_NO_DATA == status) {
            bsp_ads1278_dma_diag_t stall_diag;

            /*
             * 驱动内部会拒绝重复请求；这里持续补发仅用于异常事务已经退出、
             * 但没有成功帧可触发“取帧后自动请求”的恢复场景。正常DMA忙或
             * 已经等待DRDY时该调用无副作用，不会重复启动SPI。
             */
            (void)bsp_ads1278_request_frame();

            /*
             * Note 1: armed=1只表示DMA已经预装、正在等待下一次DRDY，属于
             * 正常空闲状态，绝不能按“采集卡死”复位。旧实现把armed也纳入
             * 2ms看门狗，而且恢复前没有重新核实状态，实板因此每约200ms
             * 在正常等待期间重置一次SPI，直接破坏双片菊花链的384位边界。
             *
             * 真正卡死只可能是同一笔busy=1事务的RX/TX剩余数长时间完全不
             * 变化。这里连续观察事务编号、RX剩余数和TX剩余数；任一字段
             * 有进展就重新计时。只有相同事务20ms无进展，并在恢复前再次
             * 读取快照确认仍然busy且计数未变，才允许强制恢复。
             */
            bsp_ads1278_get_dma_diag(&stall_diag);
            if(0U != stall_diag.busy) {
                if((0U == busy_no_progress_tick) ||
                   (stall_diag.start_count != last_busy_start_count) ||
                   (stall_diag.rx_remaining != last_busy_rx_remaining) ||
                   (stall_diag.tx_remaining != last_busy_tx_remaining)) {
                    busy_no_progress_tick = now;
                    last_busy_start_count = stall_diag.start_count;
                    last_busy_rx_remaining = stall_diag.rx_remaining;
                    last_busy_tx_remaining = stall_diag.tx_remaining;
                } else if((now - busy_no_progress_tick) >= pdMS_TO_TICKS(20U)) {
                    bsp_ads1278_dma_diag_t confirm_diag;

                    bsp_ads1278_get_dma_diag(&confirm_diag);
                    if((0U != confirm_diag.busy) &&
                       (confirm_diag.start_count == last_busy_start_count) &&
                       (confirm_diag.rx_remaining == last_busy_rx_remaining) &&
                       (confirm_diag.tx_remaining == last_busy_tx_remaining) &&
                       ((now - last_recover_tick) >= pdMS_TO_TICKS(200U))) {
                        bsp_ads1278_recover_stalled();
                        last_recover_tick = now;
                    }
                    busy_no_progress_tick = 0U;
                }
            } else {
                busy_no_progress_tick = 0U;
            }

        }

#if ((APP_TASK_ADS1278_LOG_ENABLE != 0U) && \
     (APP_TASK_ADS1278_OVERRUN_LOG_ENABLE != 0U))
        /*
         * 连续采集健康诊断行，每5秒固定输出一次。字段构成采集漏斗：
         * DRDY(边沿总数)→启动(SPI会话启动数)→发布(帧号=成功发布数)→帧率。
         * 差值判读：DRDY-启动=预装未就绪/EXTI关闭期间错过的边沿+跳帧
         * 忽略(每N-1个边沿丢弃1个属设计行为)；启动-发布=丢弃读取+
         * 跨帧作废；跳帧模式下正常帧率≈52.734k/跳帧间隔N(当前N=8约
         * 6.6k/s)，低于该值的部分才是异常丢帧。
         * 跨帧(+增量)每次代表一次读取跨越下一DRDY（FR3下代价1~2帧）；
         * 同步重建应≈0（仅DMA硬错误/静默自愈才增长）；一致性/拒绝/
         * 全零为三道撕帧过滤累计。缓冲区溢出：乒乓+最新帧语义无队列，
         * 不存在溢出口径，发布帧全部可被应用抽走。
         */
        {
            if((now - last_overrun_log_tick) >=
               pdMS_TO_TICKS(APP_TASK_ADS1278_OVERRUN_LOG_PERIOD_MS)) {
                bsp_ads1278_dma_diag_t dma_diag;
                uint32_t elapsed_ms;
                uint32_t overrun_count = bsp_ads1278_dma_overrun_count();
                uint32_t overrun_delta;
                uint32_t overrun_rate;
                uint32_t sequence_delta;
                uint32_t sequence_rate;

                elapsed_ms = (uint32_t)(now - last_overrun_log_tick) *
                             (uint32_t)portTICK_PERIOD_MS;
                overrun_delta = overrun_count - last_logged_overrun;
                overrun_rate = (0U != elapsed_ms) ?
                               ((overrun_delta * 1000U) / elapsed_ms) : 0U;
                sequence_delta = last_sequence - last_overrun_sequence;
                sequence_rate = (0U != elapsed_ms) ?
                                ((sequence_delta * 1000U) / elapsed_ms) : 0U;

                last_logged_overrun = overrun_count;
                last_overrun_sequence = last_sequence;
                last_overrun_log_tick = now;
                bsp_ads1278_get_dma_diag(&dma_diag);
                length = snprintf(line,
                                  sizeof(line),
                                  "[ADS1278][跨帧] 帧率=%lu/s 启动=%lu "
                                  "发布=%lu 跨帧=%lu(+%lu,速率%lu/s) "
                                  "DMA错误=%lu FEE=%lu SDE=%lu TAE=%lu\r\n",
                                  (unsigned long)sequence_rate,
                                  (unsigned long)dma_diag.start_count,
                                  (unsigned long)last_sequence,
                                  (unsigned long)overrun_count,
                                  (unsigned long)overrun_delta,
                                  (unsigned long)overrun_rate,
                                  (unsigned long)bsp_ads1278_dma_error_count(),
                                  (unsigned long)dma_diag.dma_fee_count,
                                  (unsigned long)dma_diag.dma_sde_count,
                                  (unsigned long)dma_diag.dma_tae_count);
                if(length > 0) {
                    write_length = ((uint32_t)length < sizeof(line)) ?
                                   (uint16_t)length :
                                   (uint16_t)(sizeof(line) - 1U);
                    (void)usb_debug_write((const uint8_t *)line, write_length);
                }
            }
        }
#endif

        vTaskDelay(pdMS_TO_TICKS(APP_TASK_ADC_CAPTURE_PERIOD_MS));
    }
}

/**
 * @brief AMC131M02线圈监测任务。
 *
 * 任务负责初始化隔离ADC、周期读取双通道样本，并将样本交给
 * app_coil_measure_update()生成供三种试验共用的物理量快照。通道日志由
 * APP_TASK_AMC131M02_CHANNEL_LOG_ENABLE控制；初始化和采样故障保留限频诊断日志。
 *
 * @param argument FreeRTOS任务参数，当前未使用。
 */
static void app_amc131m02_task(void *argument)
{
    static bsp_amc131m02_sample_t sample;
    static bsp_amc131m02_diagnostics_t diagnostics;
    static bsp_amc131m02_health_t health;
    static bsp_amc131m02_bus_diagnostics_t bus_diagnostics;
    static bsp_amc131m02_calibration_segment_t calibration[
        BSP_AMC131M02_CALIBRATION_SEGMENT_COUNT];
    bsp_amc131m02_status_t status;
    app_storage_status_t calibration_status;
    uint32_t calibration_count = 0U;
    static char line[256];
    int length;
    uint8_t measurement_ready_logged = 0U;
    uint32_t init_attempt_count = 0U;
    uint32_t read_failure_count = 0U;

    (void)argument;
    vTaskDelay(pdMS_TO_TICKS(APP_TASK_AMC131M02_START_DELAY_MS));

    calibration_status = APP_STORAGE_ERROR_NOT_READY;
#if (APP_TASK_AMC131M02_CALIBRATION_STORAGE_ENABLE != 0U)
    if(0U != app_storage_ready()) {
        calibration_status = app_storage_amc_calibration_load(
            calibration, BSP_AMC131M02_CALIBRATION_SEGMENT_COUNT,
            &calibration_count);
    }
    if((APP_STORAGE_OK != calibration_status) ||
       (BSP_AMC131M02_OK != bsp_amc131m02_set_calibration(
            calibration, calibration_count))) {
        bsp_amc131m02_reset_calibration();
    }
#else
    bsp_amc131m02_reset_calibration();
#endif
    app_coil_measure_init();
    /*
     * Note 1: AMC是启动综合校验的必要输入，初始化瞬时失败时不能删除任务。
     * 板卡上电、电源稳定或SPI总线切换均可能导致第一次ID/寄存器回读失败；
     * 任务按固定周期重新初始化，直至得到首份真实测量数据。
     */
    do {
        init_attempt_count++;
        status = bsp_amc131m02_init();
#if (BSP_AMC131M02_CONFIG_ASYNC_DMA_ENABLE != 0U)
        if(BSP_AMC131M02_OK == status) {
            status = bsp_amc131m02_async_start();
        }
#endif
        bsp_amc131m02_get_diagnostics(&diagnostics);

        /* 成功必须打印；失败仅打印首次及每5次，避免故障外设占满USB日志。 */
        if((BSP_AMC131M02_OK == status) ||
           (1U == init_attempt_count) ||
           ((init_attempt_count % 5U) == 0U)) {
            length = snprintf(
                line, sizeof(line),
                "[AMC131M02] 初始化=%d 尝试=%lu ID=0x%04X CLKIN=%luHz "
                "采样率=%luSPS/通道 STATUS=0x%04X 阶段=%u "
                "诊断=%d SPI超时=%lu CRC错误=%lu 回读错误=%lu%s\r\n",
                (int)status,
                (unsigned long)init_attempt_count,
                (unsigned int)bsp_amc131m02_device_id(),
                (unsigned long)bsp_amc131m02_clkin_hz(),
                (unsigned long)bsp_amc131m02_data_rate_sps(),
                (unsigned int)bsp_amc131m02_last_status(),
                (unsigned int)diagnostics.init_stage,
                (int)diagnostics.last_error,
                (unsigned long)diagnostics.spi_timeout_count,
                (unsigned long)diagnostics.crc_error_count,
                (unsigned long)diagnostics.register_verify_error_count,
                (BSP_AMC131M02_OK == status) ? "" : "，稍后自动重试");
            if(length > 0) {
                (void)usb_debug_write(
                    (const uint8_t *)line,
                    (uint16_t)(((uint32_t)length < sizeof(line)) ?
                    (uint32_t)length : (sizeof(line) - 1U)));
            }

            if(BSP_AMC131M02_OK != status) {
                /*
                 * Note 3: 输出最近一帧原始数据和事务结束后的引脚电平。
                 * 若RX全FF且MISO=1，表示DOUT未被器件驱动；若RX存在变化，
                 * 则继续检查SPI采样边沿或帧对齐，不应直接判定硬件断线。
                 */
                bsp_amc131m02_get_bus_diagnostics(&bus_diagnostics);
                length = snprintf(
                    line, sizeof(line),
                    "[AMC131M02][SPI诊断] CS=%u SCLK=%u MISO=%u MOSI=%u "
                    "DRDY#=%u SYNC#=%u SPI_STAT=0x%08lX "
                    "RX=%02X %02X %02X %02X %02X %02X %02X %02X "
                    "%02X %02X %02X %02X\r\n",
                    (unsigned int)bus_diagnostics.cs_level,
                    (unsigned int)bus_diagnostics.sclk_level,
                    (unsigned int)bus_diagnostics.miso_level,
                    (unsigned int)bus_diagnostics.mosi_level,
                    (unsigned int)bus_diagnostics.drdy_level,
                    (unsigned int)bus_diagnostics.sync_level,
                    (unsigned long)bus_diagnostics.spi_status,
                    (unsigned int)bus_diagnostics.last_rx[0],
                    (unsigned int)bus_diagnostics.last_rx[1],
                    (unsigned int)bus_diagnostics.last_rx[2],
                    (unsigned int)bus_diagnostics.last_rx[3],
                    (unsigned int)bus_diagnostics.last_rx[4],
                    (unsigned int)bus_diagnostics.last_rx[5],
                    (unsigned int)bus_diagnostics.last_rx[6],
                    (unsigned int)bus_diagnostics.last_rx[7],
                    (unsigned int)bus_diagnostics.last_rx[8],
                    (unsigned int)bus_diagnostics.last_rx[9],
                    (unsigned int)bus_diagnostics.last_rx[10],
                    (unsigned int)bus_diagnostics.last_rx[11]);
                if(length > 0) {
                    (void)usb_debug_write(
                        (const uint8_t *)line,
                        (uint16_t)(((uint32_t)length < sizeof(line)) ?
                        (uint32_t)length : (sizeof(line) - 1U)));
                }
            }
        }

        if(BSP_AMC131M02_OK != status) {
            /* Note 2: 保持任务存活，使Qt的综合校验重试能够等到硬件恢复。 */
            vTaskDelay(pdMS_TO_TICKS(APP_TASK_AMC131M02_INIT_RETRY_MS));
        }
    } while(BSP_AMC131M02_OK != status);

    while(1) {
#if (BSP_AMC131M02_CONFIG_ASYNC_DMA_ENABLE != 0U)
        status = bsp_amc131m02_async_get_sample(&sample);
#else
        status = bsp_amc131m02_read_sample(&sample);
#endif
        if(BSP_AMC131M02_OK == status) {
            app_coil_measure_update(&sample);
            /* 首帧仅输出一次就绪信息，既确认综合校验前置条件，又避免周期刷屏。 */
            if(0U == measurement_ready_logged) {
                length = snprintf(
                    line, sizeof(line),
                    "[AMC131M02] 业务测量快照已就绪 CH0=%lduV CH1=%lduV，"
                    "可执行启动综合校验\r\n",
                    (long)sample.channel0_adc_uv,
                    (long)sample.channel1_coil_uv);
                if(length > 0) {
                    (void)usb_debug_write(
                        (const uint8_t *)line,
                        (uint16_t)(((uint32_t)length < sizeof(line)) ?
                        (uint32_t)length : (sizeof(line) - 1U)));
                }
                measurement_ready_logged = 1U;
            }

#if (APP_TASK_AMC131M02_CHANNEL_LOG_ENABLE != 0U)
            /*
             * Note 4: 这里只输出驱动已经完成单位换算和CH1校准后的通道值，
             * 不在任务层重复处理增益、分压或校准关系。
             */
            length = snprintf(
                line, sizeof(line),
                "[AMC131M02][通道] CH0_ADC=%lduV CH1_COIL=%lduV "
                "STATUS=0x%04X CRC=%s\r\n",
                (long)sample.channel0_adc_uv,
                (long)sample.channel1_coil_uv,
                (unsigned int)sample.status,
                (0U != sample.crc_ok) ? "正常" : "错误");
            if(length > 0) {
                (void)usb_debug_write(
                    (const uint8_t *)line,
                    (uint16_t)(((uint32_t)length < sizeof(line)) ?
                    (uint32_t)length : (sizeof(line) - 1U)));
            }
#endif

            /* 成功取样后清除任务层连续失败计数，下一次异常可立即报告。 */
            read_failure_count = 0U;
        } else {
            read_failure_count++;
            /*
             * 首次失败立即输出，持续失败时每10次（约2秒）输出一次。
             * 日志限频避免故障ADC占满USB发送环形缓冲并影响其他任务日志。
             */
            if((read_failure_count == 1U) ||
               ((read_failure_count % 10U) == 0U)) {
                bsp_amc131m02_get_diagnostics(&diagnostics);
                bsp_amc131m02_get_health(&health);
                length = snprintf(
                    line, sizeof(line),
                    "[AMC131M02] 采样失败=%d 次数=%lu DRDY#=%u "
                    "STATUS=0x%04X 阶段=%u 诊断=%d SPI超时=%lu "
                    "CRC错误=%lu 连续错误=%lu\r\n",
                    (int)status,
                    (unsigned long)read_failure_count,
                    (unsigned int)(bsp_amc131m02_data_ready() == 0U),
                    (unsigned int)bsp_amc131m02_last_status(),
                    (unsigned int)diagnostics.init_stage,
                    (int)diagnostics.last_error,
                    (unsigned long)diagnostics.spi_timeout_count,
                    (unsigned long)diagnostics.crc_error_count,
                    (unsigned long)health.consecutive_error_count);
                if(length > 0) {
                    (void)usb_debug_write(
                        (const uint8_t *)line,
                        (uint16_t)(((uint32_t)length < sizeof(line)) ?
                        (uint32_t)length : (sizeof(line) - 1U)));
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(APP_TASK_AMC131M02_SAMPLE_PERIOD_MS));
    }
}
