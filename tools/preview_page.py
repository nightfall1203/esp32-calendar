"""在电脑上预演 SSD1306 页面排版，不烧板子就能看布局对不对。

直接解析 main/ui/ 下的真实数组：
  font5x7.h      ASCII 5x7 字库
  font_cjk16.h   16x16 汉字字库
  weather_icons.h 天气图标
按 ssd1306.c / ui_display.c 的坐标规则拼成 128x64 图，坐标必须和固件里保持一致，
所以这个工具的价值就在于：改布局先在电脑上看，不占用烧录周期。

用法：python tools/preview_page.py [天气代码]        打印字符图
      python tools/preview_page.py [天气代码] --png  输出 PNG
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


def load_cjk():
    text = open(ROOT + "/font_cjk16.h", encoding="utf-8").read()
    out = {}
    for m in re.finditer(r'\{"((?:\\x[0-9A-Fa-f]{2})+)"\s*,\s*\{([^}]*)\}\}', text):
        raw = bytes(int(h, 16) for h in re.findall(r"\\x([0-9A-Fa-f]{2})", m.group(1)))
        bmp = [int(v, 16) for v in re.findall(r"0x([0-9A-Fa-f]{2})", m.group(2))]
        if len(bmp) == 32:
            out[raw.decode("utf-8")] = bmp
    return out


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
        """ASCII，每字符 6*scale 宽（5 列字形 + 1 列缝）"""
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

    def cjk(self, x, y, s, scale, cjkfont):
        """汉字 16x16，每字 16*scale 宽；字库里没有的字占位但不画"""
        for ch in s:
            g = cjkfont.get(ch)
            if g is not None:
                self.bitmap(x, y, g, 16, 16, scale)
            x += 16 * scale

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
    """和 ui_display.c 的 text_cn_for_code() 保持一致，免得预览图和固件对不上"""
    if code == 0:
        return "晴"
    if code <= 2:
        return "多云"
    if code == 3:
        return "阴"
    if code in (45, 48):
        return "雾"
    if 51 <= code <= 57:
        return "毛毛雨"
    if 61 <= code <= 67:
        return "雨"
    if 71 <= code <= 77:
        return "雪"
    if 80 <= code <= 82:
        return "阵雨"
    if 85 <= code <= 86:
        return "雪"
    if code >= 95:
        return "雷雨"
    return "多云"


def draw_lunar(c, cjkfont):
    """农历页。坐标必须和 ui_display.c 的 draw_lunar_page() 一致"""
    c.cjk(0, 0, "农历", 1, cjkfont)
    c.cjk(128 - 32, 0, "马年", 1, cjkfont)
    md = "十月廿六"
    c.cjk((128 - 16 * len(md)) // 2, 22, md, 1, cjkfont)
    gz = "丙午年"
    c.cjk((128 - 16 * len(gz)) // 2, 44, gz, 1, cjkfont)


def draw_pomodoro(c, font, cjkfont, sec, running, is_break=False, focus_min=25):
    """番茄钟页。坐标必须和 ui_display.c 的 draw_pomodoro() 一致"""
    c.cjk(0, 0, "番茄钟", 1, cjkfont)
    phase = "休息" if is_break else "专注"
    c.cjk(128 - 16 * len(phase), 0, phase, 1, cjkfont)

    clock = "%02d:%02d" % (sec // 60, sec % 60)
    c.text((128 - 6 * 3 * len(clock)) // 2, 18, clock, 3, font)

    c.text(0, 50, "K4", 1, font)
    c.cjk(15, 46, "暂停" if running else "开始", 1, cjkfont)

    if not running:
        num = "%d" % focus_min
        c.text(128 - 16 - 6 * len(num) - 1, 50, num, 1, font)
        c.cjk(128 - 16, 46, "分", 1, cjkfont)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    png = "--png" in sys.argv
    no_data = "--nodata" in sys.argv
    lunar = "--lunar" in sys.argv
    pomo = "--pomodoro" in sys.argv
    pomo_run = "--pomodoro-run" in sys.argv
    code = int(args[0]) if args else 0
    font = load_font()
    cjkfont = load_cjk()
    icons = load_icons()

    c = Canvas()

    if pomo or pomo_run:
        draw_pomodoro(c, font, cjkfont, 25 * 60 if pomo else 8 * 60 + 15, pomo_run)
    elif lunar:
        draw_lunar(c, cjkfont)
    elif no_data:
        for text, y in (("无数据", 14), ("检查网络", 36)):
            c.cjk((128 - 16 * len(text)) // 2, y, text, 1, cjkfont)
    else:
        city, temp, tmin, tmax, upd = "重庆", 16, 12, 18, "22:31"
        text = pick_text(code)
        # 下面这些坐标必须和 ui_display.c 的 draw_weather_page() 一致
        c.cjk(0, 0, city, 1, cjkfont)
        c.cjk(128 - 16 * len(text), 0, text, 1, cjkfont)
        c.bitmap(0, 16, icons[pick(code)], 32, 32, 1)
        c.text(40, 16, "%d" % temp, 3, font)
        c.cjk(78, 19, "度", 1, cjkfont)
        c.text(40, 38, "%d-%d" % (tmin, tmax), 1, font)
        c.cjk(0, 46, "更新", 1, cjkfont)
        c.text(36, 50, upd, 1, font)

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
        if lunar:
            out = "build/lunar_page_preview.png"
        elif pomo or pomo_run:
            out = "build/pomodoro_page_preview_%s.png" % ("run" if pomo_run else "idle")
        else:
            tag = "nodata" if no_data else str(code)
            out = "build/weather_page_preview_%s.png" % tag
        img.save(out)
        print("已生成预览图：" + out)
        return

    if pomo or pomo_run:
        print("番茄钟页（%s）" % ("计时中" if pomo_run else "未开始"))
    else:
        print("天气代码 %d → 图标 %s / 文字 %s" % (code, pick(code), pick_text(code)))
    print(c.show())


if __name__ == "__main__":
    main()
