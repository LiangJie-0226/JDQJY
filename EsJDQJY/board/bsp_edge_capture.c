/*
 * 文件名称：bsp_edge_capture.c
 * 模块名称：继电器比较器硬件时间捕获驱动
 * 版本：V2.0
 * 说明：按照《继电器智能校验仪_时间测量方案_GD32H759》配置7个捕获
 *       TIMER，由TIMER5_TRGO0经TRIGSEL同时启动。计数频率为2MHz，所有
 *       触点边沿由硬件捕获寄存器锁存，避免中断延迟改变测量时间。
 */

#include "bsp_edge_capture.h"
#include "bsp_clock.h"
#include "gd32h7xx_trigsel.h"
#include <stddef.h>

#if (BSP_CLOCK_RMII_MCU_OUTPUT_REF_CLK != 0U)
#error "PA8用于CMP4_2时禁止同时输出RMII参考时钟"
#endif

#if ((BSP_EDGE_CAPTURE_EVENT_BUFFER_SIZE == 0U) || \
     ((BSP_EDGE_CAPTURE_EVENT_BUFFER_SIZE & BSP_EDGE_CAPTURE_EVENT_BUFFER_MASK) != 0U))
#error "BSP_EDGE_CAPTURE_EVENT_BUFFER_SIZE必须为2的整数次幂"
#endif

#if ((BSP_EDGE_CAPTURE_CONFIG_COUNTER_HZ == 0U) || \
     ((BSP_EDGE_CAPTURE_CONFIG_TIMER_INPUT_HZ % \
       BSP_EDGE_CAPTURE_CONFIG_COUNTER_HZ) != 0U))
#error "捕获定时器输入时钟必须能够整分频到2MHz"
#endif

/** @brief 固定边沿方向定义。 */
typedef enum
{
    BSP_EDGE_DIRECTION_FALLING = 0U,
    BSP_EDGE_DIRECTION_RISING = 1U,
    BSP_EDGE_DIRECTION_BOTH = 2U
} bsp_edge_direction_t;

/** @brief 单个硬件捕获通道的静态配置。 */
typedef struct
{
    uint32_t timer_periph;           /**< TIMER外设基地址。 */
    uint16_t channel;                /**< 普通CH或多模式MCH。 */
    uint32_t interrupt_enable;       /**< 通道中断使能位。 */
    uint32_t interrupt_flag;         /**< 通道捕获中断标志。 */
    uint32_t overcapture_flag;       /**< 通道过捕获标志。 */
    uint32_t signal_mask;            /**< 对应17路逻辑状态位。 */
    bsp_edge_direction_t direction;  /**< 该通道固定捕获方向。 */
} bsp_edge_channel_t;

/** @brief 一个同步捕获定时器的静态配置。 */
typedef struct
{
    uint32_t timer_periph;               /**< TIMER外设基地址。 */
    rcu_periph_enum clock;               /**< TIMER时钟门控。 */
    IRQn_Type irqn;                      /**< TIMER通道中断号。 */
    trigsel_periph_enum trigger_output;  /**< 本TIMER的ITI14路由目标。 */
} bsp_edge_timer_t;

/*
 * Note 1: 17路映射严格对应已确认文档。PH7、PB12、PD2原始信号分别通过
 *         飞线进入PH6、PH8、PG7；驱动不再读取原始三个无捕获能力的引脚。
 * Note 2: 按实板窗口末态和单沿现场确认，CLOSE使用触点L位下降沿，
 *         OPEN使用触点H位上升沿；每路只捕获对应的固定方向。
 *         PH13线圈比较器保持双沿；具体边沿语义由应用层按试验模式解释。
 */
