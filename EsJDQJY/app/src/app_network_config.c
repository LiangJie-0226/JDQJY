/* 作者 Liangjie，2026-11-27。处理 RelayTool 的 USB CDC 网络配置请求。 */
#include "app_network_config.h"
#include "app_net.h"
#include "app_relay_test.h"
#include "bsp_data_flash.h"
#include "bsp_enet_config.h"
#include "bus_protocol.h"
#include "usb_debug.h"
#include "usbd_enum.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#ifndef APP_NET_BOARD_ID
#define APP_NET_BOARD_ID 1U
#endif
#define APP_NETWORK_JSON_MAX 384U
#define APP_NETWORK_REV_MAX 2147483647UL

typedef struct {
    bus_frame_header_t header;
    char payload[APP_NETWORK_JSON_MAX + 1U];
} app_network_request_t;

static app_storage_network_t s_active = {
    0U, {BSP_ENET_MAC0, BSP_ENET_MAC1, BSP_ENET_MAC2, BSP_ENET_MAC3, BSP_ENET_MAC4, BSP_ENET_MAC5},
    {APP_NET_RMII_IP0, APP_NET_RMII_IP1, APP_NET_RMII_IP2, APP_NET_RMII_IP3},
    {APP_NET_RMII_NETMASK0, APP_NET_RMII_NETMASK1, APP_NET_RMII_NETMASK2, APP_NET_RMII_NETMASK3},
    {APP_NET_RMII_GATEWAY0, APP_NET_RMII_GATEWAY1, APP_NET_RMII_GATEWAY2, APP_NET_RMII_GATEWAY3},
    APP_NET_BOARD_ID, 0U
};
static app_storage_network_t s_saved;
static char s_uid[25];
static QueueHandle_t s_requests;
static bus_parser_t s_parser;
static app_network_request_t s_usb_request;

static uint32_t app_network_ipv4_word(const uint8_t *address)
{
    return ((uint32_t)address[0] << 24U) | ((uint32_t)address[1] << 16U)
           | ((uint32_t)address[2] << 8U) | address[3];
}

static uint8_t app_network_host_valid(uint32_t address, uint32_t host_mask)
{
    const uint32_t host = address & host_mask;
    return address != 0U && address < 0xE0000000UL && host != 0U && host != host_mask;
}

static uint8_t app_network_valid(const app_storage_network_t *config)
{
    const uint32_t ip = app_network_ipv4_word(config->ip);
    const uint32_t mask = app_network_ipv4_word(config->mask);
    const uint32_t gateway = app_network_ipv4_word(config->gateway);
    const uint32_t host_mask = ~mask;
    const uint8_t zero_mac[6] = {0U};
    return config->board_id >= 1U && config->board_id <= 8U
        && (config->mac[0] & 1U) == 0U && memcmp(config->mac, zero_mac, sizeof(zero_mac)) != 0
        && mask != 0U && (host_mask & (host_mask + 1U)) == 0U
        && app_network_host_valid(ip, host_mask)
        && (gateway == 0U || (gateway != ip && (gateway & mask) == (ip & mask)
                              && app_network_host_valid(gateway, host_mask)));
}

static uint8_t app_network_number(const char *text, uint32_t limit, uint32_t *number)
{
    uint32_t value = 0U;
    if(*text == '\0') return 0U;
    while(*text != '\0') {
        if(*text < '0' || *text > '9' || value > limit / 10U) return 0U;
        value = value * 10U + (uint32_t)(*text++ - '0');
        if(value > limit) return 0U;
    }
    *number = value;
    return 1U;
}

static uint8_t app_network_bytes(char *text, uint8_t *output, uint8_t count, char separator)
{
    uint8_t i;
    for(i = 0U; i < count; ++i) {
        char *end = strchr(text, separator);
        uint32_t value;
        if((end != NULL) != (i + 1U < count)) return 0U;
        if(end != NULL) *end = '\0';
        if(separator == '.') {
            if(!app_network_number(text, 255U, &value)) return 0U;
        } else {
            if(strlen(text) != 2U || !isxdigit((unsigned char)text[0])
               || !isxdigit((unsigned char)text[1])) return 0U;
            value = 0U;
            for(uint8_t digit = 0U; digit < 2U; ++digit) {
                const int ch = toupper((unsigned char)text[digit]);
                value = value * 16U + (uint32_t)(ch <= '9' ? ch - '0' : ch - 'A' + 10);
            }
        }
        output[i] = (uint8_t)value;
        if(end != NULL) text = end + 1;
    }
    return 1U;
}

