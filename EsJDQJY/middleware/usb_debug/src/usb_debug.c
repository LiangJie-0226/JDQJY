#include "usb_debug.h"                                                                /* 引入 USB 调试模块头文件。 */
#include "cdc_acm_core.h"                                                             /* 引入 CDC ACM 类驱动定义。 */
#include "drv_usb_hw.h"                                                               /* 引入 USB 硬件抽象层接口。 */
#include "drv_usbd_int.h"                                                             /* 引入 USB 设备中断服务函数声明。 */
#include "usbd_core.h"                                                                /* 引入 USB 设备核心接口。 */
#include "usb_conf.h"                                                                 /* 引入 USB 端点与 FIFO 配置。 */
#include "systick.h"                                                                  /* 引入系统节拍接口以提供延时能力。 */
#include "FreeRTOS.h"                                                                 /* 使用BASEPRI临界区，允许高优先级采样中断继续运行。 */
#include "task.h"                                                                     /* 引入taskENTER/EXIT_CRITICAL临界区接口。 */

usb_core_driver g_usb_cdc_dev;                                                        /* 定义全局 USB CDC 设备驱动对象。 */
static void (*s_receiver)(const uint8_t *, uint16_t);
static uint8_t g_usb_rx_armed = 0U;                                                   /* 定义 USB OUT 端点是否已重新武装的状态标志。 */

/* 发送环形缓冲区，用于缓冲大量调试日志，避免任务阻塞等待 USB 发送完成。 */
#define USB_DEBUG_TX_BUF_SIZE          8192U                                         /* 使用8KB环形缓冲容纳单轮全部指标和步骤日志。 */
static uint8_t tx_buf[USB_DEBUG_TX_BUF_SIZE];                                         /* 定义发送环形缓冲区实体。 */
static volatile uint16_t tx_head = 0U;                                                /* 定义缓冲区写入索引。 */
static volatile uint16_t tx_tail = 0U;                                                /* 定义缓冲区读出索引。 */

/*
 * USB端点发送是异步操作：usbd_ep_send()返回时，USB控制器可能尚未读取完
 * 本包数据。因此发送缓冲不能定义为usb_debug_poll()的局部数组，否则函数
 * 返回后栈空间会被其他任务覆盖，PC端就会收到随机控制字符和乱码。
 * 该静态数组只在cdc->packet_sent置位后才会装入下一包，整个发送期间始终有效。
 */
static uint8_t tx_packet[USB_CDC_DATA_PACKET_SIZE];
static uint8_t fault_packet[USB_CDC_DATA_PACKET_SIZE];                               /* HardFault专用独立端点包，避免覆盖正常发送包。 */

static void usb_debug_fault_hex32(uint8_t *destination, uint32_t value)
{
    static const uint8_t hex[] = "0123456789ABCDEF";
    uint32_t index;

    for(index = 0U; index < 8U; index++) {
        destination[index] = hex[(value >> (28U - (index * 4U))) & 0x0FU];
    }
}

void pllusb_rcu_config(uint32_t usb_periph)                                           /* 实现库要求的 USB PLL 时钟弱符号兼容函数。 */
{                                                                                    /* 打开 USB PLL 时钟兼容函数体。 */
    (void)usb_periph;                                                                 /* 当前方案使用 IRC48M，因此忽略输入参数。 */
}                                                                                    /* 结束 USB PLL 时钟兼容函数体。 */

void usb_rcu_config(void)                                                             /* 实现 USB 外设时钟初始化函数。 */
{                                                                                    /* 打开 USB 外设时钟初始化函数体。 */
    rcu_periph_clock_enable(RCU_USBHS0);                                              /* 使能 USBHS0 外设时钟。 */
    rcu_osci_on(RCU_IRC48M);                                                          /* 打开片内 48MHz 振荡器为 USB 提供时钟源。 */
    while(SUCCESS != rcu_osci_stab_wait(RCU_IRC48M))                                  /* 等待 48MHz 振荡器稳定。 */
    {                                                                                /* 打开振荡器稳定等待循环体。 */
    }                                                                                /* 结束振荡器稳定等待循环体。 */
    rcu_usb48m_clock_config(IDX_USBHS0, RCU_USB48MSRC_IRC48M);                       /* 将 USB48M 时钟源切换到 IRC48M。 */
    rcu_usbhs_clock_config(IDX_USBHS0, RCU_USBHSSEL_48M);                             /* 将 USBHS0 工作时钟选择为 48MHz。 */
    rcu_usbhs_clock_selection_enable(IDX_USBHS0);                                     /* 使能 USBHS0 时钟源选择结果。 */
}                                                                                    /* 结束 USB 外设时钟初始化函数体。 */

