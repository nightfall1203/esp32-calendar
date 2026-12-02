#pragma once

#include "esp_err.h"

/* 初始化 I2S 与功放（内部自建播放任务） */
esp_err_t audio_player_init(void);
