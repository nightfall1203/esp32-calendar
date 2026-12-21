/* 闹钟数据与触发判定 —— 负责人：组长
 *
 * 设计要点：
 *   1. 最多 5 组，存在 NVS 里，断电不丢
 *   2. 每组 = 时 + 分 + 重复星期掩码 + 是否启用
 *   3. weekdays 为 0 表示"只响一次"，响完自动关掉
 *   4. 同一分钟最多触发一次，避免秒级检查反复触发
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include "esp_err.h"

#define ALARM_MAX 5

/* 星期掩码的位定义：bit0=周日, bit1=周一 ... bit6=周六 */
#define ALARM_EVERYDAY 0x7F

typedef struct {
    uint8_t hour;     /* 0~23 */
    uint8_t minute;   /* 0~59 */
    uint8_t weekdays; /* 见上方位定义，0 表示只响一次 */
    bool enabled;
} alarm_item_t;

/* 初始化：读 NVS；首次运行写入 5 组默认值（全部未启用） */
esp_err_t alarm_init(void);

/* 取某组闹钟，下标越界返回 NULL。改完内容后调用 alarm_save() 落盘 */
alarm_item_t *alarm_get(int idx);

/* 把当前内存中的数据写回 NVS */
esp_err_t alarm_save(void);

/* 网页设置闹钟用：把某组闹钟改成新的时间/重复规则/开关，并写进 NVS。
 * 参数越界返回 ESP_ERR_INVALID_ARG，原数据不动。
 * weekdays 只能是 0（只响一次）或 0x7F（每天）。 */
esp_err_t alarm_set(int idx, uint8_t hour, uint8_t minute, uint8_t weekdays, bool enabled);

/* 网页设置闹钟用：一次把 5 组数据复制出来（带锁，避免读到改了一半的数据） */
void alarm_read_all(alarm_item_t out[ALARM_MAX]);

/* 闹钟数据版本号：每次写 NVS（alarm_save）就加 1。
 * 界面任务发现版本号变了就重画，手机网页改完闹钟屏幕马上跟着变。 */
uint32_t alarm_generation(void);

/* 每秒调一次。返回本次触发的闹钟下标，没有触发返回 -1 */
int alarm_check(const struct tm *tm_now);

/* 正在响的闹钟下标，-1 表示当前没在响 */
int alarm_ringing_index(void);

/* 关闭当前正在响的闹钟（按任意键/超时都调这个） */
void alarm_dismiss(void);

/* 把 "星期几" 转成显示用的三字母缩写，例如 WED */
const char *alarm_weekday_name(int wday);

/* 演示用：立刻让第 1 组闹钟"响"起来，用于验收演示和自测触发流程 */
void alarm_demo_ring(void);
