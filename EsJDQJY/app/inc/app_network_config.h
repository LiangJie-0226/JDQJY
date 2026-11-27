/* 作者 Liangjie，2026-11-27。USB 网络参数维护和启动配置。 */
#ifndef APP_NETWORK_CONFIG_H
#define APP_NETWORK_CONFIG_H
#include "app_storage.h"

/** @brief 装载启动配置并启动串口维护任务。 */
void app_network_config_init(void);
/** @brief 返回本次启动生效的配置。 */
const app_storage_network_t *app_network_config_active(void);
#endif
