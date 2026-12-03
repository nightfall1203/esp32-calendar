/* 界面模块 —— 负责人：组员 B
 *
 * 当前实现：
 *   主界面 = 大号时分 + 日期 + 星期/秒 + 网络状态
 *   每秒检查一次时间，秒数变了才重画，避免无谓刷屏
 *
 * 待实现：
 *   四路按键（GPIO1/2/3/6）扫描与消抖
 *   界面状态机：主界面 / 闹钟列表 / 设置 / 天气
 *   "当前时间字符串"和"闹钟状态"的对外接口
 */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "net_sntp.h"
#include "ssd1306.h"
#include "ui_display.h"

static const char *TAG = "ui";

/* 主界面：大号 HH:MM，下面一行日期，再下面一行星期与秒，最后一行网络状态 */
static void draw_main_screen(const struct tm *tm_now)
{
    char buf[32];

    ssd1306_clear();

    /* 第一行：时:分，放大 3 倍 = 15 像素宽 x 21 高，水平居中 */
    snprintf(buf, sizeof(buf), "%02d:%02d", tm_now->tm_hour, tm_now->tm_min);
    int w = ssd1306_text_width(buf, 3);
    ssd1306_draw_text((128 - w) / 2, 2, buf, 3);

    /* 第二行：日期 */
    snprintf(buf, sizeof(buf), "%04d-%02d-%02d", tm_now->tm_year + 1900,
             tm_now->tm_mon + 1, tm_now->tm_mday);
    w = ssd1306_text_width(buf, 1);
    ssd1306_draw_text((128 - w) / 2, 27, buf, 1);

    /* 第三行：星期 + 秒 */
    static const char *week[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
    snprintf(buf, sizeof(buf), "%s      %02dS", week[tm_now->tm_wday], tm_now->tm_sec);
    ssd1306_draw_text(12, 38, buf, 1);

    /* 第四行：校时状态 */
    if (net_time_synced()) {
        snprintf(buf, sizeof(buf), "NTP OK   WIFI OK");
    } else if (net_wifi_connected()) {
        snprintf(buf, sizeof(buf), "WIFI OK  NTP --");
    } else {
        snprintf(buf, sizeof(buf), "OFFLINE  USING RTC");
    }
    ssd1306_draw_text(6, 52, buf, 1);

    ssd1306_flush();
}

static void ui_task(void *arg)
{
    int last_sec = -1;
    while (1) {
        time_t now = time(NULL);
        struct tm tm_now;
        localtime_r(&now, &tm_now);
        if (tm_now.tm_sec != last_sec) {
            last_sec = tm_now.tm_sec;
            draw_main_screen(&tm_now);
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

esp_err_t ui_display_init(void)
{
    ESP_ERROR_CHECK(ssd1306_init());

    /* 先画一帧，让屏幕立刻有内容，不用等时间生效 */
    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    draw_main_screen(&tm_now);

    xTaskCreate(ui_task, "ui_task", 4096, NULL, 4, NULL);
    ESP_LOGI(TAG, "界面模块启动，主界面每 100ms 检查一次时间变化");
    return ESP_OK;
}