static const bsp_edge_channel_t s_capture_channels[] = {
    {TIMER41, TIMER_MCH_0, TIMER_INT_MCH0, TIMER_INT_FLAG_MCH0,
     TIMER_FLAG_MCH0O, BSP_EDGE_CAPTURE_CMP1_1_BIT, BSP_EDGE_DIRECTION_FALLING},
    {TIMER4, TIMER_CH_1, TIMER_INT_CH1, TIMER_INT_FLAG_CH1,
     TIMER_FLAG_CH1O, BSP_EDGE_CAPTURE_CMP1_2_BIT, BSP_EDGE_DIRECTION_RISING},
    {TIMER42, TIMER_CH_0, TIMER_INT_CH0, TIMER_INT_FLAG_CH0,
     TIMER_FLAG_CH0O, BSP_EDGE_CAPTURE_CMP1_3_BIT, BSP_EDGE_DIRECTION_FALLING},
    {TIMER41, TIMER_CH_1, TIMER_INT_CH1, TIMER_INT_FLAG_CH1,
     TIMER_FLAG_CH1O, BSP_EDGE_CAPTURE_CMP1_4_BIT, BSP_EDGE_DIRECTION_RISING},
    {TIMER42, TIMER_CH_1, TIMER_INT_CH1, TIMER_INT_FLAG_CH1,
     TIMER_FLAG_CH1O, BSP_EDGE_CAPTURE_CMP2_1_BIT, BSP_EDGE_DIRECTION_FALLING},
    {TIMER30, TIMER_CH_1, TIMER_INT_CH1, TIMER_INT_FLAG_CH1,
     TIMER_FLAG_CH1O, BSP_EDGE_CAPTURE_CMP2_2_BIT, BSP_EDGE_DIRECTION_RISING},
    {TIMER2, TIMER_CH_0, TIMER_INT_CH0, TIMER_INT_FLAG_CH0,
     TIMER_FLAG_CH0O, BSP_EDGE_CAPTURE_CMP2_3_BIT, BSP_EDGE_DIRECTION_FALLING},
    {TIMER0, TIMER_CH_1, TIMER_INT_CH1, TIMER_INT_FLAG_CH1,
     TIMER_FLAG_CH1O, BSP_EDGE_CAPTURE_CMP2_4_BIT, BSP_EDGE_DIRECTION_RISING},
    {TIMER2, TIMER_CH_3, TIMER_INT_CH3, TIMER_INT_FLAG_CH3,
     TIMER_FLAG_CH3O, BSP_EDGE_CAPTURE_CMP3_1_BIT, BSP_EDGE_DIRECTION_FALLING},
    {TIMER7, TIMER_MCH_2, TIMER_INT_MCH2, TIMER_INT_FLAG_MCH2,
     TIMER_FLAG_MCH2O, BSP_EDGE_CAPTURE_CMP3_2_BIT, BSP_EDGE_DIRECTION_RISING},
    {TIMER2, TIMER_CH_1, TIMER_INT_CH1, TIMER_INT_FLAG_CH1,
     TIMER_FLAG_CH1O, BSP_EDGE_CAPTURE_CMP3_3_BIT, BSP_EDGE_DIRECTION_FALLING},
    {TIMER2, TIMER_CH_2, TIMER_INT_CH2, TIMER_INT_FLAG_CH2,
     TIMER_FLAG_CH2O, BSP_EDGE_CAPTURE_CMP3_4_BIT, BSP_EDGE_DIRECTION_RISING},
    {TIMER0, TIMER_CH_2, TIMER_INT_CH2, TIMER_INT_FLAG_CH2,
     TIMER_FLAG_CH2O, BSP_EDGE_CAPTURE_CMP4_1_BIT, BSP_EDGE_DIRECTION_FALLING},
    {TIMER0, TIMER_CH_0, TIMER_INT_CH0, TIMER_INT_FLAG_CH0,
     TIMER_FLAG_CH0O, BSP_EDGE_CAPTURE_CMP4_2_BIT, BSP_EDGE_DIRECTION_RISING},
    {TIMER7, TIMER_MCH_1, TIMER_INT_MCH1, TIMER_INT_FLAG_MCH1,
     TIMER_FLAG_MCH1O, BSP_EDGE_CAPTURE_CMP4_3_BIT, BSP_EDGE_DIRECTION_FALLING},
    {TIMER30, TIMER_CH_2, TIMER_INT_CH2, TIMER_INT_FLAG_CH2,
     TIMER_FLAG_CH2O, BSP_EDGE_CAPTURE_CMP4_4_BIT, BSP_EDGE_DIRECTION_RISING},
    {TIMER7, TIMER_MCH_0, TIMER_INT_MCH0, TIMER_INT_FLAG_MCH0,
     TIMER_FLAG_MCH0O, BSP_EDGE_CAPTURE_COIL_CMP_BIT, BSP_EDGE_DIRECTION_BOTH}
};

/** @brief 7个同步捕获定时器及其TIMER5_TRGO0路由目标。 */
static const bsp_edge_timer_t s_capture_timers[] = {
    {TIMER0, RCU_TIMER0, TIMER0_Channel_IRQn, TRIGSEL_OUTPUT_TIMER0_ITI14},
    {TIMER2, RCU_TIMER2, TIMER2_IRQn, TRIGSEL_OUTPUT_TIMER2_ITI14},
    {TIMER4, RCU_TIMER4, TIMER4_IRQn, TRIGSEL_OUTPUT_TIMER4_ITI14},
    {TIMER7, RCU_TIMER7, TIMER7_Channel_IRQn, TRIGSEL_OUTPUT_TIMER7_ITI14},
    {TIMER30, RCU_TIMER30, TIMER30_IRQn, TRIGSEL_OUTPUT_TIMER30_ITI14},
    {TIMER41, RCU_TIMER41, TIMER41_IRQn, TRIGSEL_OUTPUT_TIMER41_ITI14},
    {TIMER42, RCU_TIMER42, TIMER42_IRQn, TRIGSEL_OUTPUT_TIMER42_ITI14}
};

static volatile bsp_edge_capture_event_t
    s_edge_events[BSP_EDGE_CAPTURE_EVENT_BUFFER_SIZE];