void usb_gpio_config(void)                                                            /* 实现 USB 引脚初始化函数。 */
{                                                                                    /* 打开 USB 引脚初始化函数体。 */
    rcu_periph_clock_enable(RCU_GPIOB);                                               /* 使能 USB 调试口所在 GPIOB 时钟。 */
    gpio_mode_set(USBHS0_DM_GPIO_PORT, GPIO_MODE_AF, GPIO_PUPD_NONE, USBHS0_DM_GPIO_PIN); /* 配置 USB DM 引脚为复用功能模式。 */
    gpio_mode_set(USBHS0_DP_GPIO_PORT, GPIO_MODE_AF, GPIO_PUPD_NONE, USBHS0_DP_GPIO_PIN); /* 配置 USB DP 引脚为复用功能模式。 */
    gpio_output_options_set(USBHS0_DM_GPIO_PORT, GPIO_OTYPE_PP, GPIO_OSPEED_100_220MHZ, USBHS0_DM_GPIO_PIN); /* 配置 USB DM 引脚输出能力。 */
    gpio_output_options_set(USBHS0_DP_GPIO_PORT, GPIO_OTYPE_PP, GPIO_OSPEED_100_220MHZ, USBHS0_DP_GPIO_PIN); /* 配置 USB DP 引脚输出能力。 */
    gpio_af_set(USBHS0_DM_GPIO_PORT, USBHS0_GPIO_AF, USBHS0_DM_GPIO_PIN);            /* 设置 USB DM 引脚的复用功能编号。 */
    gpio_af_set(USBHS0_DP_GPIO_PORT, USBHS0_GPIO_AF, USBHS0_DP_GPIO_PIN);            /* 设置 USB DP 引脚的复用功能编号。 */
}                                                                                    /* 结束 USB 引脚初始化函数体。 */

void usb_intr_config(void)                                                            /* 实现 USB 中断初始化函数。 */
{                                                                                    /* 打开 USB 中断初始化函数体。 */
    nvic_irq_enable(USBHS0_IRQn, 6U, 0U);                                             /* 使能 USBHS0 全局中断并设置适中的优先级。 */
}                                                                                    /* 结束 USB 中断初始化函数体。 */

void usb_timer_init(void)                                                             /* 实现 USB 库需要的定时器初始化空函数。 */
{                                                                                    /* 打开 USB 定时器初始化函数体。 */
}                                                                                    /* 结束 USB 定时器初始化函数体。 */

void usb_udelay(const uint32_t usec)                                                  /* 实现 USB 库所需的微秒延时函数。 */
{                                                                                    /* 打开 USB 微秒延时函数体。 */
    uint32_t count = (SystemCoreClock / 1000000U) * usec / 6U;                        /* 根据当前主频粗略换算出循环次数。 */
    while(count-- > 0U)                                                               /* 使用 NOP 循环完成短微秒延时。 */
    {                                                                                /* 打开微秒延时循环体。 */
        __NOP();                                                                      /* 执行一条空操作指令稳定延时粒度。 */
    }                                                                                /* 结束微秒延时循环体。 */
}                                                                                    /* 结束 USB 微秒延时函数体。 */

void usb_mdelay(const uint32_t msec)                                                  /* 实现 USB 库所需的毫秒延时函数。 */
{                                                                                    /* 打开 USB 毫秒延时函数体。 */
    systick_delay_ms(msec);                                                           /* 复用系统节拍模块提供的毫秒忙等待延时。 */
}                                                                                    /* 结束 USB 毫秒延时函数体。 */

void usb_debug_init(void)                                                             /* 实现 USB 调试口初始化函数。 */
{                                                                                    /* 打开 USB 调试口初始化函数体。 */
    usb_rcu_config();                                                                 /* 先初始化 USB 外设时钟。 */
    usb_gpio_config();                                                                /* 再初始化 USB 数据引脚复用。 */
    usb_intr_config();                                                                /* 继续配置 USB 中断控制器。 */
    usb_para_init(&g_usb_cdc_dev, USBHS0, USB_SPEED_FULL);                           /* 初始化 USB 核心底层参数并选择全速模式。 */
    usbd_init(&g_usb_cdc_dev, &cdc_desc, &cdc_class);                                 /* 启动 CDC ACM 设备类枚举流程。 */
    g_usb_rx_armed = 0U;                                                              /* 清零接收武装标志等待后续轮询重新接收。 */
}                                                                                    /* 结束 USB 调试口初始化函数体。 */

