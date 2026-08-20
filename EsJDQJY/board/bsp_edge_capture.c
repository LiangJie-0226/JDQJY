#include "bsp_edge_capture.h"
#include "bsp_clock.h"
#include <stddef.h>

#if (BSP_CLOCK_RMII_MCU_OUTPUT_REF_CLK != 0U)
#error "PA8用于CMP4_2时禁止同时输出RMII参考时钟"
#endif

#if ((BSP_EDGE_CAPTURE_EVENT_BUFFER_SIZE == 0U) || \
      ((BSP_EDGE_CAPTURE_EVENT_BUFFER_SIZE & BSP_EDGE_CAPTURE_EVENT_BUFFER_MASK) != 0U))
#error "BSP_EDGE_CAPTURE_EVENT_BUFFER_SIZE必须为2的整数次幂"
#endif

#if ((BSP_EDGE_CAPTURE_CONFIG_SAMPLE_HZ == 0U) || \
     ((1000000U % BSP_EDGE_CAPTURE_CONFIG_SAMPLE_HZ) != 0U))
#error "比较器采样率必须能够整除1MHz，保证微秒时间戳为整数"
#endif

static volatile bsp_edge_capture_event_t
    s_edge_events[BSP_EDGE_CAPTURE_EVENT_BUFFER_SIZE];
static volatile uint16_t s_event_head;
static volatile uint16_t s_event_tail;
static volatile uint16_t s_previous_state;
static volatile uint32_t s_timestamp_us;
static volatile uint32_t s_overflow_count;
static volatile uint8_t s_initialized;
static volatile uint8_t s_active;

/**
 * @brief 配置16路比较器所在GPIO为无上下拉输入。
 *
 * @details LM2903为开集电极输出，板端应提供符合MCU电平标准的上拉。本驱动
 *          不启用内部上下拉，避免改变原理图设定的比较器阈值和输出电平。
 */
static void bsp_edge_capture_gpio_init(void)
{
    rcu_periph_clock_enable(RCU_GPIOA);
    rcu_periph_clock_enable(RCU_GPIOB);
    rcu_periph_clock_enable(RCU_GPIOC);
    rcu_periph_clock_enable(RCU_GPIOD);
    rcu_periph_clock_enable(RCU_GPIOG);
    rcu_periph_clock_enable(RCU_GPIOH);

    gpio_mode_set(GPIOA, GPIO_MODE_INPUT, GPIO_PUPD_NONE,
                  GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10);
    gpio_mode_set(GPIOB, GPIO_MODE_INPUT, GPIO_PUPD_NONE, GPIO_PIN_12);
    gpio_mode_set(GPIOC, GPIO_MODE_INPUT, GPIO_PUPD_NONE,
                  GPIO_PIN_6 | GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9);
    gpio_mode_set(GPIOD, GPIO_MODE_INPUT, GPIO_PUPD_NONE,
                  GPIO_PIN_2 | GPIO_PIN_12 | GPIO_PIN_13);
    gpio_mode_set(GPIOG, GPIO_MODE_INPUT, GPIO_PUPD_NONE, GPIO_PIN_6);
    gpio_mode_set(GPIOH, GPIO_MODE_INPUT, GPIO_PUPD_NONE,
                  GPIO_PIN_7 | GPIO_PIN_11 | GPIO_PIN_14 | GPIO_PIN_15);
}

/**
 * @brief 配置TIMER1产生100kHz更新中断，但初始化结束后保持停止。
 *
 * @return BSP_EDGE_CAPTURE_OK 定时器配置成功。
 * @return BSP_EDGE_CAPTURE_ERROR_CLOCK 配置频率不能被目标频率整除。
 */
