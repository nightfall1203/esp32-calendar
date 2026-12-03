/* HTTP 取天气 —— 数据源 open-meteo（免注册、无需 API key）
 *
 * 之所以不用器件例程里的心知天气 + 高德定位：那套要注册 key，示例里的 key
 * 早过期了，答辩当场返回 401 就下不来台。open-meteo 直接给经纬度就能查。
 *
 * 城市坐标在 menuconfig → 电子日历项目配置 里改，不用动代码。
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "sdkconfig.h"

#include "net_sntp.h"
#include "weather.h"

static const char *TAG = "weather";

#define NVS_NS "wthr"
#define NVS_KEY "snap"
#define RESP_MAX 1024

/* 落盘用的小结构：不要存指针 */
typedef struct {
    int16_t temp;
    int16_t tmax;
    int16_t tmin;
    uint8_t code;
    uint8_t hour;
    uint8_t minute;
} weather_snap_t;

static weather_data_t s_data;
static SemaphoreHandle_t s_lock;

/* WMO 天气代码 → 屏上的英文短词（点阵字库只有 ASCII，不能显示中文） */
static const char *code_to_text(int code)
{
    if (code == 0) return "SUNNY";
    if (code <= 2) return "PARTLY";   /* 1 多云间晴 2 多云 */
    if (code == 3) return "CLOUDY";   /* 阴 */
    if (code == 45 || code == 48) return "FOG";
    if (code >= 51 && code <= 57) return "DRIZZLE";
    if (code >= 61 && code <= 67) return "RAIN";
    if (code >= 71 && code <= 77) return "SNOW";
    if (code >= 80 && code <= 82) return "SHOWER";
    if (code >= 85 && code <= 86) return "SNOW";
    if (code >= 95) return "STORM";
    return "N/A";
}

bool weather_get(weather_data_t *out)
{
    if (out == NULL) {
        return false;
    }
    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
    *out = s_data;
    if (s_lock) {
        xSemaphoreGive(s_lock);
    }
    return out->valid;
}

static void save_snapshot(const weather_data_t *d)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    weather_snap_t snap = {
        .temp = (int16_t)d->temp_c,
        .tmax = (int16_t)d->temp_max,
        .tmin = (int16_t)d->temp_min,
        .code = 0,
        .hour = (uint8_t)d->hour,
        .minute = (uint8_t)d->minute,
    };
    /* 存代码而不是字符串，读回来再翻译，省得存指针 */
    for (int c = 0; c < 100; c++) {
        if (code_to_text(c) == d->text) {
            snap.code = (uint8_t)c;
            break;
        }
    }
    nvs_set_blob(h, NVS_KEY, &snap, sizeof(snap));
    nvs_commit(h);
    nvs_close(h);
}

static void load_snapshot(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    weather_snap_t snap;
    size_t len = sizeof(snap);
    if (nvs_get_blob(h, NVS_KEY, &snap, &len) == ESP_OK && len == sizeof(snap)) {
        s_data.valid = true;
        s_data.temp_c = snap.temp;
        s_data.temp_max = snap.tmax;
        s_data.temp_min = snap.tmin;
        s_data.text = code_to_text(snap.code);
        s_data.hour = snap.hour;
        s_data.minute = snap.minute;
        ESP_LOGI(TAG, "读出上次天气：%dC %s（%02d:%02d）", s_data.temp_c, s_data.text,
                 s_data.hour, s_data.minute);
    }
    nvs_close(h);
}

static bool http_get_json(const char *url, char *buf, size_t buf_len)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = 10000,
        /* 走明文 HTTP：open-meteo 同时支持 http，实测比 TLS 快 3 倍，
         * 也不用背证书包（省 290KB flash）。天气是公开数据，加密没有意义。 */
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (client == NULL) {
        return false;
    }
    esp_http_client_set_header(client, "User-Agent", "esp32-calendar/1.0");

    bool ok = false;
    if (esp_http_client_open(client, 0) == ESP_OK) {
        esp_http_client_fetch_headers(client);
        int status = esp_http_client_get_status_code(client);
        int total = 0;
        while (total < (int)buf_len - 1) {
            int r = esp_http_client_read(client, buf + total, buf_len - 1 - total);
            if (r <= 0) {
                break;
            }
            total += r;
        }
        buf[total] = '\0';
        if (status == 200 && total > 0) {
            ok = true;
        } else {
            ESP_LOGW(TAG, "HTTP 状态 %d，收到 %d 字节", status, total);
        }
    } else {
        ESP_LOGW(TAG, "连不上天气服务器");
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return ok;
}

