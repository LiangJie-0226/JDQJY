#include "app_task.h"
#include "app_net.h"
#include "app_adc_buffer.h"
#include "app_storage.h"
#include "app_coil_measure.h"
#include "bsp_ads1278.h"
#include "bsp_amc131m02.h"
#include "bsp_sdram.h"
#include "bsp_code_flash.h"
#include "bsp_data_flash.h"
#include "bsp_led.h"
#include "bsp_relay_control.h"
#include "test.h"
#include "usb_debug.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdio.h>

static void app_led_task(void *argument);
static void app_usb_task(void *argument);
static void app_net_task(void *argument);
static void app_test_task(void *argument);
static const char *app_storage_status_text(app_storage_status_t status);

/* 任务创建失败位图：各位分别对应LED、USB、网络和ADC测试任务。 */
#define APP_TASK_CREATE_ERROR_LED                (1UL << 0U)
#define APP_TASK_CREATE_ERROR_USB                (1UL << 1U)
#define APP_TASK_CREATE_ERROR_NET                (1UL << 2U)
#define APP_TASK_CREATE_ERROR_ADC                (1UL << 3U)
#define APP_TASK_CREATE_ERROR_AMC131M02          (1UL << 4U)

static uint32_t s_task_create_error_mask;
static size_t s_task_create_free_heap;
static void app_ads1278_task(void *argument);
static void app_amc131m02_task(void *argument);
static int app_amc131m02_format_channels_log(
    char *line,
    size_t line_size,
    const bsp_amc131m02_sample_t *sample,
    const app_coil_measurement_t *measurement,
    uint8_t drdy_level);
