/* 网络与校时模块 —— 负责人：组员 A
 *
 * 当前实现：
 *   1. NVS 初始化（Wi-Fi 驱动需要）
 *   2. Wi-Fi STA 连接，断线自动重连
 *   3. 拿到 IP 后启动 SNTP 校时，写入系统时间
 *   4. 每秒打印一次当前时间（临时验证，后面交给 ui 模块显示到 OLED）
 *
 * 待实现：
 *   - 定时 HTTP 拉取天气
 *   - 断网标志位，供界面显示离线状态
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

#include "net_sntp.h"

static const char *TAG = "net";

#define WIFI_CONNECTED_BIT BIT0

static EventGroupHandle_t s_wifi_event_group;
static int s_retry_count = 0;

/* 供 ui 模块查询的外部状态 */
static volatile bool s_wifi_connected = false;
static volatile bool s_time_synced = false;

bool net_wifi_connected(void)
{
    return s_wifi_connected;
}

bool net_time_synced(void)
{
    return s_time_synced;
}

/* Wi-Fi 与 IP 事件回调 */
static void net_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        ESP_LOGI(TAG, "开始连接 Wi-Fi：%s", CONFIG_APP_WIFI_SSID);
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_retry_count++;
        s_wifi_connected = false;
        xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
        ESP_LOGW(TAG, "Wi-Fi 断开，第 %d 次重连", s_retry_count);
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)data;
        s_retry_count = 0;
        ESP_LOGI(TAG, "已获取 IP：" IPSTR, IP2STR(&event->ip_info.ip));
        s_wifi_connected = true;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

/* 初始化 Wi-Fi，启动连接后立即返回 */
static esp_err_t wifi_init_sta(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    s_wifi_event_group = xEventGroupCreate();

    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init_cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                                        &net_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                        &net_event_handler, NULL, NULL));

    wifi_config_t wifi_cfg = {0};
    strlcpy((char *)wifi_cfg.sta.ssid, CONFIG_APP_WIFI_SSID, sizeof(wifi_cfg.sta.ssid));
    strlcpy((char *)wifi_cfg.sta.password, CONFIG_APP_WIFI_PASSWORD, sizeof(wifi_cfg.sta.password));
    /* 不强制 WPA2，开放网络也能连上 */
    wifi_cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg));
    ESP_ERROR_CHECK(esp_wifi_start());
    return ESP_OK;
}

/* 网络任务：等连接 → 校时 → 每秒打印时间 */
static void net_task(void *arg)
{
    /* 最多等 30 秒，超时按离线处理，重连机制仍在跑 */
    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group, WIFI_CONNECTED_BIT,
                                           pdFALSE, pdTRUE, pdMS_TO_TICKS(30000));
    if (bits & WIFI_CONNECTED_BIT) {
        esp_sntp_config_t sntp_cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG(CONFIG_APP_NTP_SERVER);
        esp_err_t err = esp_netif_sntp_init(&sntp_cfg);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "正在向 %s 校时", CONFIG_APP_NTP_SERVER);
            if (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(15000)) == ESP_OK) {
                s_time_synced = true;
                ESP_LOGI(TAG, "校时成功");
            } else {
                ESP_LOGW(TAG, "校时超时，继续用片内 RTC 走时");
            }
        } else {
            ESP_LOGW(TAG, "SNTP 初始化失败：%s", esp_err_to_name(err));
        }
    } else {
        ESP_LOGW(TAG, "30 秒内未连上 Wi-Fi，先按离线状态运行");
    }

    /* 临时验证：每秒打印时间。后面改成由 ui 模块读取并刷屏 */
    char buf[64];
    while (1) {
        time_t now = time(NULL);
        struct tm tm_now;
        localtime_r(&now, &tm_now);
        strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm_now);
        ESP_LOGI(TAG, "当前时间 %s", buf);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

esp_err_t net_time_start(void)
{
    /* Wi-Fi 驱动依赖 NVS，首次运行需要初始化 */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    /* 东八区，无夏令时 */
    setenv("TZ", CONFIG_APP_TIMEZONE, 1);
    tzset();

    ESP_ERROR_CHECK(wifi_init_sta());

    xTaskCreate(net_task, "net_task", 4096, NULL, 5, NULL);
    ESP_LOGI(TAG, "网络与校时模块已启动");
    return ESP_OK;
}
