#include "app_task.h"
#include "app_net.h"
#include "app_adc_buffer.h"
#include "app_storage.h"
#include "app_coil_measure.h"
#include "app_relay_test.h"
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

static uint32_t s_task_create_error_mask;
static size_t s_task_create_free_heap;
static void app_ads1278_task(void *argument);
static void app_amc131m02_task(void *argument);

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

/**
 * @brief ADS1278产品采样任务。
 *
 * 任务按固定周期读取双片ADS1278菊花链产生的16通道完整帧，并将新帧写入
 * SDRAM环形缓冲。逐通道电压打印属于前期精度测试功能，正式任务不再执行，
 * 从而避免USB日志占用采样任务时间和系统带宽。
 *
 * @param argument FreeRTOS任务参数，当前未使用。
 */
static void app_ads1278_task(void *argument)
{
    bsp_ads1278_frame_t frame;
    bsp_ads1278_status_t status;
    static char line[160];
    int length;
    uint16_t write_length;
    TickType_t now;
    uint32_t last_sequence = 0U;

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
        bsp_led_error_on();
        vTaskDelete(NULL);
        return;
    }

    /*
     * 先报告静态初始化成功并给USB任务一次发送机会，再打开首帧EXTI+DMA。
     * 若随后仍发生硬件异常，串口最后一条日志可以明确卡点位于采样启动阶段。
     */
    length = snprintf(line,
                      sizeof(line),
                      "[ADS1278] PLL2、SPI1、DMA和EXTI静态初始化完成，"
                      "200ms后请求首帧\r\n");
    if(length > 0) {
        write_length = ((uint32_t)length < sizeof(line)) ?
                       (uint16_t)length :
                       (uint16_t)(sizeof(line) - 1U);
        (void)usb_debug_write((const uint8_t *)line, write_length);
    }
    vTaskDelay(pdMS_TO_TICKS(200U));
    (void)bsp_ads1278_request_frame();

    while(1) {
        now = xTaskGetTickCount();
        status = bsp_ads1278_get_latest_frame(&frame);
        if(BSP_ADS1278_OK == status) {
            /* 任务周期快于新帧时不重复写入同一个sequence。 */
            if(frame.sequence != last_sequence) {
                last_sequence = frame.sequence;
                (void)app_adc_buffer_push(
                    &frame,
                    (uint32_t)(now * (TickType_t)portTICK_PERIOD_MS));
            }
        }

        vTaskDelay(pdMS_TO_TICKS(APP_TASK_ADC_CAPTURE_PERIOD_MS));
    }
}

/**
 * @brief AMC131M02线圈监测任务。
 *
 * 任务负责初始化隔离ADC、周期读取双通道样本，并将样本交给
 * app_coil_measure_update()生成供三种试验共用的物理量快照。逐通道周期日志
 * 属于前期精度验证功能，正式任务只保留初始化和致命错误日志。
 *
 * @param argument FreeRTOS任务参数，当前未使用。
 */
static void app_amc131m02_task(void *argument)
{
    static bsp_amc131m02_sample_t sample;
    static bsp_amc131m02_diagnostics_t diagnostics;
    static bsp_amc131m02_calibration_segment_t calibration[
        BSP_AMC131M02_CALIBRATION_SEGMENT_COUNT];
    bsp_amc131m02_status_t status;
    app_storage_status_t calibration_status;
    uint32_t calibration_count = 0U;
    static char line[256];
    int length;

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
    status = bsp_amc131m02_init();
    bsp_amc131m02_get_diagnostics(&diagnostics);
    length = snprintf(line,
                      sizeof(line),
                      "[AMC131M02] 初始化=%d ID=0x%04X CLKIN=%luHz "
                      "采样率=%luSPS/通道 STATUS=0x%04X 阶段=%u "
                      "诊断=%d SPI超时=%lu CRC错误=%lu 回读错误=%lu\r\n",
                      (int)status,
                      (unsigned int)bsp_amc131m02_device_id(),
                      (unsigned long)bsp_amc131m02_clkin_hz(),
                      (unsigned long)bsp_amc131m02_data_rate_sps(),
                      (unsigned int)bsp_amc131m02_last_status(),
                      (unsigned int)diagnostics.init_stage,
                      (int)diagnostics.last_error,
                      (unsigned long)diagnostics.spi_timeout_count,
                      (unsigned long)diagnostics.crc_error_count,
                      (unsigned long)diagnostics.register_verify_error_count);
    if(length > 0) {
        (void)usb_debug_write((const uint8_t *)line,
                              (uint16_t)(((uint32_t)length < sizeof(line)) ?
                              (uint32_t)length : (sizeof(line) - 1U)));
    }

    /* 联调外设失败只保留日志，不点亮系统错误灯，避免与既有故障定义混淆。 */
    if(BSP_AMC131M02_OK != status) {
        vTaskDelete(NULL);
        return;
    }

#if (BSP_AMC131M02_CONFIG_ASYNC_DMA_ENABLE != 0U)
    status = bsp_amc131m02_async_start();
    if(BSP_AMC131M02_OK != status) {
        length = snprintf(line, sizeof(line),
                          "[AMC131M02] DRDY+DMA启动失败=%d，任务停止\r\n",
                          (int)status);
        if(length > 0) {
            (void)usb_debug_write((const uint8_t *)line, (uint16_t)length);
        }
        vTaskDelete(NULL);
        return;
    }
#endif

    while(1) {
#if (BSP_AMC131M02_CONFIG_ASYNC_DMA_ENABLE != 0U)
        status = bsp_amc131m02_async_get_sample(&sample);
#else
        status = bsp_amc131m02_read_sample(&sample);
#endif
        if(BSP_AMC131M02_OK == status) {
            app_coil_measure_update(&sample);
        }
        vTaskDelay(pdMS_TO_TICKS(APP_TASK_AMC131M02_SAMPLE_PERIOD_MS));
    }
}
