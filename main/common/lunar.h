/* 公历 ↔ 农历换算 —— 拓展功能：农历显示
 *
 * 农历不是算术公式能推出来的：每个月从哪天开始取决于"合朔"时刻，闰月取决于
 * 二十四节气，都要靠天文观测后由国家发布。所以固件里存的是一张表
 * （main/common/lunar_table.h），由 tools/gen_lunar_table.py 生成。
 *
 * 表只覆盖 2024-2040 年。超出范围直接返回 false，绝不硬猜——
 * 猜错的农历日期比不显示更糟。
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    int year;    /* 农历年，如 2026 */
    int month;   /* 1..12 */
    int day;     /* 1..30 */
    bool leap;   /* 这个月是不是闰月 */
} lunar_date_t;

/* 公历 → 农历。成功返回 true；日期超出数据表范围返回 false */
bool lunar_from_solar(int sy, int sm, int sd, lunar_date_t *out);

/* 月名："正月"/"十月"/"冬月"/"腊月"，闰月前面加"闰"。buf 至少 12 字节 */
void lunar_month_name(const lunar_date_t *d, char *buf, size_t n);

/* 日名："初一"…"初十"/"十一"…"十九"/"二十"/"廿一"…"三十"。buf 至少 9 字节 */
void lunar_day_name(const lunar_date_t *d, char *buf, size_t n);

/* 干支，如 "丙午"（静态字符串，不用释放） */
const char *lunar_gz_name(const lunar_date_t *d);

/* 生肖，如 "马"（静态字符串） */
const char *lunar_zodiac_name(const lunar_date_t *d);
