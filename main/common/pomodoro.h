/* 番茄钟（拓展功能）—— 专注 25 分钟 / 休息 5 分钟
 *
 * 为什么单独放一个模块：闹钟那套是"到点响"，番茄钟是"倒计时 + 开始/暂停 +
 * 阶段交替"，状态机不一样，混进 alarm.c 会把那边搞乱。
 *
 * 计时用 TickType_t 记结束时刻，而不是每秒减一：每秒减一会累积漂移，
 * 25 分钟下来差几十秒，答辩演示时被看出来很尴尬。
 */
#pragma once

#include <stdbool.h>

#include "esp_err.h"

#define POMODORO_FOCUS_DEFAULT_MIN 25
#define POMODORO_BREAK_MIN 5

esp_err_t pomodoro_init(void);

/* 开始 / 暂停 / 继续。结束时已经自动回到"未开始"，这个键就是再开一轮 */
void pomodoro_toggle(void);

/* 结束本轮并复位到专注阶段的初始时长 */
void pomodoro_reset(void);

/* 调整专注时长（只在没在计时的时候生效） */
void pomodoro_adjust(int delta_min);

bool pomodoro_running(void);

/* 当前阶段是不是休息 */
bool pomodoro_is_break(void);

/* 剩余秒数 */
int pomodoro_remaining_sec(void);

/* 当前设置的专注时长（分钟） */
int pomodoro_focus_min(void);