static int app_adc_append_sample(char *line,
                                 uint32_t line_size,
                                 int offset,
                                 uint32_t channel,
                                 int32_t code);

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

    create_status = xTaskCreate(app_led_task, "led_task", APP_TASK_LED_STACK_SIZE, NULL, APP_TASK_LED_PRIORITY, NULL);
    if(create_status != pdPASS) {
        s_task_create_error_mask |= APP_TASK_CREATE_ERROR_LED;
        bsp_led_error_on();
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

    /* 网络集成阶段不创建自动发送测试任务，避免产生非业务报文。 */
    // xTaskCreate(app_test_task, "test_task", APP_TASK_TEST_STACK_SIZE, NULL, APP_TASK_TEST_PRIORITY, NULL);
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
                            "[ADC] 4秒后启动ADS1278 DRDY EXTI + SPI DMA采样\r\n"
                            "[隔离ADC] 8.5秒后启动AMC131M02双通道验证\r\n"
                            "[存储] SDRAM=%s 代码Flash=0x%06lX(%s) 数据Flash=0x%06lX(%s)\r\n"
                            "[存储] 启动自检=%d（%s） 管理层=%s ADC缓冲=%lu/%lu帧\r\n"
                            "[系统] 任务创建错误位图=0x%02lX，剩余FreeRTOS堆=%lu字节"
                            "（位0=运行灯 位1=USB 位2=网络 位3=ADS1278 位4=AMC131M02）\r\n",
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

/*
 * ADS1278 临时验证任务：
 * 1. 每隔APP_TASK_ADC_CAPTURE_PERIOD_MS读取一帧并写入SDRAM环形缓冲。
 * 2. 每次读取双片菊花链的一帧，即16通道×24bit。
 * 3. USB日志仍按200ms限速，采集和打印周期互不绑定。
 * 4. 每次取走完整帧后，BSP等待下一次DRDY下降沿启动一次SPI DMA；
 *    中断频率跟随本任务约1ms周期，不会产生52.7kHz空采集中断风暴。
 */
static int app_adc_append_sample(char *line,
                                 uint32_t line_size,
                                 int offset,
                                 uint32_t channel,
                                 int32_t code)
{
    int32_t voltage_uv;
    uint64_t magnitude_uv;
    const char *sign;
    int written;

    if((offset < 0) || ((uint32_t)offset >= line_size)) {
        return offset;
    }

    voltage_uv = bsp_ads1278_code_to_uv(code);
    if(voltage_uv < 0) {
        sign = "-";
        magnitude_uv = (uint64_t)(-(int64_t)voltage_uv);
    } else {
        sign = "";
        magnitude_uv = (uint64_t)voltage_uv;
    }

    written = snprintf(&line[offset],
                       line_size - (uint32_t)offset,
                       " CH%02lu=%s%lu.%03lumV",
                       (unsigned long)(channel + 1U),
                       sign,
                       (unsigned long)(magnitude_uv / 1000ULL),
                       (unsigned long)(magnitude_uv % 1000ULL));
    if(written < 0) {
        return written;
    }
    if((uint32_t)written >= (line_size - (uint32_t)offset)) {
        return (int)(line_size - 1U);
    }
    return offset + written;
}

static void app_ads1278_task(void *argument)
{
    bsp_ads1278_frame_t frame;
    bsp_ads1278_diag_t diag;
    bsp_ads1278_dma_diag_t dma_diag;
    bsp_ads1278_status_t status;
    /*
     * 格式化缓冲使用静态存储，避免大数组占用adc_test任务栈。
     * 该任务只有一个实例，因此不存在多实例重入冲突。
     */
    static char line[768];
    int length;
    uint16_t write_length;
    uint32_t channel;
    TickType_t now;
    TickType_t last_report;
    uint32_t last_sequence = 0U;

    (void)argument;
    /* 先让ENET/lwIP建立稳定链路，再启动ADC时钟和采样。 */
    vTaskDelay(pdMS_TO_TICKS(4000U));
    last_report = xTaskGetTickCount();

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
    last_report = xTaskGetTickCount();

    while(1) {
        length = 0;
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
            if((now - last_report) >= pdMS_TO_TICKS(APP_TASK_ADS1278_REPORT_PERIOD_MS)) {
                last_report = now;
                length = snprintf(line,
                                  sizeof(line),
                                  "[ADS1278]");
                for(channel = 0U;
                    (channel < BSP_ADS1278_CHANNEL_COUNT) &&
                    (length >= 0) &&
                    ((uint32_t)length < sizeof(line) - 2U);
                    channel++) {
                    length = app_adc_append_sample(
                        line,
                        sizeof(line),
                        length,
                        channel,
                        frame.channel[channel]);
                }
                if((length >= 0) && ((uint32_t)length < sizeof(line) - 2U)) {
                    line[length++] = '\r';
                    line[length++] = '\n';
                    line[length] = '\0';
                }
            }
        } else if(BSP_ADS1278_ERROR_NO_DATA == status) {
            if((now - last_report) >= pdMS_TO_TICKS(APP_TASK_ADS1278_REPORT_PERIOD_MS)) {
                last_report = now;
                bsp_ads1278_get_dma_diag(&dma_diag);
                length = snprintf(line,
                                  sizeof(line),
                                  "[ADS1278][等待新帧] DRDY=%u busy=%u armed=%u has=%u"
                                  " RX剩余=%lu TX剩余=%lu DMA错误标志=0x%02X"
                                  " SPI_STAT=0x%08lX\r\n",
                                  (unsigned int)bsp_ads1278_data_ready(),
                                  (unsigned int)dma_diag.busy,
                                  (unsigned int)dma_diag.armed,
                                  (unsigned int)dma_diag.has_frame,
                                  (unsigned long)dma_diag.rx_remaining,
                                  (unsigned long)dma_diag.tx_remaining,
                                  (unsigned int)dma_diag.error_flags,
                                  (unsigned long)dma_diag.spi_status);
            }
        } else {
            if((now - last_report) >= pdMS_TO_TICKS(APP_TASK_ADS1278_REPORT_PERIOD_MS)) {
                last_report = now;
                bsp_ads1278_get_diag(&diag);
                length = snprintf(line,
                                  sizeof(line),
                                  "[ADS1278] read_error=%d DRDY=%u"
                                  " phase=%u byte=%lu SPI_STAT=0x%08lX"
                                  " DMA错误=%lu DRDY重叠=%lu\r\n",
                                  (int)status,
                                  (unsigned int)bsp_ads1278_data_ready(),
                                  (unsigned int)diag.phase,
                                  (unsigned long)diag.byte_index,
                                  (unsigned long)diag.spi_status,
                                  (unsigned long)bsp_ads1278_dma_error_count(),
                                  (unsigned long)bsp_ads1278_dma_overrun_count());
            }
        }

        if(length > 0) {
            write_length = ((uint32_t)length < sizeof(line)) ?
                           (uint16_t)length :
                           (uint16_t)(sizeof(line) - 1U);
            (void)usb_debug_write((const uint8_t *)line, write_length);
        }

        vTaskDelay(pdMS_TO_TICKS(APP_TASK_ADC_CAPTURE_PERIOD_MS));
    }
}

/*
 * 将驱动返回的uV整数格式化为mV三位小数；不使用%f，避免嵌入式
 * printf浮点支持或任务栈配置不完整时触发HardFault。
 */
/*
 * 将mV×1000整数定点值格式化为三位小数字符串。
 *
 * 采样、校准和日志全程不使用浮点运算，避免AMC131M02任务再次进入
 * HardFault。输入3929会被显示为3.929mV。
 */
static int app_format_mv_x1000_3dec(char *text,
                                    size_t text_size,
                                    int32_t voltage_mv_x1000)
{
    uint64_t absolute_value;
    const char *sign;

    if((NULL == text) || (0U == text_size)) {
        return 0;
    }

    sign = (voltage_mv_x1000 < 0) ? "-" : "";
    absolute_value = (voltage_mv_x1000 < 0) ?
        (uint64_t)(-(int64_t)voltage_mv_x1000) :
        (uint64_t)voltage_mv_x1000;

    return snprintf(text,
                    text_size,
                    "%s%lu.%03lu",
                    sign,
                    (unsigned long)(absolute_value / 1000ULL),
                    (unsigned long)(absolute_value % 1000ULL));
}

