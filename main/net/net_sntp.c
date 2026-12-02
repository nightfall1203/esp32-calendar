/* 网络与校时模块 —— 负责人：组员 A
 *
 * TODO 待实现：
 *   1. Wi-Fi STA 连接，断线自动重连
 *   2. SNTP 校时，写入系统时间
 *   3. 定时 HTTP 拉取天气，结果交给 ui 模块显示
 *   4. 断网时置离线标志，界面提示
 */
#include "esp_log.h"

#include "net_sntp.h"

static const char *TAG = "net";

esp_err_t net_time_start(void)
{
    ESP_LOGI(TAG, "网络与校时模块：占位，尚未实现");
    return ESP_OK;
}
