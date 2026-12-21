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
#include "lunar.h"
#include "net_sntp.h"
#include "pomodoro.h"
#include "sdkconfig.h"
#include "ssd1306.h"
#include "ui_display.h"
#include "weather.h"
#include "weather_icons.h"

static const char *TAG = "ui";

#define OLED_W_PX 128

typedef enum {
    PAGE_CLOCK = 0,
    PAGE_LIST,
    PAGE_EDIT,
    PAGE_WEATHER,
    PAGE_LUNAR,
    PAGE_POMODORO,
} page_t;

static page_t s_page = PAGE_CLOCK;
static int s_cursor = 0;
static int s_edit_field = 0; /* 0=小时 1=分钟 */
static alarm_item_t s_edit_item; /* 编辑时的临时副本，取消不影响原数据 */
static volatile bool s_dirty = true;

/* ---------------- 各页面绘制 ---------------- */

/* WMO 天气代码 → 图标。
 * 判定顺序和 net/weather.c 里的 code_to_text() 必须一致，否则会出现
 * "文字说 SUNNY、图标画阴天"这种自己打自己脸的情况。 */
static const uint8_t *icon_for_code(int code)
{
    if (code == 0) return icon_sunny;
    if (code <= 2) return icon_partly;
    if (code == 3) return icon_cloudy;
    if (code == 45 || code == 48) return icon_fog;
    if (code >= 51 && code <= 57) return icon_drizzle;
    if (code >= 61 && code <= 67) return icon_rain;
    if (code >= 71 && code <= 77) return icon_snow;
    if (code >= 80 && code <= 82) return icon_shower;
    if (code >= 85 && code <= 86) return icon_snow;
    if (code >= 95) return icon_storm;
    return icon_cloudy;
}

/* WMO 天气代码 → 中文天气词。
 * 判定顺序必须和上面的 icon_for_code() 一模一样，改一处就要改另一处，
 * 否则会出现"字说晴、图标画阴"这种自相矛盾的界面。 */
static const char *text_cn_for_code(int code)
{
    if (code == 0) return "晴";
    if (code <= 2) return "多云";
    if (code == 3) return "阴";
    if (code == 45 || code == 48) return "雾";
    if (code >= 51 && code <= 57) return "毛毛雨";
    if (code >= 61 && code <= 67) return "雨";
    if (code >= 71 && code <= 77) return "雪";
    if (code >= 80 && code <= 82) return "阵雨";
    if (code >= 85 && code <= 86) return "雪";
    if (code >= 95) return "雷雨";
    return "多云";
}

/* 天气页布局（128x64，汉字 16x16，图标 32x32 按 1:1 画不放大）：
 *   y 0..15   重庆（左）              多云（右对齐）
 *   y16..37   图标(0,16)     温度 40..76 / 度 78..94
 *   y38..45                  区间 40..69
 *   y46..61   更新(0,46) + 时间(36,50)
 */
static void draw_weather_page(void)
{
    char buf[24];
    weather_data_t wd;
    bool has = weather_get(&wd);

    ssd1306_clear();

    if (!has) {
        /* 没有数据时别画半张残图，直接给一句人话 */
        int w = ssd1306_cjk_width("无数据", 1);
        ssd1306_draw_cjk((OLED_W_PX - w) / 2, 14, "无数据", 1);
        w = ssd1306_cjk_width("检查网络", 1);
        ssd1306_draw_cjk((OLED_W_PX - w) / 2, 36, "检查网络", 1);
        ssd1306_flush();
        return;
    }

    /* 左上：中文城市名（menuconfig 里配的那个） */
    ssd1306_draw_cjk(0, 0, CONFIG_APP_WEATHER_CITY_CN, 1);

    /* 右上：天气词右对齐，最长三个字（毛毛雨）也放得下 */
    const char *txt = text_cn_for_code(wd.code);
    int tw = ssd1306_cjk_width(txt, 1);
    ssd1306_draw_cjk(OLED_W_PX - tw, 0, txt, 1);

    /* 左边：32×32 图标，1:1 画，不再放大 */
    ssd1306_draw_bitmap(0, 16, icon_for_code(wd.code), WEATHER_ICON_W, WEATHER_ICON_H, 1);

    /* 右边：3 倍大字号当前温度 + 单位 */
    snprintf(buf, sizeof(buf), "%d", wd.temp_c);
    ssd1306_draw_text(40, 16, buf, 3);
    ssd1306_draw_cjk(78, 19, "度", 1);

    /* 今日区间。字库没有 '~'，只能用 '-' */
    snprintf(buf, sizeof(buf), "%d-%d", wd.temp_min, wd.temp_max);
    ssd1306_draw_text(40, 38, buf, 1);

    /* 底行：更新时间 */
    ssd1306_draw_cjk(0, 46, "更新", 1);
    snprintf(buf, sizeof(buf), "%02d:%02d", wd.hour, wd.minute);
    ssd1306_draw_text(36, 50, buf, 1);

    ssd1306_flush();
}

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
        /* 字库里没有 '/'，温度区间用 '-' 连 */
        snprintf(buf, sizeof(buf), "%d-%dC %s", wd.temp_min, wd.temp_max, wd.text);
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

