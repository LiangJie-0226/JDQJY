#include "tcp_client.h"                                                               /* 引入 TCP 客户端抽象头文件。 */
#include "lwip/sockets.h"                                                             /* 引入 lwIP BSD socket 接口头文件。 */
#include "lwip/errno.h"                                                               /* 引入 lwIP errno 定义。 */
#include <string.h>                                                                   /* 引入字符串和内存操作函数声明。 */
#include "FreeRTOS.h"                                                                 /* 引入 FreeRTOS 核心头文件。 */
#include "task.h"                                                                     /* 引入 FreeRTOS 任务 API。 */

static int32_t tcp_client_lwip_connect(tcp_client_t *client)                          /* 实现 lwIP 分支连接函数。 */
{                                                                                    /* 打开 lwIP 分支连接函数体。 */
    struct sockaddr_in remote_addr;                                                   /* 定义 lwIP socket 连接地址结构。 */
    client->handle = lwip_socket(AF_INET, SOCK_STREAM, IPPROTO_IP);                   /* 创建一个 lwIP TCP socket 句柄。 */
    if(client->handle < 0)                                                            /* 判断 socket 创建是否失败。 */
    {                                                                                /* 打开 lwIP Socket 创建失败分支。 */
        client->state = TCP_CLIENT_STATE_ERROR;                                        /* 标记当前客户端进入错误状态。 */
        client->last_error = 3U;                                                      /* 记录错误码 3 表示 lwIP Socket 创建失败。 */
        return -1;                                                                     /* 返回失败结果。 */
    }                                                                                /* 结束 lwIP Socket 创建失败分支。 */
    /* 将 socket 设置为非阻塞模式，防止 lwip_connect 在 TCP 握手期间阻塞整个任务。 */
    lwip_fcntl(client->handle, F_SETFL, O_NONBLOCK);
    memset(&remote_addr, 0, sizeof(remote_addr));                                     /* 将目标地址结构体清零。 */
    remote_addr.sin_family = AF_INET;                                                 /* 设置地址族为 IPv4。 */
    remote_addr.sin_port = PP_HTONS(client->config.remote_port);                      /* 设置目标服务器端口号。 */
    remote_addr.sin_addr.s_addr = PP_HTONL(
        ((uint32_t)client->config.remote_ip[0] << 24) |
        ((uint32_t)client->config.remote_ip[1] << 16) |
        ((uint32_t)client->config.remote_ip[2] << 8)  |
        ((uint32_t)client->config.remote_ip[3]));                                     /* 拼装目标 IPv4 地址。 */
    if(lwip_connect(client->handle, (struct sockaddr *)&remote_addr, sizeof(remote_addr)) != 0) /* 发起 lwIP TCP 连接请求。 */
    {                                                                                /* 打开 lwIP 连接返回非零分支。 */
        if(errno == EINPROGRESS)                                                       /* 非阻塞连接正在后台进行。 */
        {                                                                            /* 打开连接进行中分支。 */
            client->state = TCP_CLIENT_STATE_CONNECTING;                               /* 标记为连接中，由 poll 跟踪后续握手。 */
            client->last_error = 0U;                                                     /* 清除旧错误码 */
            return 0;                                                                 /* 返回 0 表示连接流程已启动。 */
        }                                                                            /* 结束连接进行中分支。 */
        client->state = TCP_CLIENT_STATE_ERROR;                                        /* 标记当前客户端进入错误状态。 */
        client->last_error = 4U;                                                      /* 记录错误码 4 表示 lwIP 连接失败。 */
        lwip_close(client->handle);                                                   /* 关闭失败的 socket 资源。 */
        client->handle = -1;                                                          /* 重置句柄为无效值。 */
        return -1;                                                                     /* 返回失败结果。 */
    }                                                                                /* 结束 lwIP 连接返回非零分支。 */
    client->state = TCP_CLIENT_STATE_CONNECTED;                                        /* 标记 lwIP 客户端连接成功。 */
    client->last_error = 0U;                                                           /* 清除旧错误码 */
    return 0;                                                                         /* 返回 0 表示连接建立成功。 */
}                                                                                    /* 结束 lwIP 分支连接函数体。 */

static int32_t tcp_client_lwip_send(tcp_client_t *client, const uint8_t *data, uint16_t len) /* 实现 lwIP 分支发送函数。 */
{                                                                                    /* 打开 lwIP 分支发送函数体。 */
    return lwip_send(client->handle, data, len, MSG_DONTWAIT);                        /* 非阻塞发送：TX 缓冲区满时立即返回，不阻塞任务。 */
}                                                                                    /* 结束 lwIP 分支发送函数体。 */

static int32_t tcp_client_lwip_recv(tcp_client_t *client, uint8_t *buffer, uint16_t len) /* 实现 lwIP 分支接收函数。 */
{                                                                                    /* 打开 lwIP 分支接收函数体。 */
    return lwip_recv(client->handle, buffer, len, MSG_DONTWAIT);                      /* 调用 lwIP 非阻塞 socket API 接收数据。 */
}                                                                                    /* 结束 lwIP 分支接收函数体。 */

static void tcp_client_lwip_disconnect(tcp_client_t *client)                          /* 实现 lwIP 分支断开函数。 */
{                                                                                    /* 打开 lwIP 分支断开函数体。 */
    if(client->handle >= 0)                                                           /* 对 lwIP 句柄做有效性检查。 */
    {                                                                                /* 打开 lwIP 断开分支。 */
        lwip_close(client->handle);                                                   /* 关闭 lwIP socket 资源。 */
        client->handle = -1;                                                          /* 将句柄恢复为无效值。 */
    }                                                                                /* 结束 lwIP 断开分支。 */
    client->state = TCP_CLIENT_STATE_IDLE;                                            /* 将客户端状态恢复为空闲状态。 */
}                                                                                    /* 结束 lwIP 分支断开函数体。 */

