/* 界面模块 —— 负责人：组员 B
 *
 * 三个页面：
 *   PAGE_CLOCK  主界面：大号时分 + 日期 + 网络状态
 *   PAGE_LIST   闹钟列表：上下选、确认键开关、长按确认键进编辑
 *   PAGE_EDIT   改时间：上下键加减，确认键切换"时→分→保存"
 *
 * 闹钟响起时全屏接管，任意键关闭（音频模块做好后在这里补一声）。
 *
 * 按键约定：
 *   KEY1（左一）返回/翻页     KEY2 上一条/加一
 *   KEY3（右二）下一条/减一    KEY4（最右）确认/开关，长按进编辑
 */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "alarm.h"
#include "audio_player.h"
#include "audio_voice.h"
#include "font5x7.h"
#include "keypad.h"
#include "net_sntp.h"
#include "ssd1306.h"
#include "ui_display.h"
#include "weather.h"

static const char *TAG = "ui";

#define OLED_W_PX 128

typedef enum {
    PAGE_CLOCK = 0,
    PAGE_LIST,
    PAGE_EDIT,
} page_t;

static page_t s_page = PAGE_CLOCK;
static int s_cursor = 0;
static int s_edit_field = 0; /* 0=小时 1=分钟 */
static alarm_item_t s_edit_item; /* 编辑时的临时副本，取消不影响原数据 */
static volatile bool s_dirty = true;

/* ---------------- 各页面绘制 ---------------- */

static void draw_clock(const struct tm *tm_now)
{
    char buf[32];

    ssd1306_clear();

    snprintf(buf, sizeof(buf), "%02d:%02d", tm_now->tm_hour, tm_now->tm_min);
    int w = ssd1306_text_width(buf, 3);
    ssd1306_draw_text((OLED_W_PX - w) / 2, 2, buf, 3);

    snprintf(buf, sizeof(buf), "%04d-%02d-%02d", tm_now->tm_year + 1900,
             tm_now->tm_mon + 1, tm_now->tm_mday);
    w = ssd1306_text_width(buf, 1);
    ssd1306_draw_text((OLED_W_PX - w) / 2, 27, buf, 1);

    snprintf(buf, sizeof(buf), "%s    %02dS", alarm_weekday_name(tm_now->tm_wday),
             tm_now->tm_sec);
    ssd1306_draw_text(6, 38, buf, 1);

    /* 下两行：左边天气，右边网络状态（128px 宽只放得下两栏） */
    weather_data_t wd;
    bool has_weather = weather_get(&wd);
    const char *net_status = net_time_synced() ? "NTP OK"
                             : net_wifi_connected() ? "NTP --"
                                                    : "OFFLINE";

    if (has_weather) {
        snprintf(buf, sizeof(buf), "%d/%dC %s", wd.temp_min, wd.temp_max, wd.text);
    } else {
        snprintf(buf, sizeof(buf), "--/--C NO DATA");
    }
    ssd1306_draw_text(0, 52, buf, 1);

    /* 网络状态靠右对齐 */
    int nw = ssd1306_text_width(net_status, 1);
    ssd1306_draw_text(OLED_W_PX - nw, 52, net_status, 1);

    ssd1306_flush();
}

static void draw_list(void)
{
    ssd1306_clear();
    ssd1306_draw_text(0, 0, "ALARM LIST", 1);

    for (int i = 0; i < ALARM_MAX; i++) {
        alarm_item_t *item = alarm_get(i);
        if (item == NULL) {
            continue;
        }
        int y = 13 + i * 10;
        char buf[12];

        if (i == s_cursor) {
            ssd1306_draw_char(0, y, '>', 1);
        }
        snprintf(buf, sizeof(buf), "%d", i + 1);
        ssd1306_draw_text(8, y, buf, 1);

        snprintf(buf, sizeof(buf), "%02d:%02d", item->hour, item->minute);
        ssd1306_draw_text(18, y, buf, 1);

        ssd1306_draw_text(52, y, item->enabled ? "ON " : "OFF", 1);
        ssd1306_draw_text(76, y, item->weekdays == 0 ? "ONCE" : "DAILY", 1);
    }
    ssd1306_flush();
}

