/* 语音播报模块 —— 负责人：组员 C
 *
 * TODO 待实现：
 *   1. I2S 初始化，接 MAX98357A
 *   2. 播放预录 PCM 片段（"现在时刻""上午""八点""三十分"等）
 *   3. 片段拼接与爆音抑制（首尾淡入淡出）
 *   4. 整点播报与闹钟响铃接口
 */
#include "esp_log.h"

#include "audio_player.h"

static const char *TAG = "audio";

esp_err_t audio_player_init(void)
{
    ESP_LOGI(TAG, "语音播报模块：占位，尚未实现");
    return ESP_OK;
}
