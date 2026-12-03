/* 音频输出实现：DAC 连续模式（DMA）+ 功放使能控制 */
#include <math.h>
#include <string.h>

#include "driver/dac_continuous.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "audio_player.h"

static const char *TAG = "audio";

/* 板上的两个控制脚 */
#define PIN_SPEAKER_EN 41 /* 高电平 = 功放工作 */
#define PIN_AUDIO_SEL 42  /* 高电平 = 音源选 ESP32，低电平 = FM 模块 */

/* 提示音参数：880Hz，100ms 一段，响两段停 300ms */
#define TONE_HZ 880
#define TONE_SAMPLES (AUDIO_SAMPLE_RATE / 10)     /* 100ms */
#define GAP_SAMPLES (AUDIO_SAMPLE_RATE * 3 / 10)  /* 300ms */

static dac_continuous_handle_t s_dac;
static volatile bool s_alarm_on = false;
static volatile bool s_pcm_busy = false;
static uint8_t s_tone[TONE_SAMPLES];
static uint8_t s_gap[GAP_SAMPLES];

/* 功放开关：先选好音源，再开功放，避免开关瞬间的爆音 */
static void amp_enable(bool on)
{
    gpio_set_level(PIN_AUDIO_SEL, 1);
    vTaskDelay(pdMS_TO_TICKS(2));
    gpio_set_level(PIN_SPEAKER_EN, on ? 1 : 0);
}

/* 整块写入 DAC，DMA 自己搬运，这里等它搬完再返回 */
static void dac_write(const uint8_t *buf, size_t len)
{
    size_t written = 0;
    while (written < len) {
        size_t n = 0;
        esp_err_t err = dac_continuous_write(s_dac, (uint8_t *)buf + written, len - written,
                                             &n, 1000);
        if (err != ESP_OK || n == 0) {
            ESP_LOGW(TAG, "写 DAC 失败：%s", esp_err_to_name(err));
            return;
        }
        written += n;
    }
}

/* 生成 880Hz 正弦，8bit 无符号，中点 128 */
static void build_tone(void)
{
    const int fade = AUDIO_SAMPLE_RATE / 200; /* 5ms 淡入淡出 */
    for (int i = 0; i < TONE_SAMPLES; i++) {
        float v = sinf(2.0f * (float)M_PI * TONE_HZ * i / AUDIO_SAMPLE_RATE);
        float gain = 1.0f;
        if (i < fade) {
            gain = (float)i / fade;
        } else if (i > TONE_SAMPLES - fade) {
            gain = (float)(TONE_SAMPLES - i) / fade;
        }
        s_tone[i] = (uint8_t)(128 + (int)(70.0f * v * gain));
    }
    memset(s_gap, 128, sizeof(s_gap)); /* 静音 = 恒定中点值 */
}

static void audio_task(void *arg)
{
    while (1) {
        /* 语音播报优先，占着 DAC 时不让提示音插进来 */
        if (s_pcm_busy || !s_alarm_on) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        dac_write(s_tone, sizeof(s_tone));
        dac_write(s_tone, sizeof(s_tone));
        dac_write(s_gap, sizeof(s_gap));
    }
}

esp_err_t audio_player_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << PIN_SPEAKER_EN) | (1ULL << PIN_AUDIO_SEL),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&io));
    gpio_set_level(PIN_AUDIO_SEL, 1); /* 选 ESP32 作为音源 */
    gpio_set_level(PIN_SPEAKER_EN, 0);

    dac_continuous_config_t cfg = {
        .chan_mask = DAC_CHANNEL_MASK_CH0, /* CH0 就是 GPIO17 */
        .desc_num = 4,
        .buf_size = 2048,
        .freq_hz = AUDIO_SAMPLE_RATE,
        .offset = 0,
        .clk_src = DAC_DIGI_CLK_SRC_DEFAULT,
        .chan_mode = DAC_CHANNEL_MODE_SIMUL,
    };
    esp_err_t err = dac_continuous_new_channels(&cfg, &s_dac);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "DAC 初始化失败：%s", esp_err_to_name(err));
        return err;
    }
    err = dac_continuous_enable(s_dac);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "DAC 使能失败：%s", esp_err_to_name(err));
        return err;
    }

    build_tone();
    xTaskCreate(audio_task, "audio_task", 4096, NULL, 5, NULL);
    ESP_LOGI(TAG, "音频输出就绪：DAC=GPIO17 %dHz 8bit，功放使能=GPIO41，音源选择=GPIO42", AUDIO_SAMPLE_RATE);
    return ESP_OK;
}

void audio_player_alarm_start(void)
{
    if (s_alarm_on) {
        return;
    }
    s_alarm_on = true;
    amp_enable(true);
    ESP_LOGI(TAG, "提示音开始");
}

void audio_player_alarm_stop(void)
{
    if (!s_alarm_on) {
        return;
    }
    s_alarm_on = false;
    amp_enable(false);
    ESP_LOGI(TAG, "提示音停止");
}

bool audio_player_is_playing(void)
{
    return s_alarm_on || s_pcm_busy;
}

esp_err_t audio_player_play_pcm(const uint8_t *pcm, size_t len)
{
    if (pcm == NULL || len == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    s_pcm_busy = true;
    amp_enable(true);
    dac_write(pcm, len);
    /* 留出 DMA 缓冲排空的时间，否则最后几十毫秒会被切掉 */
    vTaskDelay(pdMS_TO_TICKS(50));
    amp_enable(false);
    s_pcm_busy = false;
    return ESP_OK;
}

esp_err_t audio_player_play_pcm_multi(const uint8_t *const *bufs, const uint32_t *lens, int count)
{
    if (bufs == NULL || lens == NULL || count <= 0) {
        return ESP_ERR_INVALID_ARG;
    }
    /* 段间静音 20ms，让"八点"和"三十分"之间有个自然停顿 */
    static uint8_t gap[20 * AUDIO_SAMPLE_RATE / 1000];

    s_pcm_busy = true;
    amp_enable(true);
    for (int i = 0; i < count; i++) {
        dac_write(bufs[i], lens[i]);
        if (i != count - 1) {
            dac_write(gap, sizeof(gap));
        }
    }
    vTaskDelay(pdMS_TO_TICKS(50));
    amp_enable(false);
    s_pcm_busy = false;
    return ESP_OK;
}
