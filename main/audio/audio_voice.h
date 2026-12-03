/* 语音播报 —— 负责人：组员 C
 *
 * 用预录片段拼接，覆盖任意时刻的播报，不需要云端 TTS：
 *   7:05  -> "现在是 上午 七点 零五分"
 *   13:30 -> "现在是 下午 一点 三十分"
 *   22:00 -> "现在是 晚上 十点"
 *   闹钟  -> "闹钟时间到了 该起床了"
 *
 * 片段由 tools/gen_voice.ps1 调用 Windows 系统 TTS 生成，
 * 再由 tools/wav2c.py 转成 8bit/8kHz PCM 数组写进 voice_clips.h。
 */
#pragma once

/* 播报某个时刻，例如 8 点 30 分 */
void voice_speak_time(int hour, int minute);

/* 闹钟提示：先说"闹钟响啦"，再报当前时间。不绑定时段，
 * 早上 7 点和晚上的闹钟都能用 */
void voice_speak_alarm(int hour, int minute);