static void tcp_client_lwip_poll(tcp_client_t *client)                                /* 实现 lwIP 分支状态轮询函数。 */
{                                                                                    /* 打开 lwIP 分支状态轮询函数体。 */
    int so_error;                                                                     /* 用于获取 socket 错误状态。 */
    socklen_t optlen;                                                                 /* getsockopt 选项长度。 */

    /* 0. 句柄无效：直接标记错误 */
    if(client->handle < 0) {
        client->state = TCP_CLIENT_STATE_ERROR;
        client->last_error = 6U;                                                      /* 记录错误码 6 表示 lwIP 句柄失效。 */
        return;
    }

    /* 1. CONNECTING 状态：用二次 connect() 探测真实连接状态
     *    lwIP 在非阻塞 socket 上二次 connect 的行为：
     *    - 仍在握手 → 返回 ERR_ALREADY (errno=EALREADY)
     *    - 已连接   → 返回 ERR_ISCONN (errno=EISCONN)
     *    - 失败     → 返回真实错误码 (ETIMEDOUT/ECONNREFUSED 等)
     *    这比 getsockopt(SO_ERROR) 可靠，因为 SO_ERROR 调用一次就清除。
     */
    if(client->state == TCP_CLIENT_STATE_CONNECTING) {
        static uint32_t connect_start_tick = 0;
        static uint8_t connect_started = 0;
        if(!connect_started) {
            connect_started = 1;
            connect_start_tick = (uint32_t)xTaskGetTickCount();
        }

        struct sockaddr_in remote_addr;
        memset(&remote_addr, 0, sizeof(remote_addr));
        remote_addr.sin_family = AF_INET;
        remote_addr.sin_port = PP_HTONS(client->config.remote_port);
        remote_addr.sin_addr.s_addr = PP_HTONL(
            ((uint32_t)client->config.remote_ip[0] << 24) |
            ((uint32_t)client->config.remote_ip[1] << 16) |
            ((uint32_t)client->config.remote_ip[2] << 8)  |
            ((uint32_t)client->config.remote_ip[3]));

        if(lwip_connect(client->handle, (struct sockaddr *)&remote_addr, sizeof(remote_addr)) == 0) {
            /* 极少发生：非阻塞 connect 瞬间完成 */
            client->state = TCP_CLIENT_STATE_CONNECTED;
            client->last_error = 0U;
            connect_started = 0;
        } else {
            if(errno == EISCONN) {
                /* 已连接 */
                client->state = TCP_CLIENT_STATE_CONNECTED;
                client->last_error = 0U;
                connect_started = 0;
            } else if(errno == EALREADY || errno == EINPROGRESS) {
                /* 仍在握手，保持 CONNECTING */
                /* 强制 15 秒超时保护：防止 lwIP 定时器异常导致永久卡死 */
                if(((uint32_t)xTaskGetTickCount() - connect_start_tick) > (uint32_t)pdMS_TO_TICKS(15000U)) {
                    client->state = TCP_CLIENT_STATE_ERROR;
                    client->last_error = 110U;  /* ETIMEDOUT */
                    lwip_close(client->handle);
                    client->handle = -1;
                    connect_started = 0;
                }
            } else {
                /* 真实错误 */
                client->state = TCP_CLIENT_STATE_ERROR;
                client->last_error = (uint32_t)errno;
                lwip_close(client->handle);
                client->handle = -1;
                connect_started = 0;
            }
        }
        return;
    }

    /* 2. CONNECTED 状态：通过 recv(MSG_PEEK) 检测连接是否存活 */
    if(client->state == TCP_CLIENT_STATE_CONNECTED) {
        uint8_t peek_buf[1];
        int32_t ret = lwip_recv(client->handle, peek_buf, 1, MSG_DONTWAIT | MSG_PEEK);
        if(ret == 0) {
            /* ret==0：对端正常关闭连接 */
            client->state = TCP_CLIENT_STATE_ERROR;
            client->last_error = 7U;                                                   /* 记录错误码 7 表示对端关闭 */
            lwip_close(client->handle);
            client->handle = -1;
        } else if(ret < 0 && errno != EWOULDBLOCK && errno != EAGAIN) {
            /* ret<0 且不是阻塞：连接异常 */
            client->state = TCP_CLIENT_STATE_ERROR;
            client->last_error = (uint32_t)errno;
            lwip_close(client->handle);
            client->handle = -1;
        }
        /* ret<0 但 errno==EWOULDBLOCK/EAGAIN：正常，无数据可读 */
        /* ret>0：有数据，留给正常 recv 处理 */
    }
}                                                                                    /* 结束 lwIP 分支状态轮询函数体。 */

/* 导出 lwIP 驱动操作表实例。 */
const tcp_client_ops_t g_tcp_client_lwip_ops =                                        /* 定义 lwIP 驱动操作表全局常量。 */
{                                                                                    /* 打开 lwIP 驱动操作表初始化体。 */
    .connect    = tcp_client_lwip_connect,                                            /* 绑定 lwIP 连接实现。 */
    .send       = tcp_client_lwip_send,                                               /* 绑定 lwIP 发送实现。 */
    .recv       = tcp_client_lwip_recv,                                               /* 绑定 lwIP 接收实现。 */
    .disconnect = tcp_client_lwip_disconnect,                                         /* 绑定 lwIP 断开实现。 */
    .poll       = tcp_client_lwip_poll,                                               /* 绑定 lwIP 轮询实现。 */
};                                                                                   /* 结束 lwIP 驱动操作表初始化体。 */
