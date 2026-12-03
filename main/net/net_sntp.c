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

/* 前置声明：事件回调里要用，定义在下面 */
static const char *disconnect_reason_name(uint8_t reason);
static bool scan_and_report(void);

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
        /* 这里不直接连，交给 net_task 先扫描再连，便于诊断 */
        ESP_LOGI(TAG, "Wi-Fi 驱动就绪，目标 SSID：%s", CONFIG_APP_WIFI_SSID);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *ev = (wifi_event_sta_disconnected_t *)data;
        s_retry_count++;
        s_wifi_connected = false;
        xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
        ESP_LOGW(TAG, "Wi-Fi 断开，第 %d 次重连（原因码 %d：%s）", s_retry_count,
                 ev->reason, disconnect_reason_name(ev->reason));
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

/* 把断开原因码翻成人话，排查连不上时最关键的信息 */
static const char *disconnect_reason_name(uint8_t reason)
{
    switch (reason) {
    case 2:   return "密码认证超时，检查密码";
    case 15:  return "四次握手超时，多半是密码错或加密方式不兼容";
    case 200: return "找不到热点信号，热点关了或距离太远";
    case 201: return "扫描不到这个 SSID，检查名称；也可能是 5GHz 热点（板子只支持 2.4G）";
    case 202: return "认证失败";
    case 203: return "关联失败";
    case 204: return "握手超时";
    case 205: return "连接失败，检查密码和加密方式（WPA2 最稳）";
    default:  return "未分类原因";
    }
}

/* 扫描周围热点并打印，同时按"去掉尾部空格、忽略大小写"匹配目标 SSID。
 * 匹配上就把扫描到的原始名称存进 s_ssid，连接时用原始名称，
 * 这样 sdkconfig 里多打一个空格也能连上。 */
static char s_ssid[33] = {0}; /* 实际用于连接的 SSID（来自扫描结果） */

static void trim_copy(char *dst, size_t dstlen, const char *src)
{
    /* 手机热点名称前后经常带空格，两头都要去掉 */
    while (*src == ' ') {
        src++;
    }
    size_t n = strlen(src);
    while (n > 0 && src[n - 1] == ' ') {
        n--;
    }
    if (n >= dstlen) {
        n = dstlen - 1;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* 把加密方式翻成短标签，扫描列表里显示，判断是不是 WPA3 */
static const char *authmode_name(wifi_auth_mode_t mode)
{
    switch (mode) {
    case WIFI_AUTH_OPEN:            return "OPEN";
    case WIFI_AUTH_WEP:             return "WEP";
    case WIFI_AUTH_WPA_PSK:         return "WPA";
    case WIFI_AUTH_WPA2_PSK:        return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:    return "WPA/WPA2";
    case WIFI_AUTH_WPA3_PSK:        return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK:   return "WPA2/WPA3";
    default:                        return "OTHER";
    }
}

static void log_hex(const char *label, const char *s)
{
    char hex[3 * 33 + 1] = {0};
    size_t n = strlen(s);
    for (size_t i = 0; i < n && i < 32; i++) {
        sprintf(hex + i * 3, "%02X ", (unsigned char)s[i]);
    }
    ESP_LOGI(TAG, "%s（%d 字节）：%s", label, (int)n, hex);
}

static bool scan_and_report(void)
{
    wifi_scan_config_t scan = {0};
    esp_err_t err = esp_wifi_scan_start(&scan, true);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "扫描失败：%s", esp_err_to_name(err));
        return false;
    }
    uint16_t count = 0;
    esp_wifi_scan_get_ap_num(&count);
    if (count == 0) {
        ESP_LOGW(TAG, "扫描不到任何热点（检查天线、距离、热点是否已开）");
        return false;
    }
    uint16_t show = count > 15 ? 15 : count;
    wifi_ap_record_t *list = calloc(show, sizeof(wifi_ap_record_t));
    if (list == NULL) {
        return false;
    }

    char cfg_trimmed[33];
    trim_copy(cfg_trimmed, sizeof(cfg_trimmed), CONFIG_APP_WIFI_SSID);

    bool found = false;
    if (esp_wifi_scan_get_ap_records(&show, list) == ESP_OK) {
        ESP_LOGI(TAG, "扫描到 %d 个热点，列出前 %d 个：", count, show);
        for (int i = 0; i < show; i++) {
            char ap_trimmed[33];
            trim_copy(ap_trimmed, sizeof(ap_trimmed), (char *)list[i].ssid);
            bool hit = strcasecmp(ap_trimmed, cfg_trimmed) == 0;
            if (hit && !found) {
                found = true;
                /* 用扫描到的原始字节，避免配置里的空格/大小写差异导致连不上 */
                memcpy(s_ssid, list[i].ssid, sizeof(s_ssid) - 1);
            }
            ESP_LOGI(TAG, "  %s%-24s 信道 %2d  信号 %d dBm  加密 %s", hit ? "* " : "  ",
                     (char *)list[i].ssid, list[i].primary, list[i].rssi,
                     authmode_name(list[i].authmode));
            /* 名字看起来一样却没匹配上时，把候选 AP 的原始字节打出来对比 */
            if (!hit && strstr((char *)list[i].ssid, "GT") != NULL) {
                char label[24];
                snprintf(label, sizeof(label), "候选热点的名称");
                log_hex(label, (char *)list[i].ssid);
            }
        }
    }
    free(list);

    if (found) {
        ESP_LOGI(TAG, "目标热点可见，实际名称取自扫描结果");
        log_hex("配置里的名称", CONFIG_APP_WIFI_SSID);
        log_hex("扫描到的名称", s_ssid);
    } else {
        ESP_LOGW(TAG, "目标热点不在列表里：要么名字不对，要么它是 5GHz（板子只有 2.4G）");
        log_hex("配置里的名称", CONFIG_APP_WIFI_SSID);
    }
    return found;
}