static volatile uint16_t s_event_head;
static volatile uint16_t s_event_tail;
static volatile uint32_t s_capture_state;
static volatile uint32_t s_stopped_timestamp_us;
static volatile uint32_t s_ring_full_count;   /* 环形缓冲写满丢边沿次数。 */
static volatile uint32_t s_overcapture_count; /* 硬件过捕获(ISR未及时读CCR)次数。 */
static volatile uint8_t s_initialized;
static volatile uint8_t s_active;

/** @brief 返回静态捕获通道数量。 */
static uint32_t bsp_edge_capture_channel_count(void)
{
    return (uint32_t)(sizeof(s_capture_channels) / sizeof(s_capture_channels[0]));
}

/** @brief 返回同步捕获定时器数量。 */
static uint32_t bsp_edge_capture_timer_count(void)
{
    return (uint32_t)(sizeof(s_capture_timers) / sizeof(s_capture_timers[0]));
}

/**
 * @brief 将2MHz硬件计数转换为整数微秒。
 * @param capture_count 捕获寄存器中的0.5us计数。
 * @return 四舍五入后的微秒值。
 */
static uint32_t bsp_edge_capture_count_to_us(uint32_t capture_count)
{
    return (capture_count + 1U) / 2U;
}

/**
 * @brief 配置一个GPIO为定时器复用输入。
 * @param gpio_periph GPIO端口。
 * @param pin GPIO引脚位。
 * @param af 复用功能编号。
 */
static void bsp_edge_capture_gpio_af(uint32_t gpio_periph,
                                     uint32_t pin,
                                     uint32_t af)
{
    gpio_mode_set(gpio_periph, GPIO_MODE_AF, GPIO_PUPD_NONE, pin);
    gpio_output_options_set(gpio_periph, GPIO_OTYPE_PP, GPIO_OSPEED_85MHZ, pin);
    gpio_af_set(gpio_periph, af, pin);
}

/**
 * @brief 配置17路比较器输入的最终定时器复用引脚。
 *
 * Note 2: 三根飞线后的实际输入为PH6、PH8、PG7；其他引脚保持原理图连接。
 */
static void bsp_edge_capture_gpio_init(void)
{
    rcu_periph_clock_enable(RCU_GPIOA);
    rcu_periph_clock_enable(RCU_GPIOB);
    rcu_periph_clock_enable(RCU_GPIOC);
    rcu_periph_clock_enable(RCU_GPIOD);
    rcu_periph_clock_enable(RCU_GPIOG);
    rcu_periph_clock_enable(RCU_GPIOH);

    /*
     * Note 3: 三根原始信号线没有割断，而是分别并接到具备捕获能力的
     * PH6、PH8、PG7。显式保持PH7、PB12、PD2为无上下拉高阻输入，
     * 禁止原引脚输出级与比较器/飞线产生电气争用。
     */
    gpio_mode_set(GPIOH, GPIO_MODE_INPUT, GPIO_PUPD_NONE, GPIO_PIN_7);
    gpio_mode_set(GPIOB, GPIO_MODE_INPUT, GPIO_PUPD_NONE, GPIO_PIN_12);
    gpio_mode_set(GPIOD, GPIO_MODE_INPUT, GPIO_PUPD_NONE, GPIO_PIN_2);

    bsp_edge_capture_gpio_af(GPIOH, GPIO_PIN_6, GPIO_AF_7);
    bsp_edge_capture_gpio_af(GPIOH, GPIO_PIN_11, GPIO_AF_2);
    bsp_edge_capture_gpio_af(GPIOH, GPIO_PIN_8, GPIO_AF_7);
    bsp_edge_capture_gpio_af(GPIOD, GPIO_PIN_12, GPIO_AF_0);
    bsp_edge_capture_gpio_af(GPIOD, GPIO_PIN_13, GPIO_AF_0);
    bsp_edge_capture_gpio_af(GPIOG, GPIO_PIN_6, GPIO_AF_4);
    bsp_edge_capture_gpio_af(GPIOC, GPIO_PIN_6, GPIO_AF_2);
    bsp_edge_capture_gpio_af(GPIOA, GPIO_PIN_9, GPIO_AF_1);
    bsp_edge_capture_gpio_af(GPIOC, GPIO_PIN_9, GPIO_AF_2);
    bsp_edge_capture_gpio_af(GPIOH, GPIO_PIN_15, GPIO_AF_3);
    bsp_edge_capture_gpio_af(GPIOC, GPIO_PIN_7, GPIO_AF_2);
    bsp_edge_capture_gpio_af(GPIOC, GPIO_PIN_8, GPIO_AF_2);
    bsp_edge_capture_gpio_af(GPIOA, GPIO_PIN_10, GPIO_AF_1);
    bsp_edge_capture_gpio_af(GPIOA, GPIO_PIN_8, GPIO_AF_1);
    bsp_edge_capture_gpio_af(GPIOH, GPIO_PIN_14, GPIO_AF_3);
    bsp_edge_capture_gpio_af(GPIOG, GPIO_PIN_7, GPIO_AF_4);
    bsp_edge_capture_gpio_af(GPIOH, GPIO_PIN_13, GPIO_AF_3);
}

