/* 语音播报实现：把片段拼成一句话，一次性交给 DAC 播出去
 *
 * 音色：微软 Edge 神经网络语音 zh-CN-XiaoxiaoNeural（晓晓，女声）
 * 合成脚本：tools/gen_voice.py → tools/wav2c.py → voice_clips.h
 */
#include "esp_log.h"

#include "audio_player.h"
#include "audio_voice.h"
#include "voice_clips.h"

static const char *TAG = "voice";

/* 闹钟要不要人声。改成 0 就只剩"滴滴"提示音，不播报 */
#define VOICE_ALARM_ENABLE 1

#define MAX_CLIPS 8

static const uint8_t *s_bufs[MAX_CLIPS];
static uint32_t s_lens[MAX_CLIPS];
static int s_count;

#define PUSH(a) push_clip(a, sizeof(a))

static void push_clip(const uint8_t *pcm, uint32_t len)
{
    if (s_count < MAX_CLIPS) {
        s_bufs[s_count] = pcm;
        s_lens[s_count] = len;
        s_count++;
    }
}

/* 0~9 单个数字 */
static void push_digit(int d)
{
    switch (d) {
    case 0: PUSH(voice_d0); break;
    case 1: PUSH(voice_d1); break;
    case 2: PUSH(voice_d2); break;
    case 3: PUSH(voice_d3); break;
    case 4: PUSH(voice_d4); break;
    case 5: PUSH(voice_d5); break;
    case 6: PUSH(voice_d6); break;
    case 7: PUSH(voice_d7); break;
    case 8: PUSH(voice_d8); break;
    case 9: PUSH(voice_d9); break;
    default: break;
    }
}

/* 1~12 整点，片段本身就带"点"字 */
static void push_hour(int h)
{
    switch (h) {
    case 1: PUSH(voice_h01); break;
    case 2: PUSH(voice_h02); break;
    case 3: PUSH(voice_h03); break;
    case 4: PUSH(voice_h04); break;
    case 5: PUSH(voice_h05); break;
    case 6: PUSH(voice_h06); break;
    case 7: PUSH(voice_h07); break;
    case 8: PUSH(voice_h08); break;
    case 9: PUSH(voice_h09); break;
    case 10: PUSH(voice_h10); break;
    case 11: PUSH(voice_h11); break;
    case 12: PUSH(voice_h12); break;
    default: break;
    }
}

/* 1~59 的读法：十一 / 二十 / 四十五（不含"分"字） */
static void push_number(int n)
{
    if (n <= 0) {
        return;
    }
    if (n < 10) {
        push_digit(n);
    } else if (n < 20) {
        PUSH(voice_t1); /* 十 */
        if (n > 10) {
            push_digit(n - 10);
        }
    } else {
        switch (n / 10) {
        case 2: PUSH(voice_t2); break;
        case 3: PUSH(voice_t3); break;
        case 4: PUSH(voice_t4); break;
        case 5: PUSH(voice_t5); break;
        default: break;
        }
        if (n % 10 != 0) {
            push_digit(n % 10);
        }
    }
}

/* 拼"现在是晚上七点十六分"。报时和闹钟共用这一段 */
static void build_time(int hour, int minute)
{
    /* 时段前缀是整句合成的"现在是上午"，比"现在是"+"上午"两段拼起来自然 */
    if (hour < 12) {
        PUSH(voice_pre_am);
    } else if (hour < 18) {
        PUSH(voice_pre_pm);
    } else {
        PUSH(voice_pre_night);
    }

    /* 24 小时制转 12 小时读数：13 点读作"一点"，0 点读作"十二点" */
    int h12 = hour % 12;
    if (h12 == 0) {
        h12 = 12;
    }
    push_hour(h12);

    if (minute > 0) {
        if (minute < 10) {
            PUSH(voice_d0); /* "零五分"里的"零" */
        }
        push_number(minute);
        PUSH(voice_fen);
    }
}

void voice_speak_time(int hour, int minute)
{
    s_count = 0;
    build_time(hour, minute);
    ESP_LOGI(TAG, "播报 %02d:%02d，共 %d 段", hour, minute, s_count);
    audio_player_play_pcm_multi(s_bufs, s_lens, s_count);
}

void voice_speak_alarm(int hour, int minute)
{
    s_count = 0;
#if !VOICE_ALARM_ENABLE
    (void)hour;
    (void)minute;
    return; /* 关掉人声，只留"滴滴" */
#else
    /* 顺序是"闹钟响啦，现在是晚上七点十六分"：先说明为什么响，再报几点 */
    PUSH(voice_alarm_ring);
    build_time(hour, minute);
    ESP_LOGI(TAG, "播报闹钟 %02d:%02d，共 %d 段", hour, minute, s_count);
    audio_player_play_pcm_multi(s_bufs, s_lens, s_count);
#endif
}
