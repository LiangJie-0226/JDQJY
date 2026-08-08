#ifndef LWIPOPTS_H
#define LWIPOPTS_H

extern unsigned int sys_now(void);

#define NO_SYS                              0
#define SYS_LIGHTWEIGHT_PROT                1
#define MEM_ALIGNMENT                       4
#define MEM_SIZE                            (48 * 1024)
#define MEMP_NUM_PBUF                       24
#define MEMP_NUM_TCP_PCB                    8
#define MEMP_NUM_TCP_PCB_LISTEN             4
#define MEMP_NUM_TCP_SEG                    32
#define MEMP_NUM_SYS_TIMEOUT                12
#define PBUF_POOL_SIZE                      24
#define PBUF_POOL_BUFSIZE                   1524
#define LWIP_ARP                            1
#define ARP_TABLE_SIZE                      8
#define LWIP_ETHERNET                       1
#define LWIP_NETIF_STATUS_CALLBACK          1
#define LWIP_NETIF_LINK_CALLBACK            1
#define LWIP_IPV4                           1
#define LWIP_ICMP                           1
#define LWIP_DHCP                           0
#define LWIP_DNS                            1
#define LWIP_UDP                            1
#define LWIP_TCP                            1
#define TCP_MSS                             1460
#define TCP_SND_BUF                         (8 * TCP_MSS)
#define TCP_WND                             (8 * TCP_MSS)
#define TCPIP_THREAD_STACKSIZE              1536
#define TCPIP_THREAD_PRIO                   2
#define DEFAULT_THREAD_STACKSIZE            1536
#define DEFAULT_THREAD_PRIO                 2
#define LWIP_NETCONN                        1
#define LWIP_SOCKET                         1
#define LWIP_PROVIDE_ERRNO                  1
#define LWIP_RAND()                         ((unsigned int)sys_now())
#define LWIP_SO_RCVTIMEO                    1
#define LWIP_SO_SNDTIMEO                    1
#define LWIP_SO_RCVBUF                      1
#define SO_REUSE                            1
#define WITH_RTOS                           1
#define LWIP_TIMEVAL_PRIVATE                1
#define TCPIP_MBOX_SIZE                     16
#define DEFAULT_TCP_RECVMBOX_SIZE           16
#define DEFAULT_UDP_RECVMBOX_SIZE           16
#define DEFAULT_ACCEPTMBOX_SIZE             16

#define LWIP_FREERTOS_THREAD_STACKSIZE_IS_STACKWORDS    1
#define LWIP_FREERTOS_CHECK_CORE_LOCKING    0

#endif