void usb_debug_poll(void)                                                             /* 实现 USB 调试口轮询服务函数。 */
{                                                                                    /* 打开 USB 调试口轮询服务函数体。 */
    usb_cdc_handler *cdc = (usb_cdc_handler *)g_usb_cdc_dev.dev.class_data[CDC_COM_INTERFACE]; /* 获取 CDC 类运行时控制块指针。 */
    if((g_usb_cdc_dev.dev.cur_status == USBD_CONFIGURED) && (cdc != NULL))            /* 仅在 USB 已经配置完成且控制块有效时继续。 */
    {                                                                                /* 打开 USB 已配置判断分支。 */
        /* 发送轮询：当上一包已发送完成且环形缓冲区有待发数据时，取出一包提交给 USB 库。 */
        if((cdc->packet_sent != 0U) && (tx_head != tx_tail))                          /* 判断发送空闲且缓冲区非空。 */
        {                                                                            /* 打开发送消费分支。 */
            uint16_t len = 0U;                                                        /* 定义本次实际取出的字节数。 */
            while((len < USB_CDC_DATA_PACKET_SIZE) && (tx_head != tx_tail))          /* 持续取数直到装满一包或缓冲区空。 */
            {                                                                        /* 打开取数循环体。 */
                tx_packet[len++] = tx_buf[tx_tail];                                   /* 拷入发送期间保持有效的静态端点缓冲。 */
                tx_tail = (tx_tail + 1U) % USB_DEBUG_TX_BUF_SIZE;                    /* 更新读出索引。 */
            }                                                                        /* 结束取数循环体。 */
            if(len > 0U)                                                              /* 仅在确实取到数据时才提交发送。 */
            {                                                                        /* 打开提交发送分支。 */
                cdc->packet_sent = 0U;                                                /* 清除发送完成标志，标记本次发送已提交。 */
                usbd_ep_send(&g_usb_cdc_dev, CDC_DATA_IN_EP, tx_packet, len);        /* 提交持久缓冲，直到packet_sent置位前不得覆盖。 */
            }                                                                        /* 结束提交发送分支。 */
        }                                                                            /* 结束发送消费分支。 */

        if(s_receiver != NULL && (g_usb_rx_armed == 0U || cdc->packet_receive != 0U)) {
            if(g_usb_rx_armed != 0U && cdc->receive_length != 0U) {
                s_receiver(cdc->data, (uint16_t)cdc->receive_length);
            }
            cdc->packet_receive = 0U;
            cdc->receive_length = 0U;
            g_usb_rx_armed = 1U;
            usbd_ep_recev(&g_usb_cdc_dev, CDC_DATA_OUT_EP, cdc->data, USB_CDC_DATA_PACKET_SIZE);
        }
    }                                                                                /* 结束 USB 已配置判断分支。 */
}                                                                                    /* 结束 USB 调试口轮询服务函数体。 */

uint16_t usb_debug_write(const uint8_t *data, uint16_t length)                        /* 实现 USB 调试口发送函数。 */
{                                                                                    /* 打开 USB 调试口发送函数体。 */
    usb_cdc_handler *cdc = (usb_cdc_handler *)g_usb_cdc_dev.dev.class_data[CDC_COM_INTERFACE]; /* 获取 CDC 类运行时控制块指针。 */
    if((g_usb_cdc_dev.dev.cur_status != USBD_CONFIGURED) || (cdc == NULL))            /* 如果 USB 尚未枚举成功则直接返回 0。 */
    {                                                                                /* 打开 USB 未就绪判断分支。 */
        return 0U;                                                                    /* 返回 0 表示本次发送没有真正发出。 */
    }                                                                                /* 结束 USB 未就绪判断分支。 */

    uint16_t written = 0U;                                                            /* 定义本次实际写入缓冲区的字节数。 */
    /*
     * Note 1: USBHS0中断优先级为6，FreeRTOS临界区的BASEPRI阈值为5，
     * 因而能保护tx_head/tx_tail且不会屏蔽优先级2/3的ADS1278 DMA/DRDY。
     * 禁止在整段日志复制期间使用PRIMASK全局关中断，否则会形成毫秒级SCLK空洞。
     */
    taskENTER_CRITICAL();                                                             /* 屏蔽USB和任务切换，保留高优先级采样中断。 */
    while(written < length)                                                           /* 循环尝试将待发送数据全部拷贝到环形缓冲区。 */
    {                                                                                /* 打开拷贝循环体。 */
        uint16_t next = (tx_head + 1U) % USB_DEBUG_TX_BUF_SIZE;                      /* 计算写入后的下一个索引位置。 */
        if(next == tx_tail)                                                           /* 如果缓冲区已满则停止写入。 */
        {                                                                            /* 打开缓冲区满判断分支。 */
            break;                                                                    /* 丢弃剩余数据，确保任务永不阻塞。 */
        }                                                                            /* 结束缓冲区满判断分支。 */
        tx_buf[tx_head] = data[written];                                              /* 将当前字节写入环形缓冲区头部。 */
        tx_head = next;                                                               /* 更新写入索引。 */
        written++;                                                                    /* 增加已写入计数。 */
    }                                                                                /* 结束拷贝循环体。 */
    taskEXIT_CRITICAL();                                                              /* 恢复BASEPRI，允许USB中断继续发送。 */
    return written;                                                                   /* 返回实际写入缓冲区的字节数。 */
}                                                                                    /* 结束 USB 调试口发送函数体。 */

