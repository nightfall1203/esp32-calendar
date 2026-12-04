"""生成农历数据表 -> main/common/lunar_table.h

为什么要在电脑上生成而不是在固件里查万年历算法：
农历不是纯算术能推出来的，它依赖天文观测（合朔时刻、节气）后由国家发布。
所以固件里只能存一张表。这张表用 lunardate 这个库算出来，脚本里做校验，
避免手抄一串十六进制魔数抄错一位、日期整体偏一天。

表的生成方式很土但很稳：从这一年的正月初一逐天走到下一年的正月初一，
每天问一次"这天是农历几月初几"，月份一变就记一个月长。这样不依赖库的
内部结构，库里换了实现也不会算出错数。

用法：python tools/gen_lunar_table.py          默认 2024-2040
      python tools/gen_lunar_table.py 2025 2035
"""
import sys
from datetime import timedelta

from lunardate import LunarDate

START, END = 2024, 2040


def year_info(y):
    """逐日扫描出农历 y 年的：春节公历日、闰月、各月天数"""
    cny = LunarDate(y, 1, 1, 0).to_solar_date()
    nxt = LunarDate(y + 1, 1, 1, 0).to_solar_date()

    months = []   # [(月份, 是否闰月, 天数)]
    cur_key = None
    day = cny
    while day < nxt:
        ld = LunarDate.from_solar_date(day.year, day.month, day.day)
        key = (ld.month, 1 if ld.is_leap_month else 0)
        if key != cur_key:
            months.append([key[0], key[1], 0])
            cur_key = key
        months[-1][2] += 1
        day += timedelta(days=1)

    leap = next((m for m, is_leap, _ in months if is_leap), 0)
    return cny.month, cny.day, leap, [cnt for _, _, cnt in months]


def main():
    start = int(sys.argv[1]) if len(sys.argv) > 1 else START
    end = int(sys.argv[2]) if len(sys.argv) > 2 else END

    rows = []
    for y in range(start, end + 1):
        mon, day, leap, lens = year_info(y)
        span = (LunarDate(y + 1, 1, 1, 0).to_solar_date() - LunarDate(y, 1, 1, 0).to_solar_date()).days
        assert sum(lens) == span, "农历 %d 年天数不对：%d vs %d" % (y, sum(lens), span)
        assert all(v in (29, 30) for v in lens), "农历 %d 年有异常月长：%s" % (y, lens)
        assert len(lens) in (12, 13), "农历 %d 年月数异常：%d" % (y, len(lens))
        assert (leap > 0) == (len(lens) == 13), "农历 %d 年闰月标记和月数对不上" % y
        rows.append((y, mon, day, leap, lens))

    out = []
    out.append("/* 自动生成，请勿手改。生成脚本：tools/gen_lunar_table.py")
    out.append(" * 数据来源：lunardate 库（对应国家发布的农历历法数据）。")
    out.append(" * 覆盖 %d-%d 年，每年 18 字节。 */" % (start, end))
    out.append("#pragma once")
    out.append("")
    out.append("#include <stdint.h>")
    out.append("")
    out.append("typedef struct {")
    out.append("    uint16_t year;      /* 农历年份 */")
    out.append("    uint8_t  cny_mon;   /* 春节所在公历月 */")
    out.append("    uint8_t  cny_day;   /* 春节所在公历日 */")
    out.append("    uint8_t  leap;      /* 闰几月，0 表示无闰月 */")
    out.append("    uint8_t  lens[13];  /* 各月天数（含闰月），正月在前，末尾补 0 */")
    out.append("} lunar_year_t;")
    out.append("")
    out.append("static const lunar_year_t lunar_table[] = {")
    for y, mon, day, leap, lens in rows:
        padded = lens + [0] * (13 - len(lens))
        out.append("    {%4d, %2d, %2d, %2d, {%s}}," % (
            y, mon, day, leap, ", ".join("%2d" % v for v in padded)))
    out.append("};")
    out.append("")
    out.append("#define LUNAR_TABLE_N (sizeof(lunar_table) / sizeof(lunar_table[0]))")
    out.append("")

    path = "main/common/lunar_table.h"
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out))
    print("已生成 %s：%d 年，%d 字节" % (path, len(rows), len(rows) * 18))

    for y, mon, day, leap, lens in rows:
        if leap:
            print("  %d 年：春节 %d-%d，闰%d月，%d 个月" % (y, mon, day, leap, len(lens)))


if __name__ == "__main__":
    main()
