/* 项目入口：初始化各功能模块。
 * 各模块内部自行创建任务，这里只做启动顺序控制。
 * 组长维护本文件，其他人不要直接改。
 */
#include "esp_log.h"

#include "alarm.h"
#include "audio_player.h"
#include "common_utils.h"
#include "net_sntp.h"
#include "pomodoro.h"
#include "ui_display.h"
#include "weather.h"
#include "web_server.h"

static const char *TAG = "app_main";

void app_main(void)
{
    ESP_LOGI(TAG, "固件 %s 启动", app_version());

    /* 先读闹钟数据：界面一启动就要显示列表，不能等 */
    ESP_ERROR_CHECK(alarm_init());
    ESP_ERROR_CHECK(ui_display_init());
    ESP_ERROR_CHECK(net_time_start());
    ESP_ERROR_CHECK(web_server_start()); /* 手机网页设闹钟，网络起来之后再开 */
    ESP_ERROR_CHECK(weather_start()); /* 内部会等 Wi-Fi 和校时完成再取数据 */
    ESP_ERROR_CHECK(audio_player_init());
    /* 番茄钟到点要响提示音，必须排在音频模块之后 */
    ESP_ERROR_CHECK(pomodoro_init());

    ESP_LOGI(TAG, "各模块初始化完成");
}
