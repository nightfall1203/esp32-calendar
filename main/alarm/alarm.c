/* 闹钟存储与触发判定实现 */
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "alarm.h"

static const char *TAG = "alarm";

#define NVS_NAMESPACE "alarm"
#define NVS_KEY_LIST "list"

/* 一份数据 5 组，共 5 x 4 = 20 字节，体积很小，直接整块读写 */
static alarm_item_t s_items[ALARM_MAX];
static SemaphoreHandle_t s_lock;

/* 数据版本号：每次成功写 NVS 加 1，界面任务靠它发现"闹钟被别处改了" */
static volatile uint32_t s_generation = 0;

/* 正在响的闹钟下标与"本分钟是否已触发"的记账 */
static volatile int s_ringing_idx = -1;
static int s_last_fired_idx = -1;
static int s_last_fired_yday = -1;
static int s_last_fired_hour = -1;
static int s_last_fired_min = -1;

const char *alarm_weekday_name(int wday)
{
    static const char *names[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
    if (wday < 0 || wday > 6) {
        return "---";
    }
    return names[wday];
}

/* 首次运行：写入 5 组默认值，全部关闭，等用户自己开 */
static void seed_defaults(void)
{
    static const uint8_t h[ALARM_MAX] = {7, 7, 12, 18, 22};
    static const uint8_t m[ALARM_MAX] = {0, 30, 0, 0, 0};
    for (int i = 0; i < ALARM_MAX; i++) {
        s_items[i].hour = h[i];
        s_items[i].minute = m[i];
        s_items[i].weekdays = ALARM_EVERYDAY;
        s_items[i].enabled = false;
    }
}

esp_err_t alarm_save(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "打开 NVS 失败：%s", esp_err_to_name(err));
        return err;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    err = nvs_set_blob(h, NVS_KEY_LIST, s_items, sizeof(s_items));
    xSemaphoreGive(s_lock);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    if (err == ESP_OK) {
        s_generation++; /* 通知界面：闹钟数据变了，该重画了 */
    } else {
        ESP_LOGE(TAG, "保存闹钟失败：%s", esp_err_to_name(err));
    }
    return err;
}

esp_err_t alarm_set(int idx, uint8_t hour, uint8_t minute, uint8_t weekdays, bool enabled)
{
    if (idx < 0 || idx >= ALARM_MAX || hour > 23 || minute > 59 ||
        (weekdays != 0 && weekdays != ALARM_EVERYDAY)) {
        return ESP_ERR_INVALID_ARG;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_items[idx].hour = hour;
    s_items[idx].minute = minute;
    s_items[idx].weekdays = weekdays;
    s_items[idx].enabled = enabled;
    xSemaphoreGive(s_lock);

    ESP_LOGI(TAG, "网页设置闹钟 %d：%02d:%02d %s（%s）", idx + 1, hour, minute,
             enabled ? "开" : "关", weekdays == 0 ? "只响一次" : "每天");
    return alarm_save();
}

void alarm_read_all(alarm_item_t out[ALARM_MAX])
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    memcpy(out, s_items, sizeof(s_items));
    xSemaphoreGive(s_lock);
}

uint32_t alarm_generation(void)
{
    return s_generation;
}

esp_err_t alarm_init(void)
{
    s_lock = xSemaphoreCreateMutex();

    /* NVS 可能已被别的模块初始化过，重复调用是安全的 */
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    nvs_handle_t h;
    size_t len = sizeof(s_items);
    err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &h);
    if (err == ESP_OK) {
        err = nvs_get_blob(h, NVS_KEY_LIST, s_items, &len);
        nvs_close(h);
    }

    if (err != ESP_OK || len != sizeof(s_items)) {
        ESP_LOGI(TAG, "没有已存的闹钟数据，写入 5 组默认值（默认全部关闭）");
        seed_defaults();
        alarm_save();
    } else {
        ESP_LOGI(TAG, "已从 NVS 读出 %d 组闹钟", ALARM_MAX);
    }

    for (int i = 0; i < ALARM_MAX; i++) {
        ESP_LOGI(TAG, "  闹钟 %d：%02d:%02d %s 星期掩码 0x%02X", i + 1, s_items[i].hour,
                 s_items[i].minute, s_items[i].enabled ? "开" : "关", s_items[i].weekdays);
    }
    return ESP_OK;
}

alarm_item_t *alarm_get(int idx)
{
    if (idx < 0 || idx >= ALARM_MAX) {
        return NULL;
    }
    return &s_items[idx];
}

int alarm_check(const struct tm *tm_now)
{
    /* 已经有闹钟在响，不叠加 */
    if (s_ringing_idx >= 0) {
        return -1;
    }

    for (int i = 0; i < ALARM_MAX; i++) {
        if (!s_items[i].enabled) {
            continue;
        }
        if (s_items[i].hour != tm_now->tm_hour || s_items[i].minute != tm_now->tm_min) {
            continue;
        }
        /* 星期过滤：weekdays 为 0 表示只响一次，不判断星期 */
        if (s_items[i].weekdays != 0 &&
            !(s_items[i].weekdays & (1 << tm_now->tm_wday))) {
            continue;
        }
        /* 同一分钟只响一次 */
        if (s_last_fired_idx == i && s_last_fired_yday == tm_now->tm_yday &&
            s_last_fired_hour == tm_now->tm_hour && s_last_fired_min == tm_now->tm_min) {
            continue;
        }

        s_ringing_idx = i;
        s_last_fired_idx = i;
        s_last_fired_yday = tm_now->tm_yday;
        s_last_fired_hour = tm_now->tm_hour;
        s_last_fired_min = tm_now->tm_min;

        ESP_LOGI(TAG, "闹钟 %d 触发：%02d:%02d", i + 1, s_items[i].hour, s_items[i].minute);

        /* 只响一次的闹钟，触发后自动关掉，避免明天同一时刻再响 */
        if (s_items[i].weekdays == 0) {
            s_items[i].enabled = false;
            alarm_save();
            ESP_LOGI(TAG, "该闹钟为单次，已自动关闭");
        }
        return i;
    }
    return -1;
}

int alarm_ringing_index(void)
{
    return s_ringing_idx;
}

void alarm_dismiss(void)
{
    if (s_ringing_idx >= 0) {
        ESP_LOGI(TAG, "闹钟 %d 已关闭", s_ringing_idx + 1);
        s_ringing_idx = -1;
    }
}

void alarm_demo_ring(void)
{
    s_ringing_idx = 0;
    ESP_LOGI(TAG, "演示响铃（第 1 组）");
}