/* 农历页（拓展功能）：四行信息放不下，只留三项——生肖、月日、干支年。
 * 公历日期在主界面已经有了，不重复占地方。
 *   y 0..15   农历（左）        属马（右对齐）
 *   y22..37   十月廿六（居中，闰月会变成五个字）
 *   y44..59   丙午年（居中）
 */
static void draw_lunar_page(void)
{
    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);

    char buf[24];
    ssd1306_clear();

    lunar_date_t ld;
    if (!lunar_from_solar(tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday, &ld)) {
        /* 表只覆盖 2024-2040，超出范围就直说，不瞎猜一个日期 */
        int w = ssd1306_cjk_width("农历", 1);
        ssd1306_draw_cjk((OLED_W_PX - w) / 2, 14, "农历", 1);
        w = ssd1306_cjk_width("无数据", 1);
        ssd1306_draw_cjk((OLED_W_PX - w) / 2, 36, "无数据", 1);
        ssd1306_flush();
        return;
    }

    ssd1306_draw_cjk(0, 0, "农历", 1);
    /* 只写"马年"不写"属马"：属字 12 笔，16x16 下笔画粘连成一团，看不清 */
    snprintf(buf, sizeof(buf), "%s年", lunar_zodiac_name(&ld));
    int w = ssd1306_cjk_width(buf, 1);
    ssd1306_draw_cjk(OLED_W_PX - w, 0, buf, 1);

    char mb[12];
    char db[12];
    lunar_month_name(&ld, mb, sizeof(mb));
    lunar_day_name(&ld, db, sizeof(db));
    snprintf(buf, sizeof(buf), "%s%s", mb, db);
    w = ssd1306_cjk_width(buf, 1);
    ssd1306_draw_cjk((OLED_W_PX - w) / 2, 22, buf, 1);

    snprintf(buf, sizeof(buf), "%s年", lunar_gz_name(&ld));
    w = ssd1306_cjk_width(buf, 1);
    ssd1306_draw_cjk((OLED_W_PX - w) / 2, 44, buf, 1);

    ssd1306_flush();
}

/* 番茄钟页（拓展功能）：
 *   y 0..15   番茄钟（左）        专注 / 休息（右）
 *   y18..39   25:00（3 倍字，居中）
 *   y46..61   K4 开始 / 暂停（左）        25分（右，仅未开始时显示）
 */