/**
 * @brief 根据静态方向生成GD32输入捕获极性。
 * @param direction 固定边沿方向。
 * @return TIMER_IC_POLARITY_*值。
 */
static uint16_t bsp_edge_capture_polarity(bsp_edge_direction_t direction)
{
    if(direction == BSP_EDGE_DIRECTION_RISING) {
        return TIMER_IC_POLARITY_RISING;
    }
    if(direction == BSP_EDGE_DIRECTION_FALLING) {
        return TIMER_IC_POLARITY_FALLING;
    }
    return TIMER_IC_POLARITY_BOTH_EDGE;
}

/**
 * @brief 配置TIMER5为同步主定时器，软件更新事件输出TRGO0脉冲。
 */
static void bsp_edge_capture_master_timer_init(void)
{
    timer_parameter_struct timer_parameter;
    uint32_t divider = BSP_EDGE_CAPTURE_CONFIG_TIMER_INPUT_HZ /
                       BSP_EDGE_CAPTURE_CONFIG_COUNTER_HZ;

    rcu_periph_clock_enable(RCU_TIMER5);
    timer_deinit(TIMER5);
    timer_struct_para_init(&timer_parameter);
    timer_parameter.prescaler = divider - 1U;
    timer_parameter.alignedmode = TIMER_COUNTER_EDGE;
    timer_parameter.counterdirection = TIMER_COUNTER_UP;
    timer_parameter.period = 0xFFFFU;
    timer_parameter.clockdivision = TIMER_CKDIV_DIV1;
    timer_parameter.repetitioncounter = 0U;
    timer_init(TIMER5, &timer_parameter);
    timer_master_output0_trigger_source_select(TIMER5,
                                                TIMER_TRI_OUT0_SRC_UPDATE);
    timer_disable(TIMER5);
}

/**
 * @brief 配置一个2MHz从定时器并将ITI14设为Restart+Event触发源。
 * @param timer_info 定时器静态描述。
 */
static void bsp_edge_capture_slave_timer_init(const bsp_edge_timer_t *timer_info)
{
    timer_parameter_struct timer_parameter;
    uint32_t divider = BSP_EDGE_CAPTURE_CONFIG_TIMER_INPUT_HZ /
                       BSP_EDGE_CAPTURE_CONFIG_COUNTER_HZ;

    rcu_periph_clock_enable(timer_info->clock);
    timer_deinit(timer_info->timer_periph);
    timer_struct_para_init(&timer_parameter);
    timer_parameter.prescaler = divider - 1U;
    timer_parameter.alignedmode = TIMER_COUNTER_EDGE;
    timer_parameter.counterdirection = TIMER_COUNTER_UP;
    timer_parameter.period = 0xFFFFU;
    /*
     * Note 31: CKDIV只分频数字滤波基准fDTS（300MHz/4=75MHz），不影响
     * 2MHz计数时钟。配合CAPFLT=0xF使滤波宽度约3.4us，进一步压制
     * 释放弹跳密集抖动（0.85us滤波+512缓冲后仍偶发整窗0x8溢出）。
     * 本设计不使用死区发生器，CKDIV无其他副作用。
     */
    timer_parameter.clockdivision = TIMER_CKDIV_DIV4;
    timer_parameter.repetitioncounter = 0U;
    timer_init(timer_info->timer_periph, &timer_parameter);
    timer_input_trigger_source_select(timer_info->timer_periph,
                                      TIMER_SMCFG_TRGSEL_ITI14);
    timer_slave_mode_select(timer_info->timer_periph,
                            TIMER_SLAVE_MODE_RESTART_EVENT);
    timer_disable(timer_info->timer_periph);
    nvic_irq_enable(timer_info->irqn,
                    BSP_EDGE_CAPTURE_CONFIG_IRQ_PRIORITY,
                    0U);
}

/**
 * @brief 配置一个普通或多模式硬件输入捕获通道。
 * @param channel 通道静态描述。
 */
