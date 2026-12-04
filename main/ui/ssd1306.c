/* SSD1306 OLED 驱动实现（128x64，SPI）*/
#include <string.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "font5x7.h"
#include "font_cjk16.h"
#include "ssd1306.h"

static const char *TAG = "oled";

/* 引脚定义：改板子时只改这里 */
#define PIN_SCK 36
#define PIN_MOSI 35
#define PIN_DC 33
#define PIN_RST 34

#define OLED_W 128
#define OLED_H 64
#define OLED_PAGES (OLED_H / 8)

/* 本地显存：page 在前，列在后，与 SSD1306 的页寻址一致 */
static uint8_t s_fb[OLED_PAGES][OLED_W];
static spi_device_handle_t s_spi;

/* DC=0 发命令，DC=1 发数据 */
static void oled_cmd(const uint8_t *cmds, size_t len)
{
    gpio_set_level(PIN_DC, 0);
    spi_transaction_t t = {
        .length = len * 8,
        .tx_buffer = cmds,
    };
    ESP_ERROR_CHECK(spi_device_polling_transmit(s_spi, &t));
}

static void oled_cmd1(uint8_t c)
{
    oled_cmd(&c, 1);
}

static void oled_data(const uint8_t *data, size_t len)
{
    gpio_set_level(PIN_DC, 1);
    spi_transaction_t t = {
        .length = len * 8,
        .tx_buffer = data,
    };
    ESP_ERROR_CHECK(spi_device_polling_transmit(s_spi, &t));
}

esp_err_t ssd1306_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << PIN_DC) | (1ULL << PIN_RST),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&io));

    /* 硬件复位：RES 低电平保持 20 ms 再拉高 */
    gpio_set_level(PIN_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(20));

    spi_bus_config_t bus = {
        .mosi_io_num = PIN_MOSI,
        .miso_io_num = -1,
        .sclk_io_num = PIN_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = OLED_W * OLED_PAGES + 8,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));

    spi_device_interface_config_t dev = {
        .clock_speed_hz = 8 * 1000 * 1000,
        .mode = 0,
        .spics_io_num = -1, /* 板载 OLED 没有片选脚 */
        .queue_size = 1,
    };
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev, &s_spi));

    /* SSD1306 上电初始化序列（128x64，内部电荷泵） */
    static const uint8_t init_seq[] = {
        0xAE,       /* 关显示 */
        0xD5, 0x80, /* 时钟分频 */
        0xA8, 0x3F, /* 复用率 64 */
        0xD3, 0x00, /* 显示偏移 0 */
        0x40,       /* 起始行 0 */
        0x8D, 0x14, /* 打开电荷泵 */
        0x20, 0x00, /* 水平寻址模式 */
        0xA1,       /* 段重映射：左右不反 */
        0xC8,       /* 行扫描反向：上下不反 */
        0xDA, 0x12, /* COM 引脚配置 */
        0x81, 0xCF, /* 对比度 */
        0xD9, 0xF1, /* 预充电周期 */
        0xDB, 0x40, /* VCOMH */
        0xA4,       /* 显示跟随显存 */
        0xA6,       /* 正常显示（非反色） */
        0x2E,       /* 关闭滚动 */
        0xAF,       /* 开显示 */
    };
    oled_cmd(init_seq, sizeof(init_seq));

    ssd1306_clear();
    ssd1306_flush();
    ESP_LOGI(TAG, "SSD1306 初始化完成（SCK=%d MOSI=%d DC=%d RST=%d）",
             PIN_SCK, PIN_MOSI, PIN_DC, PIN_RST);
    return ESP_OK;
}

void ssd1306_clear(void)
{
    memset(s_fb, 0, sizeof(s_fb));
}

void ssd1306_flush(void)
{
    /* 设定写入窗口：列 0~127，页 0~7，然后连续写 1024 字节 */
    uint8_t window[] = {
        0x21, 0, OLED_W - 1,
        0x22, 0, OLED_PAGES - 1,
    };
    oled_cmd(window, sizeof(window));
    oled_data(&s_fb[0][0], sizeof(s_fb));
}

void ssd1306_draw_pixel(int x, int y, uint8_t on)
{
    if (x < 0 || x >= OLED_W || y < 0 || y >= OLED_H) {
        return;
    }
    uint8_t mask = 1 << (y % 8);
    if (on) {
        s_fb[y / 8][x] |= mask;
    } else {
        s_fb[y / 8][x] &= ~mask;
    }
}

/* 查字库：不认识的字符返回 -1，按空格处理 */
static int glyph_index(char c)
{
    if (c >= 'a' && c <= 'z') {
        c -= 'a' - 'A';
    }
    const char *p = strchr(FONT5X7_CHARSET, c);
    return p ? (int)(p - FONT5X7_CHARSET) : -1;
}

