/* 音频输出模块 —— 负责人：组员 C
 *
 * 板上音频通路（来自原理图）：
 *   ESP32 GPIO17(DAC1) --DAC_OUT--> 模拟开关 RS2101（GPIO42=1 才选 ESP32 这一路）
 *                                  --> NCP2890 功放（GPIO41=1 才使能，否则静音）
 *                                  --> 喇叭 / 耳机
 *
 * 因此"出声"需要三件事同时满足：
 *   1. GPIO42 拉高：音源选 ESP32，而不是 FM 模块
 *   2. GPIO41 拉高：功放 SHUTDOWN 解除
 *   3. GPIO17 有波形：DAC 送 8bit 无符号 PCM
 *
 * 注意 DAC 只有 8 位，音质是电话级别，够语音播报、放歌会很难听。
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

/* 采样率固定 8kHz：语音有效带宽在 4kHz 内，8k 够听清，体积只有 16k 的一半 */
#define AUDIO_SAMPLE_RATE 8000

/* 初始化 DAC 与功放控制脚（内部自建任务）。初始化后功放保持关闭，不会出现底噪 */
esp_err_t audio_player_init(void);

/* 闹钟提示音：开始"嘟嘟"循环，直到调 stop */
void audio_player_alarm_start(void);
void audio_player_alarm_stop(void);

/* 当前是否在响 */
bool audio_player_is_playing(void);

/* 播放一段 8bit 无符号单声道 PCM（8kHz），阻塞直到播完。
 * 语音播报用这个接口，音频数据由 tools/wav2c.py 从 WAV 生成。 */
esp_err_t audio_player_play_pcm(const uint8_t *pcm, size_t len);

/* 连续播放多段 PCM，段间自动插入 20ms 静音。
 * 用于"现在是/下午/八点/三十分"这种拼接播报：功放只开一次，避免每段都"咔"一声。 */
esp_err_t audio_player_play_pcm_multi(const uint8_t *const *bufs, const uint32_t *lens, int count);