static void bsp_edge_capture_channel_init(const bsp_edge_channel_t *channel)
{
    timer_ic_parameter_struct input_parameter;

    if(channel->channel >= TIMER_MCH_0) {
        /* Note 5: CTL2复位为MCH互补模式；该模式只允许CHx作为输入。
         * 必须先关闭MCH并切到独立模式，随后MCHxMS输入选择写入才会生效。 */
        switch(channel->channel) {
        case TIMER_MCH_0:
            TIMER_CHCTL2(channel->timer_periph) &= ~TIMER_CHCTL2_MCH0EN;
            break;
        case TIMER_MCH_1:
            TIMER_CHCTL2(channel->timer_periph) &= ~TIMER_CHCTL2_MCH1EN;
            break;
        case TIMER_MCH_2:
            TIMER_CHCTL2(channel->timer_periph) &= ~TIMER_CHCTL2_MCH2EN;
            break;
        default:
            break;
        }
        timer_multi_mode_channel_mode_config(
            channel->timer_periph,
            channel->channel,
            TIMER_MCH_MODE_INDEPENDENTLY);
    }

    timer_channel_input_struct_para_init(&input_parameter);
    input_parameter.icpolarity = bsp_edge_capture_polarity(channel->direction);
    input_parameter.icselection = TIMER_IC_SELECTION_DIRECTTI;
    input_parameter.icprescaler = TIMER_IC_PSC_DIV1;
    /* 数字滤波只对传统CHx通道生效；MCH通道在direct_input_force中单独写CAPFLT。 */
    input_parameter.icfilter = BSP_EDGE_CAPTURE_CONFIG_IC_FILTER;
    timer_input_capture_config(channel->timer_periph,
                               channel->channel,
                               &input_parameter);
    timer_channel_input_capture_prescaler_config(channel->timer_periph,
                                                  channel->channel,
                                                  TIMER_IC_PSC_DIV1);
    timer_interrupt_flag_clear(channel->timer_periph, channel->interrupt_flag);
    timer_flag_clear(channel->timer_periph, channel->overcapture_flag);
    timer_interrupt_enable(channel->timer_periph, channel->interrupt_enable);
}

/**
 * @brief 显式恢复MCH直接输入选择，规避标准库配置后MCHxMS读回为0。
 * @param channel 多模式捕获通道静态描述；普通CH不会调用本函数。
 * @return 1表示DIRECTTI读回正确，0表示硬件未接受配置。
 */
static uint8_t bsp_edge_capture_mch_direct_input_force(
    const bsp_edge_channel_t *channel)
{
    volatile uint32_t *mode_register;
    uint32_t mode_mask;
    uint32_t mode_value;
    uint32_t enable_mask;
    uint32_t capflt_shift;

    switch(channel->channel) {
    case TIMER_MCH_0:
        mode_register = &TIMER_MCHCTL0(channel->timer_periph);
        mode_mask = TIMER_MCHCTL0_MCH0MS;
        mode_value = TIMER_IC_SELECTION_DIRECTTI;
        enable_mask = TIMER_CHCTL2_MCH0EN;
        capflt_shift = 4U;
        break;
    case TIMER_MCH_1:
        mode_register = &TIMER_MCHCTL0(channel->timer_periph);
        mode_mask = TIMER_MCHCTL0_MCH1MS;
        mode_value = (uint32_t)TIMER_IC_SELECTION_DIRECTTI << 8U;
        enable_mask = TIMER_CHCTL2_MCH1EN;
        capflt_shift = 12U;
        break;
    case TIMER_MCH_2:
        mode_register = &TIMER_MCHCTL1(channel->timer_periph);
        mode_mask = TIMER_MCHCTL1_MCH2MS;
        mode_value = TIMER_IC_SELECTION_DIRECTTI;
        enable_mask = TIMER_CHCTL2_MCH2EN;
        capflt_shift = 4U;
        break;
    default:
        return 0U;
    }

    /* Note 6: MCHxMS仅允许在独立模式且对应捕获通道关闭时修改。 */
    TIMER_CHCTL2(channel->timer_periph) &= ~enable_mask;
    *mode_register = (*mode_register & ~mode_mask) | mode_value;
    /* 标准库timer_input_capture_config只写传统CHx寄存器，MCH滤波需在此单独配置。 */
    *mode_register = (*mode_register & ~(0xFU << capflt_shift))
                     | ((uint32_t)BSP_EDGE_CAPTURE_CONFIG_IC_FILTER << capflt_shift);
    TIMER_CHCTL2(channel->timer_periph) |= enable_mask;
    return ((*mode_register & mode_mask) == mode_value) ? 1U : 0U;
}

/** @brief 校验本设计实际使用的TIMER7/TIMER41四个MCH均为直接输入。 */
static uint8_t bsp_edge_capture_mch_modes_valid(void)
{
    return (((TIMER_CTL2(TIMER7) &
              (TIMER_CTL2_MCH0MSEL | TIMER_CTL2_MCH1MSEL |
               TIMER_CTL2_MCH2MSEL)) == 0U) &&
            ((TIMER_CTL2(TIMER41) & TIMER_CTL2_MCH0MSEL) == 0U) &&
            (((TIMER_MCHCTL0(TIMER7) & TIMER_MCHCTL0_MCH0MS) ==
              TIMER_IC_SELECTION_DIRECTTI) &&
             ((TIMER_MCHCTL0(TIMER7) & TIMER_MCHCTL0_MCH1MS) ==
              ((uint32_t)TIMER_IC_SELECTION_DIRECTTI << 8U)) &&
             ((TIMER_MCHCTL1(TIMER7) & TIMER_MCHCTL1_MCH2MS) ==
              TIMER_IC_SELECTION_DIRECTTI) &&
             ((TIMER_MCHCTL0(TIMER41) & TIMER_MCHCTL0_MCH0MS) ==
              TIMER_IC_SELECTION_DIRECTTI)) ? 1U : 0U);
}