static bool fetch_once(void)
{
    char url[320];
    snprintf(url, sizeof(url),
             "http://api.open-meteo.com/v1/forecast"
             "?latitude=" CONFIG_APP_WEATHER_LAT "&longitude=" CONFIG_APP_WEATHER_LON
             "&current=temperature_2m,weather_code"
             "&daily=temperature_2m_max,temperature_2m_min"
             "&timezone=Asia%%2FShanghai&forecast_days=1");

    static char resp[RESP_MAX];
    if (!http_get_json(url, resp, sizeof(resp))) {
        return false;
    }

    cJSON *root = cJSON_Parse(resp);
    if (root == NULL) {
        ESP_LOGW(TAG, "JSON 解析失败");
        return false;
    }

    bool ok = false;
    cJSON *cur = cJSON_GetObjectItem(root, "current");
    cJSON *daily = cJSON_GetObjectItem(root, "daily");
    cJSON *temp = cJSON_GetObjectItem(cur, "temperature_2m");
    cJSON *code = cJSON_GetObjectItem(cur, "weather_code");
    cJSON *maxs = cJSON_GetObjectItem(daily, "temperature_2m_max");
    cJSON *mins = cJSON_GetObjectItem(daily, "temperature_2m_min");

    if (cJSON_IsNumber(temp) && cJSON_IsNumber(code) && cJSON_IsArray(maxs) && cJSON_IsArray(mins) &&
        cJSON_GetArrayItem(maxs, 0) != NULL && cJSON_GetArrayItem(mins, 0) != NULL) {
        int tmax = (int)lroundf((float)cJSON_GetArrayItem(maxs, 0)->valuedouble);
        int tmin = (int)lroundf((float)cJSON_GetArrayItem(mins, 0)->valuedouble);

        time_t now = time(NULL);
        struct tm tm_now;
        localtime_r(&now, &tm_now);

        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_data.valid = true;
        s_data.temp_c = (int)lroundf((float)temp->valuedouble);
        s_data.temp_max = tmax;
        s_data.temp_min = tmin;
        s_data.text = code_to_text(code->valueint);
        s_data.hour = tm_now.tm_hour;
        s_data.minute = tm_now.tm_min;
        weather_data_t copy = s_data;
        xSemaphoreGive(s_lock);

        save_snapshot(&copy);
        ESP_LOGI(TAG, "天气更新：%dC (%d~%d) %s", copy.temp_c, copy.temp_min, copy.temp_max, copy.text);
        ok = true;
    } else {
        ESP_LOGW(TAG, "返回里没有需要的字段");
    }

    cJSON_Delete(root);
    return ok;
}

static void weather_task(void *arg)
{
    /* 等 Wi-Fi 起来，没网取也是白取 */
    while (!net_wifi_connected()) {
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
    /* 校时之后再取，这样"更新时间"才是准的 */
    while (!net_time_synced()) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    while (1) {
        /* 这个源偶尔抽风，失败时先原地重试一次，再退回长时间等待 */
        bool ok = fetch_once();
        if (!ok) {
            vTaskDelay(pdMS_TO_TICKS(3000));
            ok = fetch_once();
        }
        int wait_min = ok ? CONFIG_APP_WEATHER_INTERVAL_MIN : 2;
        vTaskDelay(pdMS_TO_TICKS(wait_min * 60 * 1000));
    }
}

esp_err_t weather_start(void)
{
    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }
    memset(&s_data, 0, sizeof(s_data));
    load_snapshot();

    BaseType_t ret = xTaskCreate(weather_task, "weather", 6144, NULL, 3, NULL);
    if (ret != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "天气模块启动：%s (%.2f, %.2f)，每 %d 分钟刷新",
             CONFIG_APP_WEATHER_CITY, atof(CONFIG_APP_WEATHER_LAT), atof(CONFIG_APP_WEATHER_LON),
             CONFIG_APP_WEATHER_INTERVAL_MIN);
    return ESP_OK;
}