static void draw_edit(void)
{
    char buf[24];
    char shown[8];
    bool blink_on = ((xTaskGetTickCount() / pdMS_TO_TICKS(400)) % 2) == 0;

    ssd1306_clear();
    snprintf(buf, sizeof(buf), "SET ALARM %d", s_cursor + 1);
    ssd1306_draw_text(0, 0, buf, 1);

    /* 正在改的那两位闪烁：灭的相位显示成空格 */
    snprintf(shown, sizeof(shown), "%02d:%02d", s_edit_item.hour, s_edit_item.minute);
    if (!blink_on) {
        if (s_edit_field == 0) {
            shown[0] = ' ';
            shown[1] = ' ';
        } else {
            shown[3] = ' ';
            shown[4] = ' ';
        }
    }
    int w = ssd1306_text_width(shown, 3);
    ssd1306_draw_text((OLED_W_PX - w) / 2, 16, shown, 3);

    ssd1306_draw_text(0, 44, s_edit_field == 0 ? "UP/DN HOUR" : "UP/DN MINUTE", 1);
    ssd1306_draw_text(0, 54, "OK=NEXT  K1=CANCEL", 1);

    ssd1306_flush();
}

static void draw_ringing(const struct tm *tm_now)
{
    /* 300ms 闪一次，比静态画面显眼 */
    bool on = ((xTaskGetTickCount() / pdMS_TO_TICKS(300)) % 2) == 0;
    ssd1306_clear();

    if (on) {
        alarm_item_t *item = alarm_get(alarm_ringing_index());
        int w = ssd1306_text_width("ALARM", 3);
        ssd1306_draw_text((OLED_W_PX - w) / 2, 4, "ALARM", 3);

        char buf[16];
        if (item != NULL) {
            snprintf(buf, sizeof(buf), "%02d:%02d", item->hour, item->minute);
        } else {
            snprintf(buf, sizeof(buf), "%02d:%02d", tm_now->tm_hour, tm_now->tm_min);
        }
        w = ssd1306_text_width(buf, 2);
        ssd1306_draw_text((OLED_W_PX - w) / 2, 32, buf, 2);
        ssd1306_draw_text(4, 54, "PRESS ANY KEY", 1);
    }
    ssd1306_flush();
}

/* ---------------- 按键处理 ---------------- */

static void handle_key(key_id_t id, key_event_t ev)
{
    /* 闹钟响的时候任何按键都先关闹钟 */
    if (alarm_ringing_index() >= 0) {
        alarm_dismiss();
        s_dirty = true;
        return;
    }

    switch (s_page) {
    case PAGE_CLOCK:
        if (id == KEY_ID && ev == KEY_EVENT_SHORT_PRESS) {
            s_page = PAGE_LIST;
            ESP_LOGI(TAG, "进入闹钟列表");
        } else if (id == KEY_ID && ev == KEY_EVENT_LONG_PRESS) {
            /* 长按 K1 立刻试响铃，答辩演示用 */
            alarm_demo_ring();
        } else if (id == KEY_UP && ev == KEY_EVENT_LONG_PRESS) {
            /* 长按 K2 播报当前时间，验证语音播报不用等闹钟 */
            time_t now = time(NULL);
            struct tm tm_now;
            localtime_r(&now, &tm_now);
            voice_speak_time(tm_now.tm_hour, tm_now.tm_min);
            s_dirty = true;
        }
        break;

    case PAGE_LIST: {
        alarm_item_t *item = alarm_get(s_cursor);
        if (id == KEY_UP && ev == KEY_EVENT_SHORT_PRESS) {
            s_cursor = (s_cursor + ALARM_MAX - 1) % ALARM_MAX;
        } else if (id == KEY_DOWN && ev == KEY_EVENT_SHORT_PRESS) {
            s_cursor = (s_cursor + 1) % ALARM_MAX;
        } else if (id == KEY_OK && ev == KEY_EVENT_SHORT_PRESS) {
            if (item != NULL) {
                item->enabled = !item->enabled;
                alarm_save();
                ESP_LOGI(TAG, "闹钟 %d 现在%s", s_cursor + 1, item->enabled ? "开启" : "关闭");
            }
        } else if (id == KEY_OK && ev == KEY_EVENT_LONG_PRESS) {
            if (item != NULL) {
                s_edit_item = *item;
                s_edit_field = 0;
                s_page = PAGE_EDIT;
                ESP_LOGI(TAG, "编辑闹钟 %d", s_cursor + 1);
            }
        } else if (id == KEY_ID) {
            s_page = PAGE_CLOCK;
            ESP_LOGI(TAG, "返回主界面");
        }
        break;
    }

    case PAGE_EDIT:
        if (ev == KEY_EVENT_SHORT_PRESS && id == KEY_UP) {
            if (s_edit_field == 0) {
                s_edit_item.hour = (s_edit_item.hour + 1) % 24;
            } else {
                s_edit_item.minute = (s_edit_item.minute + 1) % 60;
            }
        } else if (ev == KEY_EVENT_SHORT_PRESS && id == KEY_DOWN) {
            if (s_edit_field == 0) {
                s_edit_item.hour = (s_edit_item.hour + 23) % 24;
            } else {
                s_edit_item.minute = (s_edit_item.minute + 59) % 60;
            }
        } else if (ev == KEY_EVENT_SHORT_PRESS && id == KEY_OK) {
            if (s_edit_field == 0) {
                s_edit_field = 1;
            } else {
                /* 落到真数据并保存 */
                alarm_item_t *item = alarm_get(s_cursor);
                if (item != NULL) {
                    *item = s_edit_item;
                    alarm_save();
                    ESP_LOGI(TAG, "闹钟 %d 改为 %02d:%02d", s_cursor + 1, item->hour,
                             item->minute);
                }
                s_page = PAGE_LIST;
            }
        } else if (id == KEY_ID) {
            s_page = PAGE_LIST; /* 取消，不落盘 */
            ESP_LOGI(TAG, "放弃编辑");
        }
        break;

    default:
        break;
    }
    s_dirty = true;
}

