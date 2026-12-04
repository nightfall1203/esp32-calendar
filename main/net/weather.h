#pragma once

#include <stdbool.h>

#include "esp_err.h"

/* 一次天气快照。屏上字库只有 ASCII，所以天气描述用英文缩写 */
typedef struct {
    bool valid;        /* 是否拿到过有效数据（断网时用上次缓存，仍为 true） */
    int temp_c;        /* 当前温度 */
    int temp_max;      /* 今日最高 */
    int temp_min;      /* 今日最低 */
    int code;          /* WMO 天气代码，界面用它选图标 */
    const char *text;  /* "SUNNY" / "CLOUDY" / "RAIN" ... */
    int hour;          /* 数据更新时刻，用于界面显示"几点取的" */
    int minute;
} weather_data_t;

/* 启动天气任务（内部自建任务，等 Wi-Fi 就绪后每 N 分钟取一次） */
esp_err_t weather_start(void);

/* 取当前快照，返回 false 表示还没有任何数据（首次启动且未联网） */
bool weather_get(weather_data_t *out);