static bsp_edge_capture_status_t bsp_edge_capture_timer_init(void)
{
    timer_parameter_struct timer_initpara;
    uint32_t prescaler_divider;
    uint32_t period_count;

    if((0U == BSP_EDGE_CAPTURE_CONFIG_COUNTER_HZ) ||
       (0U == BSP_EDGE_CAPTURE_CONFIG_SAMPLE_HZ) ||
       (0U != (BSP_EDGE_CAPTURE_CONFIG_TIMER_INPUT_HZ %
               BSP_EDGE_CAPTURE_CONFIG_COUNTER_HZ)) ||
       (0U != (BSP_EDGE_CAPTURE_CONFIG_COUNTER_HZ %
               BSP_EDGE_CAPTURE_CONFIG_SAMPLE_HZ))) {
        return BSP_EDGE_CAPTURE_ERROR_CLOCK;
    }

    prescaler_divider = BSP_EDGE_CAPTURE_CONFIG_TIMER_INPUT_HZ /
                        BSP_EDGE_CAPTURE_CONFIG_COUNTER_HZ;
    period_count = BSP_EDGE_CAPTURE_CONFIG_COUNTER_HZ /
                   BSP_EDGE_CAPTURE_CONFIG_SAMPLE_HZ;
    if((0U == prescaler_divider) || (0U == period_count)) {
        return BSP_EDGE_CAPTURE_ERROR_CLOCK;
    }

    rcu_periph_clock_enable(BSP_EDGE_CAPTURE_CONFIG_TIMER_CLOCK);
    timer_deinit(BSP_EDGE_CAPTURE_CONFIG_TIMER);
    timer_struct_para_init(&timer_initpara);
    timer_initpara.prescaler = prescaler_divider - 1U;
    timer_initpara.alignedmode = TIMER_COUNTER_EDGE;
    timer_initpara.counterdirection = TIMER_COUNTER_UP;
    timer_initpara.period = (uint64_t)(period_count - 1U);
    timer_initpara.clockdivision = TIMER_CKDIV_DIV1;
    timer_initpara.repetitioncounter = 0U;
    timer_init(BSP_EDGE_CAPTURE_CONFIG_TIMER, &timer_initpara);
    timer_interrupt_flag_clear(BSP_EDGE_CAPTURE_CONFIG_TIMER,
                               TIMER_INT_FLAG_UP);
    timer_interrupt_enable(BSP_EDGE_CAPTURE_CONFIG_TIMER, TIMER_INT_UP);
    timer_disable(BSP_EDGE_CAPTURE_CONFIG_TIMER);
    nvic_irq_enable(BSP_EDGE_CAPTURE_CONFIG_TIMER_IRQn,
                    BSP_EDGE_CAPTURE_CONFIG_IRQ_PRIORITY,
                    0U);
    return BSP_EDGE_CAPTURE_OK;
}

/**
 * @brief 初始化比较器边沿捕获驱动。
 *
 * @return bsp_edge_capture_status_t 初始化结果。
 */
bsp_edge_capture_status_t bsp_edge_capture_init(void)
{
    bsp_edge_capture_status_t status;

#if (BSP_EDGE_CAPTURE_CONFIG_INPUT_LEVEL_CONFIRMED == 0U)
    return BSP_EDGE_CAPTURE_ERROR_INPUT_LEVEL;
#endif

    s_initialized = 0U;
    s_active = 0U;
    bsp_edge_capture_gpio_init();
    status = bsp_edge_capture_timer_init();
    if(BSP_EDGE_CAPTURE_OK != status) {
        return status;
    }
    s_event_head = 0U;
    s_event_tail = 0U;
    s_timestamp_us = 0U;
    s_overflow_count = 0U;
    s_previous_state = bsp_edge_capture_read_state();
    s_initialized = 1U;
    return BSP_EDGE_CAPTURE_OK;
}

/**
 * @brief 开始新的动态边沿捕获窗口。
 *
 * @return bsp_edge_capture_status_t 启动结果。
 */
bsp_edge_capture_status_t bsp_edge_capture_start(void)
{
    if(0U == s_initialized) {
        return BSP_EDGE_CAPTURE_ERROR_NOT_INITIALIZED;
    }
    if(0U != s_active) {
        return BSP_EDGE_CAPTURE_ERROR_ACTIVE;
    }

    timer_disable(BSP_EDGE_CAPTURE_CONFIG_TIMER);
    timer_counter_value_config(BSP_EDGE_CAPTURE_CONFIG_TIMER, 0U);
    timer_interrupt_flag_clear(BSP_EDGE_CAPTURE_CONFIG_TIMER,
                               TIMER_INT_FLAG_UP);
    s_event_head = 0U;
    s_event_tail = 0U;
    s_timestamp_us = 0U;
    s_overflow_count = 0U;
    s_previous_state = bsp_edge_capture_read_state();
    __DMB();
    s_active = 1U;
    timer_enable(BSP_EDGE_CAPTURE_CONFIG_TIMER);
    return BSP_EDGE_CAPTURE_OK;
}