/**
 * @brief 初始化TRIGSEL，将TIMER5_TRGO0并行路由至7个从TIMER的ITI14。
 */
static void bsp_edge_capture_trigger_route_init(void)
{
    uint32_t index;

    rcu_periph_clock_enable(RCU_TRIGSEL);
    for(index = 0U; index < bsp_edge_capture_timer_count(); index++) {
        trigsel_init(s_capture_timers[index].trigger_output,
                     TRIGSEL_INPUT_TIMER5_TRGO0);
    }
}

/** @brief 清除所有捕获通道的捕获与过捕获标志。 */
static void bsp_edge_capture_clear_all_flags(void)
{
    uint32_t index;

    for(index = 0U; index < bsp_edge_capture_channel_count(); index++) {
        timer_interrupt_flag_clear(s_capture_channels[index].timer_periph,
                                   s_capture_channels[index].interrupt_flag);
        timer_flag_clear(s_capture_channels[index].timer_periph,
                         s_capture_channels[index].overcapture_flag);
    }
}

/**
 * @brief 将一条硬件捕获事件写入单生产者/单消费者环形缓冲。
 * @param capture_count 2MHz捕获计数值。
 * @param signal_mask 信号逻辑位。
 * @param rising 非0表示上升沿，0表示下降沿。
 */
static void bsp_edge_capture_push_isr(uint32_t capture_count,
                                      uint32_t signal_mask,
                                      uint8_t rising)
{
    uint16_t head = s_event_head;
    uint16_t next_head =
        (uint16_t)((head + 1U) & BSP_EDGE_CAPTURE_EVENT_BUFFER_MASK);

    if(next_head == s_event_tail) {
        s_ring_full_count++;
        return;
    }

    if(rising != 0U) {
        s_capture_state |= signal_mask;
    } else {
        s_capture_state &= ~signal_mask;
    }
    s_edge_events[head].timestamp_us =
        bsp_edge_capture_count_to_us(capture_count);
    s_edge_events[head].timestamp_count = capture_count;
    s_edge_events[head].state_mask = s_capture_state;
    s_edge_events[head].changed_mask = signal_mask;
    s_edge_events[head].rising_mask = (rising != 0U) ? signal_mask : 0U;
    s_edge_events[head].falling_mask = (rising == 0U) ? signal_mask : 0U;
    __DMB();
    s_event_head = next_head;
}

/**
 * @brief 初始化硬件时间捕获模块。
 * @return bsp_edge_capture_status_t 初始化状态。
 */
bsp_edge_capture_status_t bsp_edge_capture_init(void)
{
    uint32_t index;

#if (BSP_EDGE_CAPTURE_CONFIG_INPUT_LEVEL_CONFIRMED == 0U)
    return BSP_EDGE_CAPTURE_ERROR_INPUT_LEVEL;
#endif

    if((BSP_EDGE_CAPTURE_CONFIG_TIMER_INPUT_HZ /
        BSP_EDGE_CAPTURE_CONFIG_COUNTER_HZ) == 0U) {
        return BSP_EDGE_CAPTURE_ERROR_CLOCK;
    }

    s_initialized = 0U;
    s_active = 0U;
    bsp_edge_capture_gpio_init();
    bsp_edge_capture_master_timer_init();
    bsp_edge_capture_trigger_route_init();
    for(index = 0U; index < bsp_edge_capture_timer_count(); index++) {
        bsp_edge_capture_slave_timer_init(&s_capture_timers[index]);
    }
    for(index = 0U; index < bsp_edge_capture_channel_count(); index++) {
        bsp_edge_capture_channel_init(&s_capture_channels[index]);
        if(s_capture_channels[index].channel >= TIMER_MCH_0) {
            if(bsp_edge_capture_mch_direct_input_force(
                   &s_capture_channels[index]) == 0U) {
                return BSP_EDGE_CAPTURE_ERROR_MCH_CONFIG;
            }
        }
    }
    if(bsp_edge_capture_mch_modes_valid() == 0U) {
        return BSP_EDGE_CAPTURE_ERROR_MCH_CONFIG;
    }

    s_event_head = 0U;
    s_event_tail = 0U;
    s_stopped_timestamp_us = 0U;
    s_ring_full_count = 0U;
    s_overcapture_count = 0U;
    s_capture_state = bsp_edge_capture_read_state();
    s_initialized = 1U;
    return BSP_EDGE_CAPTURE_OK;
}

/**
 * @brief 由TIMER5同步触发7个捕获计数器开始新窗口。
 * @return bsp_edge_capture_status_t 启动状态。
 */
