#pragma once

#include "esp_err.h"

/* 初始化 OLED、按键与界面状态机（内部自建任务） */
esp_err_t ui_display_init(void);
