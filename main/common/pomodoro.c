/* 番茄钟实现 */
#include <stdint.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "audio_player.h"
#include "pomodoro.h"

static const char *TAG = "pomo";

static volatile bool s_running = false;
static volatile bool s_break = false;      /* false=专注 true=休息 */
static volatile int s_focus_min = POMODORO_FOCUS_DEFAULT_MIN;
static int s_remain_sec = POMODORO_FOCUS_DEFAULT_MIN * 60; /* 暂停时的存量 */
static TickType_t s_end_tick = 0;

static int phase_seconds(bool is_break)
{
    return (is_break ? POMODORO_BREAK_MIN : s_focus_min) * 60;
}

static void ring_once(void)
{
    /* 复用闹钟的"嘟嘟"：开 2.5 秒就关，不用用户按键，不会和闹钟抢状态 */
    audio_player_alarm_start();
    vTaskDelay(pdMS_TO_TICKS(2500));
    audio_player_alarm_stop();
}

static void pomo_task(void *arg)
{
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(200));
        if (!s_running) {
            continue;
        }
        if ((int32_t)(xTaskGetTickCount() - s_end_tick) < 0) {
            continue;
        }

        /* 到点：切阶段、停下等用户决定下一轮 */
        s_running = false;
        s_break = !s_break;
        s_remain_sec = phase_seconds(s_break);
        ESP_LOGI(TAG, "%s结束，下一阶段：%s（%d 分钟）", s_break ? "专注" : "休息",
                 s_break ? "休息" : "专注", s_remain_sec / 60);
        ring_once();
    }
}

esp_err_t pomodoro_init(void)
{
    xTaskCreate(pomo_task, "pomo_task", 3072, NULL, 4, NULL);
    ESP_LOGI(TAG, "番茄钟就绪：专注 %d 分钟 / 休息 %d 分钟", s_focus_min, POMODORO_BREAK_MIN);
    return ESP_OK;
}

void pomodoro_toggle(void)
{
    if (s_running) {
        s_remain_sec = pomodoro_remaining_sec();
        s_running = false;
        ESP_LOGI(TAG, "暂停，剩余 %d:%02d", s_remain_sec / 60, s_remain_sec % 60);
        return;
    }
    if (s_remain_sec <= 0) {
        s_remain_sec = phase_seconds(s_break);
    }
    s_end_tick = xTaskGetTickCount() + pdMS_TO_TICKS(s_remain_sec * 1000);
    s_running = true;
    ESP_LOGI(TAG, "%s开始，共 %d 分钟", s_break ? "休息" : "专注", s_remain_sec / 60);
}

void pomodoro_reset(void)
{
    s_running = false;
    s_break = false;
    s_remain_sec = s_focus_min * 60;
    ESP_LOGI(TAG, "已复位到专注 %d 分钟", s_focus_min);
}

void pomodoro_adjust(int delta_min)
{
    if (s_running) {
        return; /* 计时中改时长没有意义，直接忽略 */
    }
    int v = s_focus_min + delta_min;
    if (v < 1) {
        v = 1;
    }
    if (v > 60) {
        v = 60;
    }
    s_focus_min = v;
    s_break = false;
    s_remain_sec = v * 60;
    ESP_LOGI(TAG, "专注时长改为 %d 分钟", v);
}

bool pomodoro_running(void)
{
    return s_running;
}

bool pomodoro_is_break(void)
{
    return s_break;
}

int pomodoro_remaining_sec(void)
{
    if (!s_running) {
        return s_remain_sec;
    }
    int32_t ms = (int32_t)(s_end_tick - xTaskGetTickCount()) * portTICK_PERIOD_MS;
    if (ms <= 0) {
        return 0;
    }
    return (ms + 999) / 1000; /* 向上取整，刚开始时显示 25:00 而不是 24:59 */
}

int pomodoro_focus_min(void)
{
    return s_focus_min;
}
