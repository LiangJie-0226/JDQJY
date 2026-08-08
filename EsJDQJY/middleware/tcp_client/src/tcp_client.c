#include "tcp_client.h"

#include <stdio.h>
#include <string.h>

static const char *s_msg_prefix[TCP_MSG_MAX] =
{
    [TCP_MSG_HEARTBEAT] = "HB",
    [TCP_MSG_DATA] = "DATA",
    [TCP_MSG_CMD] = "CMD",
    [TCP_MSG_ACK] = "ACK",
};

void tcp_client_init(tcp_client_t *client, const tcp_client_config_t *config)
{
    if((client == NULL) || (config == NULL)) {
        return;
    }

    memset(client, 0, sizeof(*client));
    client->config = *config;
    client->handle = -1;
    client->state = TCP_CLIENT_STATE_IDLE;

    client->ops = &g_tcp_client_lwip_ops;
}

int32_t tcp_client_connect(tcp_client_t *client)
{
    if((client == NULL) || (client->ops == NULL) || (client->ops->connect == NULL)) {
        return -1;
    }

    return client->ops->connect(client);
}

int32_t tcp_client_send(tcp_client_t *client, const uint8_t *data, uint16_t length)
{
    if((client == NULL) || (data == NULL) || (length == 0U) ||
       (client->ops == NULL) || (client->ops->send == NULL) ||
       (client->state != TCP_CLIENT_STATE_CONNECTED)) {
        return -1;
    }

    return client->ops->send(client, data, length);
}

int32_t tcp_client_recv(tcp_client_t *client, uint8_t *buffer, uint16_t length)
{
    if((client == NULL) || (buffer == NULL) || (length == 0U) ||
       (client->ops == NULL) || (client->ops->recv == NULL) ||
       (client->state != TCP_CLIENT_STATE_CONNECTED)) {
        return -1;
    }

    return client->ops->recv(client, buffer, length);
}

void tcp_client_disconnect(tcp_client_t *client)
{
    if((client == NULL) || (client->ops == NULL) || (client->ops->disconnect == NULL)) {
        return;
    }

    client->ops->disconnect(client);
    client->rx_len = 0U;
}

void tcp_client_poll(tcp_client_t *client)
{
    if((client == NULL) || (client->ops == NULL) || (client->ops->poll == NULL)) {
        return;
    }

    client->ops->poll(client);
}

uint8_t tcp_client_is_connected(const tcp_client_t *client)
{
    return ((client != NULL) && (client->state == TCP_CLIENT_STATE_CONNECTED)) ? 1U : 0U;
}

const char *tcp_client_msg_type_str(tcp_client_msg_type_t type)
{
    if((type > TCP_MSG_NONE) && (type < TCP_MSG_MAX)) {
        return s_msg_prefix[type];
    }

    return "";
}

static tcp_client_msg_type_t tcp_client_msg_parse(char *line, char **payload)
{
    int i;

    *payload = strchr(line, ' ');
    if(*payload != NULL) {
        **payload = '\0';
        (*payload)++;
    }

    for(i = 1; i < (int)TCP_MSG_MAX; i++) {
        if(strcmp(line, s_msg_prefix[i]) == 0) {
            return (tcp_client_msg_type_t)i;
        }
    }

    return TCP_MSG_NONE;
}

static void tcp_client_msg_dispatch(char *line, tcp_client_msg_cb_t cb)
{
    char *payload = NULL;
    tcp_client_msg_type_t type;

    if((line == NULL) || (line[0] == '\0')) {
        return;
    }

    type = tcp_client_msg_parse(line, &payload);

    /*
     * 调试助手经常直接发送裸字符串，例如 "hello"，没有 "DATA " 前缀。
     * 这种情况下按 DATA 消息分发，业务层就能直接收到原始字符串。
     */
    if(type == TCP_MSG_NONE) {
        type = TCP_MSG_DATA;
        payload = line;
    }

    if(cb != NULL) {
        cb(type, payload, (payload != NULL) ? (uint16_t)strlen(payload) : 0U);
    }
}

int32_t tcp_client_msg_send(tcp_client_t *client,
                            tcp_client_msg_type_t type,
                            const char *payload)
{
    char tx_buf[128];
    int len;

    if((type <= TCP_MSG_NONE) || (type >= TCP_MSG_MAX)) {
        return -1;
    }

    if((payload != NULL) && (payload[0] != '\0')) {
        len = snprintf(tx_buf, sizeof(tx_buf), "%s %s\r\n",
                       tcp_client_msg_type_str(type), payload);
    } else {
        len = snprintf(tx_buf, sizeof(tx_buf), "%s\r\n",
                       tcp_client_msg_type_str(type));
    }

    if((len <= 0) || (len >= (int)sizeof(tx_buf))) {
        return -1;
    }

    return tcp_client_send(client, (const uint8_t *)tx_buf, (uint16_t)len);
}

