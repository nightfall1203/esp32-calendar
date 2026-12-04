"""逐日校验：把 main/common/lunar.c 的算法用 Python 重写一遍，
和 lunardate 对 2024-2040 每一天比一遍。

为什么值得写这个：农历换算错一天，屏幕上就是错的日期，而且不会报错、
不会崩溃，只会在答辩那天被老师当场指出来。肉眼看代码是查不出这种错的。
"""
import re
from datetime import date, timedelta

from lunardate import LunarDate

SRC = open("main/common/lunar_table.h", encoding="utf-8").read()
ROWS = []
for m in re.finditer(r"\{\s*(\d+),\s*(\d+),\s*(\d+),\s*(\d+),\s*\{([^}]*)\}\}", SRC):
    lens = [int(v) for v in m.group(5).split(",")]
    ROWS.append((int(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4)), lens))


def days_from_civil(y, m, d):
    """和 lunar.c 里一模一样的算法"""
    y -= 1 if m <= 2 else 0
    era = (y if y >= 0 else y - 399) // 400
    yoe = y - era * 400
    doy = (153 * (m + (-3 if m > 2 else 9)) + 2) // 5 + d - 1
    doe = yoe * 365 + yoe // 4 - yoe // 100 + doy
    return era * 146097 + doe - 719468


def cny_days(row):
    return days_from_civil(row[0], row[1], row[2])


def convert(y, m, d):
    target = days_from_civil(y, m, d)
    for i, row in enumerate(ROWS):
        cny = cny_days(row)
        nxt = cny_days(ROWS[i + 1]) if i + 1 < len(ROWS) else cny + 400
        if not (cny <= target < nxt):
            continue
        leap_month = row[3]
        lens = row[4]
        off = target - cny
        mi = 0
        for mm in range(1, 13):
            for pass_ in (0, 1):
                is_leap = pass_ == 1
                if is_leap and leap_month != mm:
                    continue
                ln = lens[mi]
                if ln == 0:
                    return None
                if off < ln:
                    return (row[0], mm, off + 1, is_leap)
                off -= ln
                mi += 1
        return None
    return None


def main():
    start = date(2024, 2, 10)          # 表里第一个春节
    end = date(2040, 12, 31)
    bad = 0
    n = 0
    day = start
    while day <= end:
        got = convert(day.year, day.month, day.day)
        exp_l = LunarDate.from_solar_date(day.year, day.month, day.day)
        exp = (exp_l.year, exp_l.month, exp_l.day, bool(exp_l.is_leap_month))
        n += 1
        if got != exp:
            bad += 1
            if bad <= 10:
                print("不一致 %s：算法 %s / 库里 %s" % (day, got, exp))
        day += timedelta(days=1)

    print("共校验 %d 天，不一致 %d 天" % (n, bad))
    if bad == 0:
        print("全部一致")


if __name__ == "__main__":
    main()
