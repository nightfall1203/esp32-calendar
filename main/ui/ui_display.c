/* 界面与按键模块 —— 负责人：组员 B
 *
 * TODO 待实现：
 *   1. SSD1306 OLED 初始化（I2C）
 *   2. 四路按键扫描与消抖
 *   3. 界面状态机：主界面 / 闹钟列表 / 设置 / 天气
 *   4. 提供"当前时间字符串"与"闹钟状态"的读取接口给其他模块
 */
#include "esp_log.h"

#include "ui_display.h"

static const char *TAG = "ui";

esp_err_t ui_display_init(void)
{
    ESP_LOGI(TAG, "界面与按键模块：占位，尚未实现");
    return ESP_OK;
}