static void draw_pomodoro(void)
{
    char buf[16];
    const int sec = pomodoro_remaining_sec();

    ssd1306_clear();

    ssd1306_draw_cjk(0, 0, "番茄钟", 1);
    const char *phase = pomodoro_is_break() ? "休息" : "专注";
    int w = ssd1306_cjk_width(phase, 1);
    ssd1306_draw_cjk(OLED_W_PX - w, 0, phase, 1);

    snprintf(buf, sizeof(buf), "%02d:%02d", sec / 60, sec % 60);
    w = ssd1306_text_width(buf, 3);
    ssd1306_draw_text((OLED_W_PX - w) / 2, 18, buf, 3);

    /* 底部左："K4" + 开始/暂停。中英文分开画：5x7 字高 7，画在 y=50 才和 16px 汉字垂直居中对齐 */
    ssd1306_draw_text(0, 50, "K4", 1);
    ssd1306_draw_cjk(15, 46, pomodoro_running() ? "暂停" : "开始", 1);

    /* 底部右：可调时长，没在计时才显示，避免"正在跑却写着 25 分"的误导 */
    if (!pomodoro_running()) {
        snprintf(buf, sizeof(buf), "%d", pomodoro_focus_min());
        w = ssd1306_text_width(buf, 1);
        ssd1306_draw_text(OLED_W_PX - 16 - w - 1, 50, buf, 1);
        ssd1306_draw_cjk(OLED_W_PX - 16, 46, "分", 1);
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
        } else if (id == KEY_UP && ev == KEY_EVENT_SHORT_PRESS) {
            /* 短按 K2 进农历页；长按 K2 是语音播报，两者不冲突 */
            s_page = PAGE_LUNAR;
            ESP_LOGI(TAG, "进入农历页");
        } else if (id == KEY_UP && ev == KEY_EVENT_LONG_PRESS) {
            /* 长按 K2 播报当前时间，验证语音播报不用等闹钟 */
            time_t now = time(NULL);
            struct tm tm_now;
            localtime_r(&now, &tm_now);
            voice_speak_time(tm_now.tm_hour, tm_now.tm_min);
            s_dirty = true;
        } else if (id == KEY_DOWN && ev == KEY_EVENT_SHORT_PRESS) {
            /* 短按 K3 进天气页 */
            s_page = PAGE_WEATHER;
            ESP_LOGI(TAG, "进入天气页");
        } else if (id == KEY_OK && ev == KEY_EVENT_SHORT_PRESS) {
            /* 短按 K4 进番茄钟。K4 在主界面原本没有功能，正好给它 */
            s_page = PAGE_POMODORO;
            ESP_LOGI(TAG, "进入番茄钟页");
        }
        break;

    case PAGE_WEATHER:
        /* 天气页只有一个动作：K1 返回主界面 */
        if (id == KEY_ID) {
            s_page = PAGE_CLOCK;
            ESP_LOGI(TAG, "退出天气页");
        }
        break;

    case PAGE_LUNAR:
        /* 农历页同理，K1 返回 */
        if (id == KEY_ID) {
            s_page = PAGE_CLOCK;
            ESP_LOGI(TAG, "退出农历页");
        }
        break;

    case PAGE_POMODORO:
        /* K4 开始/暂停，长按 K4 复位，K2/K3 加减专注时长，K1 返回（计时在后台继续） */
        if (id == KEY_OK && ev == KEY_EVENT_SHORT_PRESS) {
            pomodoro_toggle();
        } else if (id == KEY_OK && ev == KEY_EVENT_LONG_PRESS) {
            pomodoro_reset();
        } else if (id == KEY_UP && ev == KEY_EVENT_SHORT_PRESS) {
            pomodoro_adjust(+1);
        } else if (id == KEY_DOWN && ev == KEY_EVENT_SHORT_PRESS) {
            pomodoro_adjust(-1);
        } else if (id == KEY_ID) {
            s_page = PAGE_CLOCK;
            ESP_LOGI(TAG, "退出番茄钟页，计时%s", pomodoro_running() ? "继续" : "未运行");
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
    uint32_t last_gen = alarm_generation(); /* 上一轮看到的闹钟数据版本 */
    while (1) {
        /* 手机网页改了闹钟（alarm_save 会让版本号 +1），立刻重画当前页 */
        uint32_t gen = alarm_generation();
        if (gen != last_gen) {
            last_gen = gen;
            s_dirty = true;
        }

        time_t now = time(NULL);
        struct tm tm_now;
        localtime_r(&now, &tm_now);

        /* 每秒做一次闹钟判定 */
        if (tm_now.tm_sec != last_sec) {
            last_sec = tm_now.tm_sec;
            if (alarm_check(&tm_now) >= 0) {
                s_dirty = true;
            }
            /* 主界面要跟着秒走；天气页也每秒重画，数据更新后能自己反映出来；
             * 番茄钟页倒计时每秒变一次，同样每秒重画 */
            if (s_page == PAGE_CLOCK || s_page == PAGE_WEATHER || s_page == PAGE_POMODORO) {
                s_dirty = true;
            }
            /* 农历页一天只变一次，只在零点重画，平时不刷屏 */
            if (s_page == PAGE_LUNAR && tm_now.tm_hour == 0 && tm_now.tm_min == 0 &&
                tm_now.tm_sec == 0) {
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
            case PAGE_WEATHER: draw_weather_page(); break;
            case PAGE_LUNAR: draw_lunar_page(); break;
            case PAGE_POMODORO: draw_pomodoro(); break;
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
    ESP_LOGI(TAG, "界面模块启动：K1 闹钟列表 / 长按 K1 试响铃，K2 农历 / 长按 K2 报时，"
                  "K3 天气，K4 番茄钟");
    return ESP_OK;
}
