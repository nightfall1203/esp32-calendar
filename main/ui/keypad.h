/* 四路按键驱动（含消抖）—— 负责人：组员 B
 *
 * 板上接法：KEY1~KEY4 分别接 GPIO1/2/3/6，外部 10k 上拉到 3.3V，按下接地。
 * 所以"按下"读到的低电平，未按下是高电平。
 *
 * 事件模型：
 *   短按 —— 松开时上报
 *   长按 —— 按住超过 800ms 时上报一次，松开不再上报
 * 回调在按键任务里执行，回调里不要做耗时操作（刷屏可以，但要快）。
 */
#pragma once

#include <stdbool.h>

#include "esp_err.h"

typedef enum {
    KEY_ID = 0, /* KEY1 -> GPIO1   返回 / 翻页 */
    KEY_UP,     /* KEY2 -> GPIO2   上一条 / 加一 */
    KEY_DOWN,   /* KEY3 -> GPIO3   下一条 / 减一 */
    KEY_OK,     /* KEY4 -> GPIO6   确认 / 开关 */
    KEY_COUNT
} key_id_t;

typedef enum {
    KEY_EVENT_SHORT_PRESS,
    KEY_EVENT_LONG_PRESS,
} key_event_t;

typedef void (*key_cb_t)(key_id_t id, key_event_t ev);

/* 初始化 GPIO 并启动扫描任务 */
esp_err_t keypad_init(key_cb_t cb);

/* 当前某键是否处于按下状态（给需要"连按加速"的场景用） */
bool keypad_is_down(key_id_t id);
