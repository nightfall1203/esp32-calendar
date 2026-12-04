/* 公历 → 农历换算实现。思路：
 *   1. 把公历日期换算成"从 1970-01-01 起的天数"（整数，避开时区和闰秒）
 *   2. 在表里找到春节不晚于这一天的最后一个农历年
 *   3. 从春节开始逐月减月长，减到减不动为止，剩下的就是日
 */
#include <stdio.h>
#include <string.h>

#include "lunar.h"
#include "lunar_table.h"

/* 公历 → 儒略日式的天序号（Howard Hinnant 的 days_from_civil 算法） */
static long days_from_civil(int y, int m, int d)
{
    y -= (m <= 2);
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153u * (unsigned)(m + (m > 2 ? -3 : 9)) + 2u) / 5u + (unsigned)d - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return (long)era * 146097L + (long)doe - 719468L;
}

static long table_cny_days(int i)
{
    return days_from_civil(lunar_table[i].year, lunar_table[i].cny_mon,
                           lunar_table[i].cny_day);
}

bool lunar_from_solar(int sy, int sm, int sd, lunar_date_t *out)
{
    if (out == NULL || sm < 1 || sm > 12 || sd < 1 || sd > 31) {
        return false;
    }
    const long target = days_from_civil(sy, sm, sd);

    for (int i = 0; i < (int)LUNAR_TABLE_N; i++) {
        const long cny = table_cny_days(i);
        /* 本年春节之后的日期才算本农历年；下一年春节那天属于下一年 */
        const long next = (i + 1 < (int)LUNAR_TABLE_N) ? table_cny_days(i + 1) : cny + 400;
        if (target < cny || target >= next) {
            continue;
        }

        const lunar_year_t *y = &lunar_table[i];
        long off = target - cny;
        int mi = 0;

        /* 月份顺序：正月、二月……；遇到闰月和当年闰月号一致时，紧跟着插一个月 */
        for (int m = 1; m <= 12; m++) {
            for (int pass = 0; pass < 2; pass++) {
                const bool is_leap = (pass == 1);
                if (is_leap && y->leap != m) {
                    continue;
                }
                const int len = y->lens[mi];
                if (len == 0) {
                    return false; /* 表里数据不完整，宁可不算 */
                }
                if (off < len) {
                    out->year = y->year;
                    out->month = m;
                    out->day = (int)off + 1;
                    out->leap = is_leap;
                    return true;
                }
                off -= len;
                mi++;
            }
        }
        return false;
    }
    return false;
}

void lunar_month_name(const lunar_date_t *d, char *buf, size_t n)
{
    static const char *names[] = {"正月", "二月", "三月", "四月", "五月", "六月",
                                  "七月", "八月", "九月", "十月", "冬月", "腊月"};
    int m = d->month;
    if (m < 1 || m > 12) {
        snprintf(buf, n, "?月");
        return;
    }
    /* 闰月在前面加"闰"，一共 4 个汉字 = 12 字节 + 结尾 */
    snprintf(buf, n, "%s%s", d->leap ? "闰" : "", names[m - 1]);
}

void lunar_day_name(const lunar_date_t *d, char *buf, size_t n)
{
    static const char *tens[] = {"初", "十", "廿", "三"};
    static const char *digits[] = {"一", "二", "三", "四", "五", "六", "七", "八", "九", "十"};
    int day = d->day;
    if (day < 1 || day > 30) {
        snprintf(buf, n, "?");
        return;
    }
    if (day == 10) {
        snprintf(buf, n, "初十");
    } else if (day == 20) {
        snprintf(buf, n, "二十");
    } else if (day == 30) {
        snprintf(buf, n, "三十");
    } else {
        /* 1-9 初一…初九；11-19 十一…十九；21-29 廿一…廿九 */
        int t = (day - 1) / 10;
        int r = (day - 1) % 10;
        snprintf(buf, n, "%s%s", tens[t], digits[r]);
    }
}

const char *lunar_gz_name(const lunar_date_t *d)
{
    static const char *gan[] = {"甲", "乙", "丙", "丁", "戊", "己", "庚", "辛", "壬", "癸"};
    static const char *zhi[] = {"子", "丑", "寅", "卯", "辰", "巳", "午", "未", "申", "酉",
                                "戌", "亥"};
    static char buf[8];
    /* 公元 4 年是甲子年，所以减 4 取余。2026 → 丙午，和万年历对得上 */
    int idx = (d->year - 4) % 60;
    if (idx < 0) {
        idx += 60;
    }
    snprintf(buf, sizeof(buf), "%s%s", gan[idx % 10], zhi[idx % 12]);
    return buf;
}

const char *lunar_zodiac_name(const lunar_date_t *d)
{
    static const char *names[] = {"鼠", "牛", "虎", "兔", "龙", "蛇",
                                  "马", "羊", "猴", "鸡", "狗", "猪"};
    int idx = (d->year - 4) % 12;
    if (idx < 0) {
        idx += 12;
    }
    return names[idx];
}
