"""生成天气图标点阵（32x32 单色），输出 main/ui/weather_icons.h

用 PIL 在 4 倍尺寸上画，再缩小 + 二值化，边缘比手写点阵干净。
生成后脚本会把每个图标打成 ASCII 图打印出来，不开屏幕也能肉眼检查。

为什么是 32x32：之前是 24x24，屏上要放大 2 倍才够看，2 倍就是把每个像素
复制成 2x2，边缘全是方块，云看起来像一坨墨迹。直接生成 32x32 按 1:1 画，
像素利用率更高也更干净；代价是每个图标 128 字节，9 个共 1.1KB。
"""
import os

from PIL import Image, ImageChops, ImageDraw, ImageFilter

SS = 4                # 超采样倍数
SIZE = 32
BASE = 24.0           # 绘图坐标是按 24 格设计的，统一按 SIZE 缩放
SCALE = SIZE / BASE
OUT = os.path.join("main", "ui", "weather_icons.h")
STRIDE = SIZE // 8

# 云用实心还是空心描边。两种都试过：
#   实心 —— 32x32 下云的三瓣轮廓能看出来，像常见天气图标
#   空心 —— 三瓣并成一个大外框，缩到屏幕尺寸只剩一个椭圆环，反而不像云
OUTLINE_CLOUD = False


def new_canvas():
    """返回 (成图层, 成图绘制器, 掩膜层, 掩膜绘制器)

    OUTLINE_CLOUD 为真时云画到独立掩膜上，画完腐蚀相减取轮廓再叠回去；
    为假时掩膜层就是成图层本身，云直接实心画上去，省一次合成。"""
    img = Image.new("L", (SIZE * SS, SIZE * SS), 0)
    cmask = Image.new("L", (SIZE * SS, SIZE * SS), 0) if OUTLINE_CLOUD else img
    return img, ImageDraw.Draw(img), cmask, ImageDraw.Draw(cmask)


def S(v):
    return int(v * SS * SCALE)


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


def outline(mask, width=1):
    """实心掩膜 → 空心轮廓。腐蚀 width 像素后相减，剩下的就是边线

    用 PIL 的 MinFilter 做腐蚀，不依赖 numpy（venv 里没装，也不想为一个
    离线小工具多装一个包）。"""
    er = mask
    for _ in range(width):
        er = er.filter(ImageFilter.MinFilter(3))
    return ImageChops.subtract(mask, er)


def compose(img, cmask, ring_width=3):
    """实心模式下什么也不做；描边模式下把云的轮廓叠回成图。

    ring_width 是"超采样分辨率"下的边线宽度，不是最终像素宽。
    这里是 4 倍超采样，3 像素缩到 1/4 还剩 0.75px，正好是屏幕上一条实线；
    用 1 的话缩完只剩 0.25px，二值化时直接消失（踩过，云整个不见了）。"""
    if not OUTLINE_CLOUD:
        return img
    return ImageChops.lighter(img, outline(cmask, ring_width))


def drops(d, y0, xs, dy=3.0, length=3.0):
    for x in xs:
        d.line([S(x), S(y0), S(x - 1.0), S(y0 + length)], fill=255, width=S(1.2))


def icon_sunny():
    img, d, _, _ = new_canvas()
    sun(d, 12, 12, 5.6)
    return img


def icon_partly():
    img, d, cm, cd = new_canvas()
    sun(d, 8.5, 7.5, 3.8)
    cloud(cd, 12, 14.5, 1.0)
    return compose(img, cm)


def icon_cloudy():
    img, d, cm, cd = new_canvas()
    cloud(cd, 12, 13, 1.05)
    return compose(img, cm)


def icon_fog():
    img, d, cm, cd = new_canvas()
    cloud(cd, 12, 8.0, 1.0)
    for i, y in enumerate((15.5, 18.5, 21.0)):
        x0 = 4 + (i % 2) * 1.5
        d.line([S(x0), S(y), S(20 - (i % 2) * 1.5), S(y)], fill=255, width=S(1.3))
    return compose(img, cm)


def icon_drizzle():
    img, d, cm, cd = new_canvas()
    cloud(cd, 12, 8.5, 1.0)
    drops(d, 15.5, [8, 12, 16], length=2.2)
    return compose(img, cm)


def icon_rain():
    img, d, cm, cd = new_canvas()
    cloud(cd, 12, 8.5, 1.0)
    drops(d, 15.0, [7, 10.5, 14, 17.5], length=4.5)
    return compose(img, cm)


def icon_shower():
    img, d, cm, cd = new_canvas()
    sun(d, 7, 6.5, 3.2)
    cloud(cd, 13.5, 11.5, 0.9)
    drops(d, 16.5, [9.5, 13, 16.5], length=3.6)
    return compose(img, cm)


def icon_snow():
    img, d, cm, cd = new_canvas()
    cloud(cd, 12, 8.5, 1.0)
    for x, y in ((8, 16), (12, 19.5), (16, 16)):
        d.ellipse([S(x - 1), S(y - 1), S(x + 1), S(y + 1)], fill=255)
    return compose(img, cm)


def icon_storm():
    img, d, cm, cd = new_canvas()
    cloud(cd, 12, 8.0, 1.0)
    d.polygon([S(13.5), S(14), S(10), S(19), S(12), S(19), S(10.5), S(23),
               S(16), S(17), S(13.5), S(17)], fill=255)
    return compose(img, cm)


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
        row = bytearray(STRIDE)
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
            bit = bmp[y * STRIDE + x // 8] >> (7 - (x % 8)) & 1
            line += "##" if bit else "  "
        lines.append(line)
    return "\n".join(lines)


def main():
    out = [
        "/* 自动生成，请勿手改。生成脚本：tools/gen_icons.py",
        " * %dx%d 单色位图，每行 %d 字节，高位在左。 */" % (SIZE, SIZE, STRIDE),
        "#pragma once",
        "#include <stdint.h>",
        "",
        "#define WEATHER_ICON_W %d" % SIZE,
        "#define WEATHER_ICON_H %d" % SIZE,
        "",
    ]
    for name, (fn, desc) in ICONS.items():
        bmp = to_bitmap(fn())
        out.append("/* %s */" % desc)
        out.append("static const uint8_t icon_%s[WEATHER_ICON_H * %d] = {" % (name, STRIDE))
        for y in range(SIZE):
            b = bmp[y * STRIDE:y * STRIDE + STRIDE]
            out.append("    " + ", ".join("0x%02X" % v for v in b) + ",")
        out.append("};")
        out.append("")
        print("==== %s (%s) ====" % (name, desc))
        print(ascii_art(bmp))

    with open(OUT, "w", encoding="utf-8") as f:
        f.write("\n".join(out))
    total = len(ICONS) * SIZE * STRIDE
    print("已生成 %s：%d 个图标，共 %d 字节" % (OUT, len(ICONS), total))


if __name__ == "__main__":
    main()