/* 客户端发送紧凑 JSON，值限定为地址、UID 和整数，无转义或嵌套字段。 */
static uint8_t app_network_decode(char *json, app_storage_network_t *config)
{
    static const char *const keys[] = {"mac", "ipv4", "netmask", "gateway",
                                       "boardId", "revision", "uid", "version"};
    uint8_t seen = 0U;
    if(*json++ != '{') return 0U;
    for(;;) {
        char *key, *end, *value;
        uint8_t field;
        uint32_t number;
        char delimiter;
        if(*json++ != '"') return 0U;
        key = json;
        end = strchr(key, '"');
        if(end == NULL || end[1] != ':') return 0U;
        *end = '\0';
        json = end + 2;
        for(field = 0U; field < 8U && strcmp(keys[field], key) != 0; ++field) {}
        if(field == 8U || (seen & (1U << field)) != 0U) return 0U;
        seen |= (uint8_t)(1U << field);
        if(field < 4U || field == 6U) {
            if(*json++ != '"') return 0U;
            value = json;
            end = strchr(value, '"');
            if(end == NULL) return 0U;
            *end = '\0';
            json = end + 1;
            if(field == 6U) {
                if(strcmp(value, s_uid) != 0) return 0U;
            } else {
                uint8_t *const destinations[] = {config->mac, config->ip, config->mask, config->gateway};
                if(!app_network_bytes(value, destinations[field], field == 0U ? 6U : 4U,
                                      field == 0U ? ':' : '.')) return 0U;
            }
            delimiter = *json;
        } else {
            value = json;
            end = strpbrk(value, ",}");
            if(end == NULL) return 0U;
            delimiter = *end;
            *end = '\0';
            json = end;
            if(!app_network_number(value, APP_NETWORK_REV_MAX, &number)) return 0U;
            if(field == 4U) {
                if(number < 1U || number > 8U) return 0U;
                config->board_id = (uint8_t)number;
            } else if(field == 5U) {
                config->revision = number;
            } else if(number != 1U) {
                return 0U;
            }
        }
        if(delimiter == '}') return seen == 0xffU && json[1] == '\0' && app_network_valid(config);
        if(delimiter != ',') return 0U;
        ++json;
    }
}

static void app_network_receive_frame(const bus_frame_header_t *header, const uint8_t *payload, void *context)
{
    (void)context;
    if(header->channel_id != BUS_PROTOCOL_GLOBAL_CHANNEL || header->protocol_type != 0U
       || header->work_mode != 0U || header->flags != BUS_FLAG_ACK_REQ
       || (header->cmd != BUS_CMD_NETWORK_CONFIG_READ && header->cmd != BUS_CMD_NETWORK_CONFIG_WRITE)
       || header->payload_len > APP_NETWORK_JSON_MAX) return;
    s_usb_request.header = *header;
    if(header->payload_len != 0U) memcpy(s_usb_request.payload, payload, header->payload_len);
    s_usb_request.payload[header->payload_len] = '\0';
    (void)xQueueSend(s_requests, &s_usb_request, 0U);
}

static void app_network_receive(const uint8_t *data, uint16_t length)
{
    (void)bus_protocol_parse_feed(&s_parser, data, length, app_network_receive_frame, NULL);
}

