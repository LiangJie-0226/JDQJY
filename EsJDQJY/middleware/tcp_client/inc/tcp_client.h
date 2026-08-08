#ifndef TCP_CLIENT_H
#define TCP_CLIENT_H

#include <stdint.h>

typedef enum
{
    TCP_CLIENT_PORT_LWIP = 0
} tcp_client_port_t;

typedef enum
{
    TCP_CLIENT_STATE_IDLE = 0,
    TCP_CLIENT_STATE_CONNECTING,
    TCP_CLIENT_STATE_CONNECTED,
    TCP_CLIENT_STATE_ERROR
} tcp_client_state_t;

typedef enum
{
    TCP_MSG_NONE = 0,
    TCP_MSG_HEARTBEAT,
    TCP_MSG_DATA,
    TCP_MSG_CMD,
    TCP_MSG_ACK,
    TCP_MSG_MAX
} tcp_client_msg_type_t;

typedef struct
{
    tcp_client_port_t port;
    uint8_t remote_ip[4];
    uint16_t remote_port;
    uint16_t local_port;
} tcp_client_config_t;

struct tcp_client;
typedef struct tcp_client tcp_client_t;

typedef struct
{
    int32_t (*connect)(tcp_client_t *client);
    int32_t (*send)(tcp_client_t *client, const uint8_t *data, uint16_t len);
    int32_t (*recv)(tcp_client_t *client, uint8_t *buffer, uint16_t len);
    void (*disconnect)(tcp_client_t *client);
    void (*poll)(tcp_client_t *client);
} tcp_client_ops_t;

struct tcp_client
{
    tcp_client_config_t config;
    const tcp_client_ops_t *ops;
    int32_t handle;
    tcp_client_state_t state;
    uint32_t last_error;
    char rx_buf[256];
    uint16_t rx_len;
};

typedef void (*tcp_client_msg_cb_t)(tcp_client_msg_type_t type,
                                    const char *payload,
                                    uint16_t len);
typedef void (*tcp_client_raw_cb_t)(const uint8_t *data, uint16_t len);

extern const tcp_client_ops_t g_tcp_client_lwip_ops;

void tcp_client_init(tcp_client_t *client, const tcp_client_config_t *config);
int32_t tcp_client_connect(tcp_client_t *client);
int32_t tcp_client_send(tcp_client_t *client, const uint8_t *data, uint16_t length);
int32_t tcp_client_recv(tcp_client_t *client, uint8_t *buffer, uint16_t length);
void tcp_client_disconnect(tcp_client_t *client);
void tcp_client_poll(tcp_client_t *client);
uint8_t tcp_client_is_connected(const tcp_client_t *client);

int32_t tcp_client_msg_send(tcp_client_t *client,
                            tcp_client_msg_type_t type,
                            const char *payload);
void tcp_client_msg_poll(tcp_client_t *client, tcp_client_msg_cb_t cb);
void tcp_client_raw_poll(tcp_client_t *client, tcp_client_raw_cb_t cb);
const char *tcp_client_msg_type_str(tcp_client_msg_type_t type);

#endif
