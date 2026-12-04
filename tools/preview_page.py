"""在电脑上预演 SSD1306 页面排版，不烧板子就能看布局对不对。

直接解析 main/ui/font5x7.h 和 weather_icons.h 里的真实数组，
按 ssd1306.c 的坐标规则拼成 128x64 的字符图打印出来。
用法：python tools/preview_page.py [天气代码]
"""
import re
import sys

ROOT = "main/ui"


def load_font():
    text = open(ROOT + "/font5x7.h", encoding="utf-8").read()
    charset = re.search(r'#define FONT5X7_CHARSET "([^"]*)"', text).group(1)
    rows = re.findall(r"\{ (0x[0-9A-Fa-f]{2}(?:, 0x[0-9A-Fa-f]{2}){4}) \}", text)
    glyphs = []
    for r in rows:
        glyphs.append([int(v, 16) for v in r.split(", ")])
    return {c: g for c, g in zip(charset, glyphs)}


def load_icons():
    text = open(ROOT + "/weather_icons.h", encoding="utf-8").read()
    out = {}
    for m in re.finditer(r"static const uint8_t icon_(\w+)\[[^\]]+\] = \{(.*?)\};", text, re.S):
        vals = [int(v, 16) for v in re.findall(r"0x([0-9A-Fa-f]{2})", m.group(2))]
        out[m.group(1)] = vals
    return out


class Canvas:
    def __init__(self):
        self.px = [[0] * 128 for _ in range(64)]

    def pixel(self, x, y):
        if 0 <= x < 128 and 0 <= y < 64:
            self.px[y][x] = 1

    def text(self, x, y, s, scale, font):
        for ch in s.upper():
            g = font.get(ch)
            if g is None:
                x += 6 * scale
                continue
            for col in range(5):
                for row in range(7):
                    if g[col] >> row & 1:
                        for dy in range(scale):
                            for dx in range(scale):
                                self.pixel(x + col * scale + dx, y + row * scale + dy)
            x += 6 * scale

    def bitmap(self, x, y, bmp, w, h, scale):
        stride = (w + 7) // 8
        for row in range(h):
            for col in range(w):
                if bmp[row * stride + col // 8] >> (7 - col % 8) & 1:
                    for dy in range(scale):
                        for dx in range(scale):
                            self.pixel(x + col * scale + dx, y + row * scale + dy)

    def show(self):
        return "\n".join("".join("█" if v else "·" for v in row) for row in self.px)


ICON_OF = [
    (0, 0, "sunny"), (1, 2, "partly"), (3, 3, "cloudy"), (45, 45, "fog"), (48, 48, "fog"),
    (51, 57, "drizzle"), (61, 67, "rain"), (71, 77, "snow"), (80, 82, "shower"),
    (85, 86, "snow"), (95, 99, "storm"),
]


def pick(code):
    for lo, hi, name in ICON_OF:
        if lo <= code <= hi:
            return name
    return "cloudy"


def pick_text(code):
    """和 net/weather.c 的 code_to_text() 保持一致，免得预览图和文字对不上"""
    if code == 0:
        return "SUNNY"
    if code <= 2:
        return "PARTLY"
    if code == 3:
        return "CLOUDY"
    if code in (45, 48):
        return "FOG"
    if 51 <= code <= 57:
        return "DRIZZLE"
    if 61 <= code <= 67:
        return "RAIN"
    if 71 <= code <= 77 or 85 <= code <= 86:
        return "SNOW"
    if 80 <= code <= 82:
        return "SHOWER"
    if code >= 95:
        return "STORM"
    return "N/A"


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    png = "--png" in sys.argv
    code = int(args[0]) if args else 0
    font = load_font()
    icons = load_icons()

    c = Canvas()
    city, temp, tmin, tmax, text, upd = "CHONGQING", 15, 12, 18, pick_text(code), "22:31"

    c.text(0, 0, city, 1, font)
    c.bitmap(4, 10, icons[pick(code)], 24, 24, 2)
    c.text(58, 10, "%dC" % temp, 3, font)
    c.text(58, 34, "%d-%dC" % (tmin, tmax), 1, font)
    c.text(58, 44, text, 1, font)
    c.text(58, 54, "UPD " + upd, 1, font)

    if png:
        from PIL import Image
        SCALE = 6  # 放大后看得清像素块
        img = Image.new("RGB", (128 * SCALE, 64 * SCALE), (0, 0, 0))
        px = img.load()
        for y in range(64):
            for x in range(128):
                if c.px[y][x]:
                    for dy in range(SCALE):
                        for dx in range(SCALE):
                            px[x * SCALE + dx, y * SCALE + dy] = (140, 220, 255)
        out = "build/weather_page_preview_%d.png" % code
        img.save(out)
        print("已生成预览图：" + out)
        return

    print("天气代码 %d → 图标 %s" % (code, pick(code)))
    print(c.show())


if __name__ == "__main__":
    main()