bsp_edge_capture_status_t bsp_edge_capture_start(void)
{
    uint32_t index;

    if(s_initialized == 0U) {
        return BSP_EDGE_CAPTURE_ERROR_NOT_INITIALIZED;
    }
    if(s_active != 0U) {
        return BSP_EDGE_CAPTURE_ERROR_ACTIVE;
    }

    for(index = 0U; index < bsp_edge_capture_timer_count(); index++) {
        timer_disable(s_capture_timers[index].timer_periph);
        timer_counter_value_config(s_capture_timers[index].timer_periph, 0U);
    }
    timer_disable(TIMER5);
    timer_counter_value_config(TIMER5, 0U);
    bsp_edge_capture_clear_all_flags();
    s_event_head = 0U;
    s_event_tail = 0U;
    s_stopped_timestamp_us = 0U;
    s_ring_full_count = 0U;
    s_overcapture_count = 0U;
    s_capture_state = bsp_edge_capture_read_state();
    __DMB();
    s_active = 1U;

    /* Note 3: 先使能所有从TIMER等待触发，再用TIMER5更新事件统一归零启动。 */
    for(index = 0U; index < bsp_edge_capture_timer_count(); index++) {
        timer_enable(s_capture_timers[index].timer_periph);
    }
    timer_enable(TIMER5);
    timer_event_software_generate(TIMER5, TIMER_EVENT_SRC_UPG);
    timer_disable(TIMER5);
    return BSP_EDGE_CAPTURE_OK;
}

/** @brief 停止当前捕获窗口并冻结结束时间。 */
void bsp_edge_capture_stop(void)
{
    uint32_t index;

    if(s_active != 0U) {
        s_stopped_timestamp_us = bsp_edge_capture_count_to_us(
            (uint32_t)timer_counter_read(TIMER0));
    }
    s_active = 0U;
    __DMB();
    for(index = 0U; index < bsp_edge_capture_timer_count(); index++) {
        timer_disable(s_capture_timers[index].timer_periph);
    }
    bsp_edge_capture_clear_all_flags();
}

/**
 * @brief 清空停止状态下的事件和诊断。
 * @return bsp_edge_capture_status_t 清空状态。
 */
bsp_edge_capture_status_t bsp_edge_capture_reset(void)
{
    if(s_active != 0U) {
        return BSP_EDGE_CAPTURE_ERROR_ACTIVE;
    }
    s_event_head = 0U;
    s_event_tail = 0U;
    s_stopped_timestamp_us = 0U;
    s_ring_full_count = 0U;
    s_overcapture_count = 0U;
    s_capture_state = bsp_edge_capture_read_state();
    bsp_edge_capture_clear_all_flags();
    return BSP_EDGE_CAPTURE_OK;
}

/**
 * @brief 弹出最早的一条事件。
 * @param event 事件接收地址。
 * @return bsp_edge_capture_status_t 读取状态。
 */
bsp_edge_capture_status_t bsp_edge_capture_pop(bsp_edge_capture_event_t *event)
{
    uint16_t tail;

    if(event == NULL) {
        return BSP_EDGE_CAPTURE_ERROR_ARGUMENT;
    }
    tail = s_event_tail;
    if(tail == s_event_head) {
        return BSP_EDGE_CAPTURE_ERROR_EMPTY;
    }
    __DMB();
    event->timestamp_us = s_edge_events[tail].timestamp_us;
    event->timestamp_count = s_edge_events[tail].timestamp_count;
    event->state_mask = s_edge_events[tail].state_mask;
    event->changed_mask = s_edge_events[tail].changed_mask;
    event->rising_mask = s_edge_events[tail].rising_mask;
    event->falling_mask = s_edge_events[tail].falling_mask;
    s_event_tail =
        (uint16_t)((tail + 1U) & BSP_EDGE_CAPTURE_EVENT_BUFFER_MASK);
    return BSP_EDGE_CAPTURE_OK;
}

/**
 * @brief 读取飞线后的17路比较器当前状态。
 * @return 低16位为触点比较器，bit16为PH13线圈比较器。
 */