static int16_t tcp_client_find_line(const char *buf, uint16_t len, uint8_t *delimiter_len)
{
    uint16_t i;

    if(delimiter_len != NULL) {
        *delimiter_len = 0U;
    }

    for(i = 0U; i < len; i++) {
        if(buf[i] == '\n') {
            if(delimiter_len != NULL) {
                *delimiter_len = ((i > 0U) && (buf[i - 1U] == '\r')) ? 2U : 1U;
            }
            return (int16_t)(((i > 0U) && (buf[i - 1U] == '\r')) ? (i - 1U) : i);
        }

        if(buf[i] == '\r') {
            if(delimiter_len != NULL) {
                *delimiter_len = 1U;
            }
            return (int16_t)i;
        }
    }

    return -1;
}

static uint8_t tcp_client_has_known_prefix(const char *buf, uint16_t len)
{
    uint16_t i;
    const char *prefix;
    uint16_t prefix_len;

    if(buf == NULL) {
        return 0U;
    }

    for(i = 1U; i < (uint16_t)TCP_MSG_MAX; i++) {
        prefix = s_msg_prefix[i];
        if(prefix == NULL) {
            continue;
        }

        prefix_len = (uint16_t)strlen(prefix);
        if((len >= prefix_len) && (strncmp(buf, prefix, prefix_len) == 0)) {
            return 1U;
        }
    }

    return 0U;
}

void tcp_client_msg_poll(tcp_client_t *client, tcp_client_msg_cb_t cb)
{
    int32_t rx;
    uint8_t got_data = 0U;

    if((client == NULL) || (client->state != TCP_CLIENT_STATE_CONNECTED)) {
        return;
    }

    rx = tcp_client_recv(client,
                         (uint8_t *)(client->rx_buf + client->rx_len),
                         (uint16_t)(sizeof(client->rx_buf) - client->rx_len - 1U));
    if(rx > 0) {
        client->rx_len += (uint16_t)rx;
        client->rx_buf[client->rx_len] = '\0';
        got_data = 1U;
    } else if(rx == 0) {
        tcp_client_disconnect(client);
        return;
    }

    while(1) {
        uint8_t delimiter_len = 0U;
        int16_t line_len = tcp_client_find_line(client->rx_buf, client->rx_len, &delimiter_len);
        uint16_t remain;

        if(line_len < 0) {
            break;
        }

        client->rx_buf[line_len] = '\0';
        tcp_client_msg_dispatch(client->rx_buf, cb);

        remain = (uint16_t)(client->rx_len - (uint16_t)line_len - delimiter_len);
        memmove(client->rx_buf, client->rx_buf + line_len + delimiter_len, remain);
        client->rx_len = remain;
        client->rx_buf[client->rx_len] = '\0';
    }

    /*
     * 如果 TCP 调试助手发送的是裸数据且没有换行，直接按一条 DATA 分发。
     * 这更适合人工调试；正式协议仍建议发送 "DATA xxx\r\n"。
     */
    if((got_data != 0U) && (client->rx_len > 0U)) {
        /*
         * 只有“裸文本调试输入”才允许在没有换行时立即按 DATA 分发。
         * 对于已经带有 HB/DATA/CMD/ACK 前缀的正式协议消息，必须等待整行收完整，
         * 否则像 “DATA BACPHEX <hex...>” 这种长报文会被提前拆成只有前缀的残包。
         */
        if(tcp_client_has_known_prefix(client->rx_buf, client->rx_len) == 0U) {
            client->rx_buf[client->rx_len] = '\0';
            tcp_client_msg_dispatch(client->rx_buf, cb);
            client->rx_len = 0U;
            client->rx_buf[0] = '\0';
        }
    }

    if(client->rx_len >= (sizeof(client->rx_buf) - 1U)) {
        client->rx_len = 0U;
    }
}

void tcp_client_raw_poll(tcp_client_t *client, tcp_client_raw_cb_t cb)
{
    int32_t rx;
    uint8_t buffer[128];

    if((client == NULL) || (client->state != TCP_CLIENT_STATE_CONNECTED) || (cb == NULL)) {
        return;
    }

    rx = tcp_client_recv(client, buffer, (uint16_t)sizeof(buffer));
    if(rx > 0) {
        cb(buffer, (uint16_t)rx);
    } else if(rx == 0) {
        tcp_client_disconnect(client);
    }
}
