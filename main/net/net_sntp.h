#pragma once

#include <stdbool.h>

#include "esp_err.h"

/* 启动 Wi-Fi 连接与 NTP 校时（内部自建任务），立即返回初始化结果 */
esp_err_t net_time_start(void);

/* Wi-Fi 是否已连上并拿到 IP */
bool net_wifi_connected(void);

/* 是否已经通过 SNTP 校准过时间 */
bool net_time_synced(void);