/**
 * @brief 停止动态边沿捕获窗口并保留未读事件。
 */
void bsp_edge_capture_stop(void)
{
    timer_disable(BSP_EDGE_CAPTURE_CONFIG_TIMER);
    s_active = 0U;
    timer_interrupt_flag_clear(BSP_EDGE_CAPTURE_CONFIG_TIMER,
                               TIMER_INT_FLAG_UP);
}

/**
 * @brief 在捕获停止状态下清空事件和诊断计数。
 *
 * @return BSP_EDGE_CAPTURE_OK 清空成功。
 * @return BSP_EDGE_CAPTURE_ERROR_ACTIVE 捕获仍在运行。
 */
bsp_edge_capture_status_t bsp_edge_capture_reset(void)
{
    if(0U != s_active) {
        return BSP_EDGE_CAPTURE_ERROR_ACTIVE;
    }
    s_event_head = 0U;
    s_event_tail = 0U;
    s_timestamp_us = 0U;
    s_overflow_count = 0U;
    s_previous_state = bsp_edge_capture_read_state();
    return BSP_EDGE_CAPTURE_OK;
}

/**
 * @brief 读取并移除环形缓冲中最早的一条边沿事件。
 *
 * @param event 接收边沿事件的目标地址。
 * @return bsp_edge_capture_status_t 读取结果。
 */
bsp_edge_capture_status_t bsp_edge_capture_pop(bsp_edge_capture_event_t *event)
{
    uint16_t tail;

    if(NULL == event) {
        return BSP_EDGE_CAPTURE_ERROR_ARGUMENT;
    }
    tail = s_event_tail;
    if(tail == s_event_head) {
        return BSP_EDGE_CAPTURE_ERROR_EMPTY;
    }
    __DMB();
    event->timestamp_us = s_edge_events[tail].timestamp_us;
    event->state_mask = s_edge_events[tail].state_mask;
    event->changed_mask = s_edge_events[tail].changed_mask;
    event->rising_mask = s_edge_events[tail].rising_mask;
    event->falling_mask = s_edge_events[tail].falling_mask;
    s_event_tail = (uint16_t)((tail + 1U) & BSP_EDGE_CAPTURE_EVENT_BUFFER_MASK);
    return BSP_EDGE_CAPTURE_OK;
}

/**
 * @brief 同步读取全部比较器GPIO并压缩为16位原始状态。
 *
 * @return 16路比较器原始电平掩码。
 */
uint16_t bsp_edge_capture_read_state(void)
{
    uint32_t gpio_a = GPIO_ISTAT(GPIOA);
    uint32_t gpio_b = GPIO_ISTAT(GPIOB);
    uint32_t gpio_c = GPIO_ISTAT(GPIOC);
    uint32_t gpio_d = GPIO_ISTAT(GPIOD);
    uint32_t gpio_g = GPIO_ISTAT(GPIOG);
    uint32_t gpio_h = GPIO_ISTAT(GPIOH);
    uint16_t state = 0U;

    state |= (0U != (gpio_h & GPIO_PIN_7))  ? BSP_EDGE_CAPTURE_CMP1_1_BIT : 0U;
    state |= (0U != (gpio_h & GPIO_PIN_11)) ? BSP_EDGE_CAPTURE_CMP1_2_BIT : 0U;
    state |= (0U != (gpio_b & GPIO_PIN_12)) ? BSP_EDGE_CAPTURE_CMP1_3_BIT : 0U;
    state |= (0U != (gpio_d & GPIO_PIN_12)) ? BSP_EDGE_CAPTURE_CMP1_4_BIT : 0U;
    state |= (0U != (gpio_d & GPIO_PIN_13)) ? BSP_EDGE_CAPTURE_CMP2_1_BIT : 0U;
    state |= (0U != (gpio_g & GPIO_PIN_6))  ? BSP_EDGE_CAPTURE_CMP2_2_BIT : 0U;
    state |= (0U != (gpio_c & GPIO_PIN_6))  ? BSP_EDGE_CAPTURE_CMP2_3_BIT : 0U;
    state |= (0U != (gpio_a & GPIO_PIN_9))  ? BSP_EDGE_CAPTURE_CMP2_4_BIT : 0U;
    state |= (0U != (gpio_c & GPIO_PIN_9))  ? BSP_EDGE_CAPTURE_CMP3_1_BIT : 0U;
    state |= (0U != (gpio_h & GPIO_PIN_15)) ? BSP_EDGE_CAPTURE_CMP3_2_BIT : 0U;
    state |= (0U != (gpio_c & GPIO_PIN_7))  ? BSP_EDGE_CAPTURE_CMP3_3_BIT : 0U;
    state |= (0U != (gpio_c & GPIO_PIN_8))  ? BSP_EDGE_CAPTURE_CMP3_4_BIT : 0U;
    state |= (0U != (gpio_a & GPIO_PIN_10)) ? BSP_EDGE_CAPTURE_CMP4_1_BIT : 0U;
    state |= (0U != (gpio_a & GPIO_PIN_8))  ? BSP_EDGE_CAPTURE_CMP4_2_BIT : 0U;
    state |= (0U != (gpio_h & GPIO_PIN_14)) ? BSP_EDGE_CAPTURE_CMP4_3_BIT : 0U;
    state |= (0U != (gpio_d & GPIO_PIN_2))  ? BSP_EDGE_CAPTURE_CMP4_4_BIT : 0U;
    return state;
}

