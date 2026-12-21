/* 手机网页设置闹钟 —— 组长
 *
 * 板子开一个 HTTP 服务器（端口 80）：
 *   GET /      返回一个最简单的网页，列出 5 组闹钟的开关、时、分、重复方式
 *   GET /save  接收网页提交的参数，写进 alarm 模块并保存到 NVS，然后跳回 /
 *
 * 手机先连板子热点（默认 ESP32-Calendar，密码 12345678），
 * 浏览器打开 http://192.168.4.1 就能看到页面。
 */
#pragma once

#include "esp_err.h"

/* 启动 HTTP 服务器。必须在 net_time_start() 之后调用（网络事件循环要先建好） */
esp_err_t web_server_start(void);