static int app_amc131m02_format_channels_log(
    char *line,
    size_t line_size,
    const bsp_amc131m02_sample_t *sample,
    const app_coil_measurement_t *measurement,
    uint8_t drdy_level)
{
    char channel0_text[24];
    char channel1_text[24];
    char current_text[24];
    char resistance_text[24];

    if((NULL == line) || (0U == line_size) || (NULL == sample) ||
       (NULL == measurement)) {
        return 0;
    }

    if((app_format_mv_x1000_3dec(channel0_text,
                                 sizeof(channel0_text),
                                 sample->channel0_adc_uv) <= 0) ||
       (app_format_mv_x1000_3dec(channel1_text,
                                 sizeof(channel1_text),
                                 sample->channel1_coil_uv) <= 0) ||
       (app_format_mv_x1000_3dec(current_text,
                                 sizeof(current_text),
                                 measurement->current_ua) <= 0) ||
       (app_format_mv_x1000_3dec(resistance_text,
                                 sizeof(resistance_text),
                                 (int32_t)measurement->resistance_milliohm) <= 0)) {
        return 0;
    }

    return snprintf(line,
                    line_size,
                    "[AMC131M02] CH0_ADC=%smV CH1_COIL=%smV PD4_DRDY#=%u "
                    "I=%smA R=%sOhm P=%lumW 稳定=%u 故障=0x%02lX "
                    "STATUS=0x%04X CRC=正常\r\n",
                    channel0_text,
                    channel1_text,
                    (unsigned int)drdy_level,
                    current_text,
                    resistance_text,
                    (unsigned long)measurement->power_mw,
                    (unsigned int)measurement->stable,
                    (unsigned long)measurement->fault_flags,
                    (unsigned int)sample->status);
}

/*
 * AMC131M02线圈监测任务：
 * 1. 延后到网络和ADS1278完成初始化后再配置SPI0/CLKIN，便于区分启动故障；
 * 2. 初始化时核对ID、寄存器写确认和隔离侧电源SEC_FAIL；
 * 3. 每200ms连续读取两帧，第一帧清FIFO，第二帧作为本次有效采样；
 * 4. 从驱动获取已完成单位、分压和校准换算的CH0_ADC与CH1_COIL数据。
 */
static void app_amc131m02_task(void *argument)
{
    static bsp_amc131m02_sample_t sample;
    static app_coil_measurement_t measurement;
    static bsp_amc131m02_diagnostics_t diagnostics;
    static bsp_amc131m02_calibration_segment_t calibration[
        BSP_AMC131M02_CALIBRATION_SEGMENT_COUNT];
    bsp_amc131m02_status_t status;
    app_storage_status_t calibration_status;
    uint32_t calibration_count = 0U;
    static char line[256];
    int length;
    uint8_t drdy_before_read;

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
#if (APP_TASK_AMC131M02_MEASUREMENT_ENABLE != 0U)
    app_coil_measure_init();
#endif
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
        /* 保存读取前的PD4实际电平；当前直接输出单帧，不做软件平均。 */
        drdy_before_read = bsp_amc131m02_data_ready();
#if (BSP_AMC131M02_CONFIG_ASYNC_DMA_ENABLE != 0U)
        status = bsp_amc131m02_async_get_sample(&sample);
#else
        status = bsp_amc131m02_read_sample(&sample);
#endif
        if(BSP_AMC131M02_OK == status) {
#if (APP_TASK_AMC131M02_MEASUREMENT_ENABLE != 0U)
            app_coil_measure_update(&sample);
            (void)app_coil_measure_get_latest(&measurement);
            length = app_amc131m02_format_channels_log(
                line, sizeof(line), &sample, &measurement, drdy_before_read);
#else
            length = snprintf(line,
                              sizeof(line),
                              "[AMC131M02] CH0_ADC=%lduV CH1_COIL=%lduV "
                              "PD4_DRDY#=%u STATUS=0x%04X CRC=正常\r\n",
                              (long)sample.channel0_adc_uv,
                              (long)sample.channel1_coil_uv,
                              (unsigned int)drdy_before_read,
                              (unsigned int)sample.status);
#endif
        } else {
            length = snprintf(line,
                              sizeof(line),
                              "[AMC131M02] 读取失败=%d PD4_DRDY#=%u STATUS=0x%04X\r\n",
                              (int)status,
                              (unsigned int)drdy_before_read,
                              (unsigned int)bsp_amc131m02_last_status());
        }

        if(length > 0) {
            (void)usb_debug_write((const uint8_t *)line,
                                  (uint16_t)(((uint32_t)length < sizeof(line)) ?
                                  (uint32_t)length : (sizeof(line) - 1U)));
        }
        vTaskDelay(pdMS_TO_TICKS(APP_TASK_AMC131M02_REPORT_PERIOD_MS));
    }
}

/*
 * 测试任务：
 * 1. 只负责业务测试，不直接操作 tcp_client/socket。
 * 2. 延时等待 app_net 完成初始化和连接尝试。
 * 3. 调用 test_send_demo() 后，示例消息进入RMII默认队列。
 */
static void app_test_task(void *argument)
{
    (void)argument;

    vTaskDelay(pdMS_TO_TICKS(5000U));
    while(1) {
        test_send_demo();
        vTaskDelay(pdMS_TO_TICKS(5000U));
    }
}