/* ---------------- 主任务 ---------------- */

static void ui_task(void *arg)
{
    int last_sec = -1;
    int ring_shown = -1; /* 上一轮看到的响铃状态，用于启停声音 */
    while (1) {
        time_t now = time(NULL);
        struct tm tm_now;
        localtime_r(&now, &tm_now);

        /* 每秒做一次闹钟判定 */
        if (tm_now.tm_sec != last_sec) {
            last_sec = tm_now.tm_sec;
            if (alarm_check(&tm_now) >= 0) {
                s_dirty = true;
            }
            /* 主界面要跟着秒走 */
            if (s_page == PAGE_CLOCK) {
                s_dirty = true;
            }
        }

        /* 响铃状态一变就同步声音，不管闹钟是被判定的还是按键关的 */
        int ring = alarm_ringing_index();
        if (ring >= 0 && ring_shown < 0) {
            draw_ringing(&tm_now);   /* 先把闹钟画面亮出来 */
            voice_speak_alarm(tm_now.tm_hour, tm_now.tm_min);     /* 再播人声提示（约 2 秒，阻塞） */
            audio_player_alarm_start(); /* 最后接上"滴滴"循环 */
        } else if (ring < 0 && ring_shown >= 0) {
            audio_player_alarm_stop();
        }
        ring_shown = ring;

        if (alarm_ringing_index() >= 0) {
            draw_ringing(&tm_now); /* 自己会按时间相位闪烁，不用 dirty 控制 */
        } else if (s_dirty) {
            s_dirty = false;
            switch (s_page) {
            case PAGE_CLOCK: draw_clock(&tm_now); break;
            case PAGE_LIST:  draw_list(); break;
            case PAGE_EDIT:  draw_edit(); break;
            }
        } else if (s_page == PAGE_EDIT) {
            /* 编辑页要保持闪烁，400ms 重画一次 */
            draw_edit();
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

esp_err_t ui_display_init(void)
{
    ESP_ERROR_CHECK(ssd1306_init());
    ESP_ERROR_CHECK(keypad_init(handle_key));

    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    draw_clock(&tm_now);

    xTaskCreate(ui_task, "ui_task", 4096, NULL, 5, NULL);
    ESP_LOGI(TAG, "界面模块启动：K1 进闹钟列表，K4 开关，长按 K4 改时间");
    return ESP_OK;
}
