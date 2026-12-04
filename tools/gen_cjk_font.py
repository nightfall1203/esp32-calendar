"""生成 16x16 汉字点阵字库（只包含页面用到的字）

为什么不用完整字库：一个 16x16 汉字 32 字节，常用 3500 字就是 112KB，
app 分区只剩 300KB 余量，放不下也没必要。这里按需取字，一个字的字模
32 字节，二十几个字不到 1KB。

用法：python tools/gen_cjk_font.py          生成 main/ui/font_cjk16.h
      python tools/gen_cjk_font.py --show   同时在终端打印字形自查
"""

import os
import sys

from PIL import Image, ImageDraw, ImageFont

# 页面实际会显示的字。加字直接往这里塞，重新跑脚本即可。
# 顺序无所谓，脚本会按码位排序，固件侧用二分查找。
CHARSET = ("重庆晴多云阴雾毛小中大阵雷雨雪更新度无数据时间上次检查网络"
           # 农历页：标题、月份、日子、干支、生肖
           "农历年月闰正冬腊初廿十"
           "一二三四五六七八九"
           "甲乙丙丁戊己庚辛壬癸"
           "子丑寅卯辰巳午未申酉戌亥"
           "鼠牛虎兔龙蛇马羊猴鸡狗猪"
           # 番茄钟页：标题、阶段、按钮、时长单位
           "番茄钟专注休息开始暂停分")

# Windows 自带字体。16px 下笔画只有 1~2 像素，细体（黑体/等线）二值化后
# 只剩"骨架子"，屏上看很虚；雅黑粗体笔画稳在 2px，实测最清楚。
FONT_CANDIDATES = [
    r"C:\Windows\Fonts\msyhbd.ttc",   # 微软雅黑 粗
    r"C:\Windows\Fonts\Dengb.ttf",    # 等线 粗
    r"C:\Windows\Fonts\simhei.ttf",   # 黑体
    r"C:\Windows\Fonts\msyh.ttc",     # 微软雅黑 常规
]

SIZE = 16
THRESHOLD = 100  # 灰度低于它算亮点；黑体在小字号下笔画偏细，阈值别调太高


def load_font():
    for path in FONT_CANDIDATES:
        if os.path.exists(path):
            return ImageFont.truetype(path, SIZE), path
    raise SystemExit("找不到中文字体，检查 C:\\Windows\\Fonts")


def render(ch, font):
    """把一个字渲染成 16x16 的 0/1 矩阵"""
    img = Image.new("L", (SIZE, SIZE), 255)
    d = ImageDraw.Draw(img)
    # anchor="mm" 让字形居中；汉字实际墨迹不一定填满 16px，居中看着最稳
    d.text((SIZE / 2, SIZE / 2), ch, font=font, fill=0, anchor="mm")
    px = img.load()
    rows = []
    for y in range(SIZE):
        row = 0
        for x in range(SIZE):
            if px[x, y] < THRESHOLD:
                row |= 1 << (15 - x)
        rows.append(row)
    return rows


def to_bytes(rows):
    """每行 16 位拆成两个字节，高位在左，和 SSD1306 的页格式无关、纯逐行位图"""
    out = []
    for r in rows:
        out.append((r >> 8) & 0xFF)
        out.append(r & 0xFF)
    return out


def show(ch, rows):
    print("  " + ch + "  " + " ".join("%04X" % r for r in rows[:4]) + " ...")
    for r in rows:
        print("   " + "".join("##" if (r >> (15 - x)) & 1 else ".." for x in range(16)))


def main():
    font, path = load_font()
    chars = sorted(set(CHARSET), key=ord)
    print("字体文件：%s" % path)
    print("字符数：%d，字模 %d 字节/字，共 %d 字节" % (len(chars), SIZE * 2, len(chars) * SIZE * 2))

    glyphs = []
    for ch in chars:
        rows = render(ch, font)
        glyphs.append((ch, to_bytes(rows), rows))

    if "--show" in sys.argv:
        for ch, _, rows in glyphs:
            show(ch, rows)

    lines = []
    lines.append("/* 自动生成，勿手改：python tools/gen_cjk_font.py */")
    lines.append("#pragma once")
    lines.append("")
    lines.append("#include <stdint.h>")
    lines.append("")
    lines.append("#define CJK16_W 16")
    lines.append("#define CJK16_H 16")
    lines.append("#define CJK16_BYTES 32")
    lines.append("")
    lines.append("typedef struct {")
    lines.append("    char u[4];      /* UTF-8，最长 3 字节 + 结尾 0 */")
    lines.append("    uint8_t bmp[CJK16_BYTES];")
    lines.append("} cjk16_glyph_t;")
    lines.append("")
    lines.append("static const cjk16_glyph_t cjk16_table[] = {")
    for ch, b, _ in glyphs:
        hexs = "".join("\\x%02X" % v for v in ch.encode("utf-8"))
        body = ",".join("0x%02X" % v for v in b)
        lines.append('    {"%s", {%s}},' % (hexs, body))
    lines.append("};")
    lines.append("")
    lines.append("#define CJK16_COUNT (sizeof(cjk16_table) / sizeof(cjk16_table[0]))")
    lines.append("")
    lines.append("/* 按 UTF-8 三字节查字形。表是按码位排好序的，二分查找。")
    lines.append(" * 查不到返回 NULL，调用方直接跳过该字（不会花屏、不会越界）。 */")
    lines.append("static inline const cjk16_glyph_t *cjk16_find(const char *u3)")
    lines.append("{")
    lines.append("    int lo = 0, hi = (int)CJK16_COUNT - 1;")
    lines.append("    while (lo <= hi) {")
    lines.append("        int mid = (lo + hi) / 2;")
    lines.append("        int cmp = __builtin_strcmp(cjk16_table[mid].u, u3);")
    lines.append("        if (cmp == 0) {")
    lines.append("            return &cjk16_table[mid];")
    lines.append("        }")
    lines.append("        if (cmp < 0) {")
    lines.append("            lo = mid + 1;")
    lines.append("        } else {")
    lines.append("            hi = mid - 1;")
    lines.append("        }")
    lines.append("    }")
    lines.append("    return 0;")
    lines.append("}")
    lines.append("")

    out = "main/ui/font_cjk16.h"
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    print("已生成：%s" % out)


if __name__ == "__main__":
    main()