/**
 * @brief 返回环形缓冲中尚未读取的事件数量。
 *
 * @return 0~255条事件。
 */
uint16_t bsp_edge_capture_event_count(void)
{
    uint16_t head = s_event_head;
    uint16_t tail = s_event_tail;
    return (uint16_t)((head - tail) & BSP_EDGE_CAPTURE_EVENT_BUFFER_MASK);
}

/**
 * @brief 返回本次捕获窗口的缓冲溢出次数。
 *
 * @return 因环形缓冲已满而丢弃的事件数量。
 */
uint32_t bsp_edge_capture_overflow_count(void)
{
    return s_overflow_count;
}

/**
 * @brief 返回当前捕获窗口已经运行的微秒数。
 *
 * @return 32位微秒时间戳，按无符号减法处理自然回绕。
 */
uint32_t bsp_edge_capture_timestamp_us(void)
{
    return s_timestamp_us;
}

/**
 * @brief 查询动态边沿捕获是否正在运行。
 *
 * @return 0 捕获停止。
 * @return 1 捕获运行中。
 */
uint8_t bsp_edge_capture_is_active(void)
{
    return s_active;
}

/**
 * @brief 处理100kHz TIMER1更新中断并记录GPIO边沿事件。
 *
 * @details 本函数是中断热路径，只读取六个GPIO端口、比较位图并写入静态
 *          环形缓冲。稳定判断、回跳计算和日志输出全部留给应用任务完成。
 */
void bsp_edge_capture_timer_irq_handler(void)
{
    uint16_t current_state;
    uint16_t changed_mask;
    uint16_t head;
    uint16_t next_head;

    if(RESET == timer_interrupt_flag_get(BSP_EDGE_CAPTURE_CONFIG_TIMER,
                                         TIMER_INT_FLAG_UP)) {
        return;
    }
    timer_interrupt_flag_clear(BSP_EDGE_CAPTURE_CONFIG_TIMER,
                               TIMER_INT_FLAG_UP);
    if(0U == s_active) {
        return;
    }

    /* 每次中断代表一个10us采样周期，时间戳继续统一使用微秒。 */
    s_timestamp_us += BSP_EDGE_CAPTURE_CONFIG_SAMPLE_PERIOD_US;
    current_state = bsp_edge_capture_read_state();
    changed_mask = (uint16_t)(current_state ^ s_previous_state);
    if(0U != changed_mask) {
        head = s_event_head;
        next_head = (uint16_t)((head + 1U) & BSP_EDGE_CAPTURE_EVENT_BUFFER_MASK);
        if(next_head == s_event_tail) {
            s_overflow_count++;
        } else {
            s_edge_events[head].timestamp_us = s_timestamp_us;
            s_edge_events[head].state_mask = current_state;
            s_edge_events[head].changed_mask = changed_mask;
            s_edge_events[head].rising_mask =
                (uint16_t)(changed_mask & current_state);
            s_edge_events[head].falling_mask =
                (uint16_t)(changed_mask & s_previous_state);
            __DMB();
            s_event_head = next_head;
        }
        s_previous_state = current_state;
    }
}
