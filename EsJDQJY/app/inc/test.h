#ifndef TEST_H
#define TEST_H

#include <stdint.h>
#include "app_net.h"

/*
 * 模块名称：test
 *
 * 模块定位：
 *   test 是一个业务模块参考示例，用来演示业务代码如何通过 app_net 收发字符串。
 *
 * 标准规则：
 *   1. test 模块不直接调用 tcp_client/socket。
 *   2. 发送字符串时调用 app_net_send()。
 *   3. 接收字符串时由 app_net 调用 test_net_on_message() 分发进来。
 */

/* 通过默认网口发送测试字符串。 */
int32_t test_send_default_string(const char *text);

/* 通过 RMII/lwIP 网口发送测试字符串。 */
int32_t test_send_rmii_string(const char *text);

/* 发送测试消息，用于验证默认RMII网口。 */
void test_send_demo(void);

/*
 * test 模块的网络接收入口。
 * app_net 收到完整 TCP 文本消息后，会调用该函数把字符串分发给 test 模块。
 */
void test_net_on_message(app_net_port_t port,
                         tcp_client_msg_type_t type,
                         const char *payload,
                         uint16_t len);

void test_net_on_bytes(app_net_port_t port,
                       const uint8_t *data,
                       uint16_t len);

#endif