void ssd1306_draw_char(int x, int y, char c, uint8_t scale)
{
    if (scale == 0) {
        scale = 1;
    }
    int idx = glyph_index(c);
    if (idx < 0) {
        return; /* 空格或未收录字符，直接跳过 */
    }
    for (int col = 0; col < 5; col++) {
        uint8_t bits = font5x7[idx][col];
        for (int row = 0; row < 7; row++) {
            if (bits & (1 << row)) {
                /* 放大时同一个点铺成 scale x scale 的方块 */
                for (int dy = 0; dy < scale; dy++) {
                    for (int dx = 0; dx < scale; dx++) {
                        ssd1306_draw_pixel(x + col * scale + dx, y + row * scale + dy, 1);
                    }
                }
            }
        }
    }
}

void ssd1306_draw_text(int x, int y, const char *s, uint8_t scale)
{
    if (scale == 0) {
        scale = 1;
    }
    int cx = x;
    while (*s) {
        ssd1306_draw_char(cx, y, *s, scale);
        cx += 6 * scale; /* 5 列字形 + 1 列间隙 */
        s++;
    }
}

int ssd1306_text_width(const char *s, uint8_t scale)
{
    if (scale == 0) {
        scale = 1;
    }
    int n = strlen(s);
    return n > 0 ? (n * 6 - 1) * scale : 0;
}

void ssd1306_draw_bitmap(int x, int y, const uint8_t *bmp, int w, int h, uint8_t scale)
{
    if (bmp == NULL || scale == 0) {
        return;
    }
    int stride = (w + 7) / 8;
    for (int row = 0; row < h; row++) {
        for (int col = 0; col < w; col++) {
            uint8_t bit = (bmp[row * stride + col / 8] >> (7 - (col % 8))) & 0x01;
            if (!bit) {
                continue; /* 只画亮的像素，暗的不用管，反正先 clear 过 */
            }
            for (int dy = 0; dy < scale; dy++) {
                for (int dx = 0; dx < scale; dx++) {
                    ssd1306_draw_pixel(x + col * scale + dx, y + row * scale + dy, 1);
                }
            }
        }
    }
}

/* 从 UTF-8 串里切出一个字符，写进 out（最多 3 字节 + 0）。
 * 返回消耗的字节数；遇到不认识的起始字节返回 1，保证调用方能往前走，不会死循环。 */
static int utf8_next(const char *s, char out[4])
{
    if (s == NULL || s[0] == '\0') {
        return 0;
    }
    unsigned char c = (unsigned char)s[0];
    int n = 1;
    if (c >= 0xF0) {
        n = 4; /* 汉字用不到，但别把 4 字节字符当普通字节吞掉 */
    } else if ((c & 0xE0) == 0xC0) {
        n = 2;
    } else if ((c & 0xF0) == 0xE0) {
        n = 3;
    }
    int avail = (int)strlen(s);
    if (n > avail) {
        n = avail; /* 截断的尾巴，按实际长度处理 */
    }
    for (int i = 0; i < n; i++) {
        out[i] = s[i];
    }
    out[n] = '\0';
    return n;
}

void ssd1306_draw_cjk(int x, int y, const char *s, uint8_t scale)
{
    if (scale == 0) {
        scale = 1;
    }
    int cx = x;
    char g[4];
    int n;
    while ((n = utf8_next(s, g)) > 0) {
        s += n;
        /* 只有 3 字节的才算汉字，查表；查不到就不画，但位置照占 */
        const cjk16_glyph_t *gl = (n == 3) ? cjk16_find(g) : NULL;
        if (gl != NULL) {
            ssd1306_draw_bitmap(cx, y, gl->bmp, CJK16_W, CJK16_H, scale);
        }
        cx += CJK16_W * scale;
    }
}

int ssd1306_cjk_width(const char *s, uint8_t scale)
{
    if (scale == 0) {
        scale = 1;
    }
    int cnt = 0;
    char g[4];
    int n;
    while ((n = utf8_next(s, g)) > 0) {
        s += n;
        cnt++;
    }
    return cnt * CJK16_W * scale;
}

void ssd1306_draw_mixed(int x, int y, const char *s, uint8_t scale)
{
    if (scale == 0) {
        scale = 1;
    }
    int cx = x;
    char g[4];
    int n;
    while ((n = utf8_next(s, g)) > 0) {
        s += n;
        if (n == 1) {
            /* 5x7 只有 7 像素高，放进 16 像素的行里要往下挪 4 像素，
             * 否则数字和汉字会一个浮在上面、一个贴在上面 */
            ssd1306_draw_char(cx, y + 4 * scale, g[0], scale);
            cx += 6 * scale;
        } else {
            const cjk16_glyph_t *gl = (n == 3) ? cjk16_find(g) : NULL;
            if (gl != NULL) {
                ssd1306_draw_bitmap(cx, y, gl->bmp, CJK16_W, CJK16_H, scale);
            }
            cx += CJK16_W * scale;
        }
    }
}

int ssd1306_mixed_width(const char *s, uint8_t scale)
{
    if (scale == 0) {
        scale = 1;
    }
    int w = 0;
    char g[4];
    int n;
    while ((n = utf8_next(s, g)) > 0) {
        s += n;
        w += (n == 1) ? 6 * scale : CJK16_W * scale;
    }
    return w > 0 ? w - scale : 0; /* 少算最后一列的间隔，和 text_width 对齐 */
}
