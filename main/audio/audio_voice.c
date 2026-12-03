/* 语音播报实现：把片段拼成一句话，一次性交给 DAC 播出去 */
#include "esp_log.h"

#include "audio_player.h"
#include "audio_voice.h"
#include "voice_clips.h"

static const char *TAG = "voice";

#define MAX_CLIPS 10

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

/* 0~59 的读法：十 / 十一 / 二十 / 二十三 */
static void push_number(int n)
{
    if (n < 0) {
        return;
    }
    if (n < 10) {
        push_digit(n);
    } else if (n < 20) {
        PUSH(voice_ten);
        if (n > 10) {
            push_digit(n - 10);
        }
    } else {
        switch (n / 10) {
        case 2: PUSH(voice_twenty); break;
        case 3: PUSH(voice_thirty); break;
        case 4: PUSH(voice_forty); break;
        case 5: PUSH(voice_fifty); break;
        default: break;
        }
        if (n % 10 != 0) {
            push_digit(n % 10);
        }
    }
}

void voice_speak_time(int hour, int minute)
{
    s_count = 0;

    PUSH(voice_now);

    /* 时段：0~11 上午，12~17 下午，18~23 晚上 */
    if (hour < 12) {
        PUSH(voice_am);
    } else if (hour < 18) {
        PUSH(voice_pm);
    } else {
        PUSH(voice_night);
    }

    /* 24 小时制转 12 小时读数：13 点读作"一点" */
    int h12 = hour % 12;
    if (h12 == 0) {
        h12 = 12;
    }
    /* 12 点读"十二"，其余按普通数字 */
    push_number(h12);
    PUSH(voice_dian);

    if (minute > 0) {
        push_number(minute);
        PUSH(voice_fen);
    }

    ESP_LOGI(TAG, "播报 %02d:%02d，共 %d 段", hour, minute, s_count);
    audio_player_play_pcm_multi(s_bufs, s_lens, s_count);
}

void voice_speak_alarm(void)
{
    s_count = 0;
    PUSH(voice_alarm);
    PUSH(voice_wakeup);
    ESP_LOGI(TAG, "播报闹钟提示语");
    audio_player_play_pcm_multi(s_bufs, s_lens, s_count);
}
