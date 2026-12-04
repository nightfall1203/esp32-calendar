"""生成天气图标点阵（24x24 单色），输出 main/ui/weather_icons.h

用 PIL 在 4 倍尺寸上画，再缩小 + 二值化，边缘比手写点阵干净。
生成后脚本会把每个图标打成 ASCII 图打印出来，不开屏幕也能肉眼检查。
"""
import os

from PIL import Image, ImageDraw

SS = 4          # 超采样倍数
SIZE = 24
OUT = os.path.join("main", "ui", "weather_icons.h")


def new_canvas():
    img = Image.new("L", (SIZE * SS, SIZE * SS), 0)
    return img, ImageDraw.Draw(img)


def S(v):
    return int(v * SS)


def sun(d, cx, cy, r, rays=True):
    d.ellipse([S(cx - r), S(cy - r), S(cx + r), S(cy + r)], fill=255)
    if not rays:
        return
    import math
    for i in range(8):
        a = math.pi / 4 * i
        x1, y1 = cx + math.cos(a) * (r + 2), cy + math.sin(a) * (r + 2)
        x2, y2 = cx + math.cos(a) * (r + 4.2), cy + math.sin(a) * (r + 4.2)
        d.line([S(x1), S(y1), S(x2), S(y2)], fill=255, width=S(1.3))


def cloud(d, cx, cy, w=1.0):
    """三个圆 + 一条底边拼成云，避免用弧线（二值化后容易断）"""
    r1, r2, r3 = 4.2 * w, 5.4 * w, 3.6 * w
    d.ellipse([S(cx - 7 * w - r1), S(cy - r1 * 0.6), S(cx - 7 * w + r1), S(cy + r1 * 1.6)], fill=255)
    d.ellipse([S(cx - r2), S(cy - r2), S(cx + r2), S(cy + r2)], fill=255)
    d.ellipse([S(cx + 6 * w - r3), S(cy - r3 * 0.4), S(cx + 6 * w + r3), S(cy + r3 * 1.8)], fill=255)
    d.rectangle([S(cx - 7 * w), S(cy + 0.5), S(cx + 6 * w), S(cy + 3.4)], fill=255)


def drops(d, y0, xs, dy=3.0, length=3.0):
    for x in xs:
        d.line([S(x), S(y0), S(x - 1.0), S(y0 + length)], fill=255, width=S(1.2))


def icon_sunny():
    img, d = new_canvas()
    sun(d, 12, 12, 5.6)
    return img


def icon_partly():
    img, d = new_canvas()
    sun(d, 8.5, 8, 4.0)
    cloud(d, 12, 14, 0.92)
    return img


def icon_cloudy():
    img, d = new_canvas()
    cloud(d, 12, 12, 1.05)
    return img


def icon_fog():
    img, d = new_canvas()
    cloud(d, 12, 8.5, 1.0)
    for i, y in enumerate((15.5, 18.5, 21.0)):
        x0 = 4 + (i % 2) * 1.5
        d.line([S(x0), S(y), S(20 - (i % 2) * 1.5), S(y)], fill=255, width=S(1.3))
    return img


def icon_drizzle():
    img, d = new_canvas()
    cloud(d, 12, 9, 1.0)
    drops(d, 15.5, [8, 12, 16], length=2.2)
    return img


def icon_rain():
    img, d = new_canvas()
    cloud(d, 12, 9, 1.0)
    drops(d, 15.0, [7, 10.5, 14, 17.5], length=4.5)
    return img


def icon_shower():
    img, d = new_canvas()
    sun(d, 7, 7, 3.4)
    cloud(d, 13, 11, 0.9)
    drops(d, 16.5, [9, 13, 17], length=3.6)
    return img


def icon_snow():
    img, d = new_canvas()
    cloud(d, 12, 9, 1.0)
    for x, y in ((8, 16), (12, 19), (16, 16)):
        d.ellipse([S(x - 1), S(y - 1), S(x + 1), S(y + 1)], fill=255)
    return img


def icon_storm():
    img, d = new_canvas()
    cloud(d, 12, 8.5, 1.0)
    d.polygon([S(13.5), S(14), S(10), S(19), S(12), S(19), S(10.5), S(23),
               S(16), S(17), S(13.5), S(17)], fill=255)
    return img


ICONS = {
    "sunny": (icon_sunny, "晴"),
    "partly": (icon_partly, "多云间晴"),
    "cloudy": (icon_cloudy, "阴/多云"),
    "fog": (icon_fog, "雾"),
    "drizzle": (icon_drizzle, "毛毛雨"),
    "rain": (icon_rain, "雨"),
    "shower": (icon_shower, "阵雨"),
    "snow": (icon_snow, "雪"),
    "storm": (icon_storm, "雷雨"),
}


def to_bitmap(img):
    small = img.resize((SIZE, SIZE), Image.LANCZOS)
    px = small.load()
    rows = []
    for y in range(SIZE):
        row = bytearray(SIZE // 8)
        for x in range(SIZE):
            if px[x, y] >= 110:
                row[x // 8] |= 1 << (7 - (x % 8))
        rows.append(bytes(row))
    return b"".join(rows)


def ascii_art(bmp):
    lines = []
    for y in range(SIZE):
        line = ""
        for x in range(SIZE):
            bit = bmp[y * 3 + x // 8] >> (7 - (x % 8)) & 1
            line += "##" if bit else "  "
        lines.append(line)
    return "\n".join(lines)


def main():
    out = [
        "/* 自动生成，请勿手改。生成脚本：tools/gen_icons.py",
        " * 24x24 单色位图，每行 3 字节，高位在左。 */",
        "#pragma once",
        "#include <stdint.h>",
        "",
        "#define WEATHER_ICON_W 24",
        "#define WEATHER_ICON_H 24",
        "",
    ]
    for name, (fn, desc) in ICONS.items():
        bmp = to_bitmap(fn())
        out.append("/* %s */" % desc)
        out.append("static const uint8_t icon_%s[WEATHER_ICON_H * 3] = {" % name)
        for y in range(SIZE):
            b = bmp[y * 3:y * 3 + 3]
            out.append("    " + ", ".join("0x%02X" % v for v in b) + ",")
        out.append("};")
        out.append("")
        print("==== %s (%s) ====" % (name, desc))
        print(ascii_art(bmp))

    with open(OUT, "w", encoding="utf-8") as f:
        f.write("\n".join(out))
    total = len(ICONS) * SIZE * 3
    print("已生成 %s：%d 个图标，共 %d 字节" % (OUT, len(ICONS), total))


if __name__ == "__main__":
    main()
