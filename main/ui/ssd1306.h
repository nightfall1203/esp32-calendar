/* SSD1306 OLED 驱动（128x64，4 线 SPI）—— 负责人：组员 B
 *
 * 板上实际接法（来自课程原理图 esp32_audio_v2.2_sch.pdf）：
 *   SCL/SCK -> GPIO36
 *   SDA/MOSI-> GPIO35
 *   DC      -> GPIO33
 *   RES     -> GPIO34
 *   CS      -> 模块没有这个脚，例程里写的 10 是无效值，不用接
 *
 * 显存组织：8 页 x 128 列，每字节一列上的 8 个像素，bit0 在最上面。
 * 这正是 SSD1306 的页寻址格式，刷屏时一次 SPI 传输写完整屏，不用换算。
 */
#pragma once

#include <stdint.h>

#include "esp_err.h"

esp_err_t ssd1306_init(void);

/* 清空本地显存（不刷屏） */
void ssd1306_clear(void);

/* 把本地显存推到屏幕 */
void ssd1306_flush(void);

/* 在本地显存里画点，坐标越界自动忽略 */
void ssd1306_draw_pixel(int x, int y, uint8_t on);

/* 从 (x, y) 开始画一个字符，scale 为放大倍数（1=5x7，3=15x21） */
void ssd1306_draw_char(int x, int y, char c, uint8_t scale);

/* 从 (x, y) 开始画字符串，小写自动转大写，不支持的字符画成空格 */
void ssd1306_draw_text(int x, int y, const char *s, uint8_t scale);

/* 字符串按 scale 放大后的像素宽度，用于居中 */
int ssd1306_text_width(const char *s, uint8_t scale);

/* 画单色位图：每行 (w+7)/8 字节，高位在左，scale 为整数放大倍数 */
void ssd1306_draw_bitmap(int x, int y, const uint8_t *bmp, int w, int h, uint8_t scale);

/* 画中文：UTF-8 字符串，每个字 16x16。字库里没有的字会跳过（占一个字的宽度，
 * 但什么都不画），所以加字必须先改 tools/gen_cjk_font.py 的 CHARSET 重新生成。 */
void ssd1306_draw_cjk(int x, int y, const char *s, uint8_t scale);

/* 中文串按 scale 放大后的像素宽度，用于居中；认不出的字也按 16px 计宽 */
int ssd1306_cjk_width(const char *s, uint8_t scale);

/* 中英混排。ASCII 走 5x7 字库并自动在 16px 行高里垂直居中，
 * 汉字走 16x16 字库。127px 宽的屏上汉字只能排 8 个，别写太长。 */
void ssd1306_draw_mixed(int x, int y, const char *s, uint8_t scale);

/* 混排串的像素宽度，口径和 ssd1306_text_width 一致（去掉最后一列的缝） */
int ssd1306_mixed_width(const char *s, uint8_t scale);