uint32_t bsp_edge_capture_read_state(void)
{
    uint32_t gpio_a = GPIO_ISTAT(GPIOA);
    uint32_t gpio_c = GPIO_ISTAT(GPIOC);
    uint32_t gpio_d = GPIO_ISTAT(GPIOD);
    uint32_t gpio_g = GPIO_ISTAT(GPIOG);
    uint32_t gpio_h = GPIO_ISTAT(GPIOH);
    uint32_t state = 0U;

    state |= (gpio_h & GPIO_PIN_6)  ? BSP_EDGE_CAPTURE_CMP1_1_BIT : 0U;
    state |= (gpio_h & GPIO_PIN_11) ? BSP_EDGE_CAPTURE_CMP1_2_BIT : 0U;
    state |= (gpio_h & GPIO_PIN_8)  ? BSP_EDGE_CAPTURE_CMP1_3_BIT : 0U;
    state |= (gpio_d & GPIO_PIN_12) ? BSP_EDGE_CAPTURE_CMP1_4_BIT : 0U;
    state |= (gpio_d & GPIO_PIN_13) ? BSP_EDGE_CAPTURE_CMP2_1_BIT : 0U;
    state |= (gpio_g & GPIO_PIN_6)  ? BSP_EDGE_CAPTURE_CMP2_2_BIT : 0U;
    state |= (gpio_c & GPIO_PIN_6)  ? BSP_EDGE_CAPTURE_CMP2_3_BIT : 0U;
    state |= (gpio_a & GPIO_PIN_9)  ? BSP_EDGE_CAPTURE_CMP2_4_BIT : 0U;
    state |= (gpio_c & GPIO_PIN_9)  ? BSP_EDGE_CAPTURE_CMP3_1_BIT : 0U;
    state |= (gpio_h & GPIO_PIN_15) ? BSP_EDGE_CAPTURE_CMP3_2_BIT : 0U;
    state |= (gpio_c & GPIO_PIN_7)  ? BSP_EDGE_CAPTURE_CMP3_3_BIT : 0U;
    state |= (gpio_c & GPIO_PIN_8)  ? BSP_EDGE_CAPTURE_CMP3_4_BIT : 0U;
    state |= (gpio_a & GPIO_PIN_10) ? BSP_EDGE_CAPTURE_CMP4_1_BIT : 0U;
    state |= (gpio_a & GPIO_PIN_8)  ? BSP_EDGE_CAPTURE_CMP4_2_BIT : 0U;
    state |= (gpio_h & GPIO_PIN_14) ? BSP_EDGE_CAPTURE_CMP4_3_BIT : 0U;
    state |= (gpio_g & GPIO_PIN_7)  ? BSP_EDGE_CAPTURE_CMP4_4_BIT : 0U;
    state |= (gpio_h & GPIO_PIN_13) ? BSP_EDGE_CAPTURE_COIL_CMP_BIT : 0U;
    return state;
}

/** @brief 返回未消费事件数量。 */
uint16_t bsp_edge_capture_event_count(void)
{
    return (uint16_t)((s_event_head - s_event_tail) &
                      BSP_EDGE_CAPTURE_EVENT_BUFFER_MASK);
}

/** @brief 返回软件缓冲和硬件过捕获累计次数总和。 */
uint32_t bsp_edge_capture_overflow_count(void)
{
    return s_ring_full_count + s_overcapture_count;
}

/** @brief 返回环形缓冲写满丢边沿次数（区分容量不足）。 */
uint32_t bsp_edge_capture_ring_full_count(void)
{
    return s_ring_full_count;
}

/** @brief 返回硬件过捕获次数（区分中断负载不足）。 */
uint32_t bsp_edge_capture_overcapture_count(void)
{
    return s_overcapture_count;
}

/** @brief 返回当前或冻结的统一微秒时间。 */
uint32_t bsp_edge_capture_timestamp_us(void)
{
    if(s_active != 0U) {
        return bsp_edge_capture_count_to_us(
            (uint32_t)timer_counter_read(TIMER0));
    }
    return s_stopped_timestamp_us;
}

/** @brief 返回捕获窗口运行状态。 */
uint8_t bsp_edge_capture_is_active(void)
{
    return s_active;
}

/**
 * @brief 处理一个TIMER的全部已启用捕获通道。
 * @param timer_periph 触发中断的TIMER外设。
 */
void bsp_edge_capture_timer_irq_handler(uint32_t timer_periph)
{
    uint32_t index;

    for(index = 0U; index < bsp_edge_capture_channel_count(); index++) {
        const bsp_edge_channel_t *channel = &s_capture_channels[index];
        uint32_t capture_count;
        uint8_t rising;

        if(channel->timer_periph != timer_periph) {
            continue;
        }
        if(SET == timer_flag_get(timer_periph, channel->overcapture_flag)) {
            timer_flag_clear(timer_periph, channel->overcapture_flag);
            s_overcapture_count++;
        }
        if(RESET == timer_interrupt_flag_get(timer_periph,
                                              channel->interrupt_flag)) {
            continue;
        }
        capture_count = timer_channel_capture_value_register_read(
            timer_periph, channel->channel);
        timer_interrupt_flag_clear(timer_periph, channel->interrupt_flag);
        if(s_active == 0U) {
            continue;
        }

        if(channel->direction == BSP_EDGE_DIRECTION_BOTH) {
            rising = ((bsp_edge_capture_read_state() & channel->signal_mask) != 0U)
                         ? 1U : 0U;
        } else {
            rising = (channel->direction == BSP_EDGE_DIRECTION_RISING) ? 1U : 0U;
        }
        bsp_edge_capture_push_isr(capture_count, channel->signal_mask, rising);
    }
}