/* 网络任务：先扫描 → 连接 → 校时 → 每秒打印时间 */
static void net_task(void *arg)
{
    /* 先扫描：把"看不见热点"和"密码不对"两种失败彻底分开 */
    if (scan_and_report() && s_ssid[0] != '\0') {
        /* 用扫描拿到的原始名称重建一份完整配置。
         * 注意不能先 get_config 再改 SSID：一旦 get_config 失败，
         * 结构体就是空的，密码跟着丢，表现成"认证超时"。 */
        wifi_config_t cfg = {0};
        strlcpy((char *)cfg.sta.ssid, s_ssid, sizeof(cfg.sta.ssid));
        strlcpy((char *)cfg.sta.password, CONFIG_APP_WIFI_PASSWORD, sizeof(cfg.sta.password));
        /* 手机热点常见 WPA2/WPA3 混合模式，S2 走 SAE 容易认证超时，
         * 这里按 WPA2-PSK 连；PMF 保持"支持但不强制"，兼容性最好 */
        cfg.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
        cfg.sta.pmf_cfg.capable = true;
        cfg.sta.pmf_cfg.required = false;
        cfg.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
        cfg.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &cfg));
        ESP_LOGI(TAG, "开始连接（使用扫描到的名称）%s，密码长度 %d", s_ssid,
                 (int)strlen((const char *)cfg.sta.password));
    } else {
        ESP_LOGI(TAG, "开始连接 %s，密码长度 %d", CONFIG_APP_WIFI_SSID,
                 (int)strlen(CONFIG_APP_WIFI_PASSWORD));
    }
    esp_wifi_connect();

    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group, WIFI_CONNECTED_BIT,
                                           pdFALSE, pdTRUE, pdMS_TO_TICKS(20000));
    if (!(bits & WIFI_CONNECTED_BIT)) {
        ESP_LOGW(TAG, "20 秒内未连上，再扫一次确认信号是否还在");
        scan_and_report();
    }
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