static void app_network_reply(bus_frame_header_t header, uint8_t result)
{
    char json[APP_NETWORK_JSON_MAX];
    uint8_t frame[APP_NETWORK_JSON_MAX + BUS_PROTOCOL_OVERHEAD];
    const app_storage_network_t *c = &s_saved;
    const int size = snprintf(json, sizeof(json),
        "{\"version\":1,\"result\":%u,\"uid\":\"%s\",\"revision\":%lu,"
        "\"mac\":\"%02X:%02X:%02X:%02X:%02X:%02X\",\"ipv4\":\"%u.%u.%u.%u\","
        "\"netmask\":\"%u.%u.%u.%u\",\"gateway\":\"%u.%u.%u.%u\",\"boardId\":%u}",
        (unsigned)result, s_uid, (unsigned long)c->revision,
        (unsigned)c->mac[0], (unsigned)c->mac[1], (unsigned)c->mac[2],
        (unsigned)c->mac[3], (unsigned)c->mac[4], (unsigned)c->mac[5],
        (unsigned)c->ip[0], (unsigned)c->ip[1], (unsigned)c->ip[2], (unsigned)c->ip[3],
        (unsigned)c->mask[0], (unsigned)c->mask[1], (unsigned)c->mask[2], (unsigned)c->mask[3],
        (unsigned)c->gateway[0], (unsigned)c->gateway[1], (unsigned)c->gateway[2], (unsigned)c->gateway[3],
        (unsigned)c->board_id);
    if(size <= 0 || size >= (int)sizeof(json)) return;
    header.cmd |= BUS_CMD_ACK_BASE;
    header.flags = BUS_FLAG_IS_ACK | (result != 0U ? BUS_FLAG_IS_ERR : 0U);
    header.payload_len = (uint16_t)size;
    const int32_t length = bus_protocol_pack(&header, (const uint8_t *)json, frame, sizeof(frame));
    if(length <= 0) return;
    /* 日志循环继续运行。等待短暂腾出完整帧空间，不将半帧写入队列。 */
    for(uint8_t retry = 0U; retry < 20U; ++retry) {
        if(usb_debug_write_frame(frame, (uint16_t)length) == (uint16_t)length) return;
        vTaskDelay(pdMS_TO_TICKS(10U) + 1U);
    }
}

static void app_network_task(void *arg)
{
    app_network_request_t request;
    (void)arg;
    for(;;) {
        if(xQueueReceive(s_requests, &request, portMAX_DELAY) != pdTRUE) continue;
        uint8_t result = 0U;
        if(request.header.cmd == BUS_CMD_NETWORK_CONFIG_READ) {
            if(request.header.payload_len != 0U) result = 3U;
        } else {
            app_storage_network_t config = {0};
            if(memchr(request.payload, '\0', request.header.payload_len) != NULL
               || !app_network_decode(request.payload, &config)) {
                result = 3U;
            } else if(config.revision != s_saved.revision || config.revision >= APP_NETWORK_REV_MAX) {
                result = 5U;
            } else if(!app_relay_test_begin_maintenance()) {
                result = 2U;
            } else {
                ++config.revision;
                const app_storage_status_t status = app_storage_network_save(&config);
                if(status == APP_STORAGE_OK) {
                    s_saved = config;
                } else {
                    result = 4U;
                    char log[128];
                    const int length = snprintf(log, sizeof(log),
                        "\r\n[网络配置] 固化失败 status=%d Data Flash JEDEC=0x%06lX ready=%u\r\n",
                        (int)status, (unsigned long)bsp_data_flash_jedec_id(),
                        (unsigned)bsp_data_flash_ready());
                    if(length > 0 && length < (int)sizeof(log)) {
                        (void)usb_debug_write_frame((const uint8_t *)log, (uint16_t)length);
                    }
                }
                app_relay_test_end_maintenance();
            }
        }
        app_network_reply(request.header, result);
    }
}

void app_network_config_init(void)
{
    app_storage_network_t loaded;
    if(app_storage_network_load(&loaded) == APP_STORAGE_OK && app_network_valid(&loaded)
       && loaded.revision <= APP_NETWORK_REV_MAX) s_active = loaded;
    s_saved = s_active;
    (void)snprintf(s_uid, sizeof(s_uid), "%08lX%08lX%08lX",
        (unsigned long)*(const volatile uint32_t *)DEVICE_ID1,
        (unsigned long)*(const volatile uint32_t *)DEVICE_ID2,
        (unsigned long)*(const volatile uint32_t *)DEVICE_ID3);
    s_requests = xQueueCreate(2U, sizeof(app_network_request_t));
    if(s_requests == NULL) return;
    if(xTaskCreate(app_network_task, "net_cfg", 768U, NULL, tskIDLE_PRIORITY + 1U, NULL) != pdPASS) {
        vQueueDelete(s_requests);
        s_requests = NULL;
        return;
    }
    bus_protocol_parse_init(&s_parser);
    usb_debug_set_receiver(app_network_receive);
}

const app_storage_network_t *app_network_config_active(void)
{
    return &s_active;
}