void usb_debug_fault_report(uint32_t cfsr,
                            uint32_t hfsr,
                            uint32_t bfar,
                            uint32_t pc)
{
    static const uint8_t prefix[] = "[FAULT] C=";
    uint32_t index = 0U;
    uint32_t delay_count;

    /* USB未完成枚举时不能访问CDC IN端点。 */
    if(g_usb_cdc_dev.dev.cur_status != USBD_CONFIGURED) {
        return;
    }

    while(index < (sizeof(prefix) - 1U)) {
        fault_packet[index] = prefix[index];
        index++;
    }
    usb_debug_fault_hex32(&fault_packet[index], cfsr); index += 8U;
    fault_packet[index++] = ' '; fault_packet[index++] = 'H'; fault_packet[index++] = '=';
    usb_debug_fault_hex32(&fault_packet[index], hfsr); index += 8U;
    fault_packet[index++] = ' '; fault_packet[index++] = 'B'; fault_packet[index++] = '=';
    usb_debug_fault_hex32(&fault_packet[index], bfar); index += 8U;
    fault_packet[index++] = ' '; fault_packet[index++] = 'P'; fault_packet[index++] = '=';
    usb_debug_fault_hex32(&fault_packet[index], pc); index += 8U;
    fault_packet[index++] = '\r'; fault_packet[index++] = '\n';

    /*
     * HardFault可能打断了正常CDC包的发送。先等待该包在USB硬件层结束，
     * 避免在IN端点仍忙时提交故障包而被驱动直接丢弃。这里不能使用
     * FreeRTOS延时，也不能依赖USB中断回调，只能使用固定NOP等待。
     */
    for(delay_count = 0U; delay_count < 30000000U; delay_count++) {
        __NOP();
    }

    /* 单包直接提交端点，再等待主机完成接收。 */
    usbd_ep_send(&g_usb_cdc_dev, CDC_DATA_IN_EP, fault_packet, (uint16_t)index);
    for(delay_count = 0U; delay_count < 60000000U; delay_count++) {
        __NOP();
    }
}

uint8_t usb_debug_ready(void)                                                         /* 实现 USB 调试口就绪状态查询函数。 */
{                                                                                    /* 打开 USB 调试口就绪状态查询函数体。 */
    return (g_usb_cdc_dev.dev.cur_status == USBD_CONFIGURED) ? 1U : 0U;              /* 通过 USB 设备当前枚举状态判断 CDC 是否可用。 */
}                                                                                    /* 结束 USB 调试口就绪状态查询函数体。 */

void usb_debug_irq_handler(void)                                                      /* 实现 USB 中断服务封装函数。 */
{                                                                                    /* 打开 USB 中断服务封装函数体。 */
    usbd_isr(&g_usb_cdc_dev);                                                         /* 将 USBHS0 中断转交给 USB 设备库统一处理。 */
}                                                                                    /* 结束 USB 中断服务封装函数体。 */

void usb_debug_set_receiver(void (*receiver)(const uint8_t *, uint16_t))
{
    s_receiver = receiver;
}

uint16_t usb_debug_write_frame(const uint8_t *data, uint16_t length)
{
    uint16_t written = 0U;
    taskENTER_CRITICAL();
    const uint16_t free_bytes = (tx_tail + USB_DEBUG_TX_BUF_SIZE - tx_head - 1U)
                                % USB_DEBUG_TX_BUF_SIZE;
    if(length <= free_bytes) {
        written = usb_debug_write(data, length);
    }
    taskEXIT_CRITICAL();
    return written;
}
