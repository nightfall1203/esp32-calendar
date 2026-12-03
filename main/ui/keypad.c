/* 四路按键驱动实现：10ms 轮询 + 20ms 稳定去抖 + 长按判定 */
#include "esp_log.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "keypad.h"

static const char *TAG = "key";

#define SCAN_PERIOD_MS 10     /* 轮询周期 */
#define DEBOUNCE_TICKS 2      /* 连续 2 次（20ms）电平一致才算稳定 */
#define LONG_PRESS_MS 800     /* 长按阈值 */

static const gpio_num_t s_pins[KEY_COUNT] = {
    GPIO_NUM_1, /* KEY1 */
    GPIO_NUM_2, /* KEY2 */
    GPIO_NUM_3, /* KEY3 */
    GPIO_NUM_6, /* KEY4 */
};

static key_cb_t s_cb;

/* 每个键的运行状态 */
static struct {
    bool stable;       /* 去抖后的稳定电平：true 表示按下 */
    bool raw;          /* 上一次采到的原始电平 */
    uint8_t cnt;       /* 连续一致的次数 */
    TickType_t press_tick; /* 按下的时刻，用于算长按 */
    bool long_fired;   /* 本轮长按是否已上报 */
} s_keys[KEY_COUNT];

/* 读一个键，返回 true 表示按下（低电平） */
static bool read_pressed(key_id_t id)
{
    return gpio_get_level(s_pins[id]) == 0;
}

static void keypad_task(void *arg)
{
    while (1) {
        TickType_t now = xTaskGetTickCount();
        for (int i = 0; i < KEY_COUNT; i++) {
            bool pressed = read_pressed((key_id_t)i);

            if (pressed != s_keys[i].raw) {
                /* 电平变了，重新计数 */
                s_keys[i].raw = pressed;
                s_keys[i].cnt = 0;
                continue;
            }
            if (s_keys[i].cnt < DEBOUNCE_TICKS) {
                s_keys[i].cnt++;
                if (s_keys[i].cnt < DEBOUNCE_TICKS) {
                    continue;
                }
            }

            /* 到这里电平已稳定，和上次的稳定值比较 */
            if (pressed == s_keys[i].stable) {
                /* 处于按住状态且已超时，补发一次长按 */
                if (pressed && !s_keys[i].long_fired &&
                    (now - s_keys[i].press_tick) >= pdMS_TO_TICKS(LONG_PRESS_MS)) {
                    s_keys[i].long_fired = true;
                    if (s_cb) {
                        s_cb((key_id_t)i, KEY_EVENT_LONG_PRESS);
                    }
                }
                continue;
            }

            s_keys[i].stable = pressed;
            if (pressed) {
                /* 刚按下 */
                s_keys[i].press_tick = now;
                s_keys[i].long_fired = false;
                ESP_LOGD(TAG, "KEY%d 按下", i + 1);
            } else {
                /* 刚松开：没触发过长按才算短按 */
                if (!s_keys[i].long_fired && s_cb) {
                    s_cb((key_id_t)i, KEY_EVENT_SHORT_PRESS);
                }
                s_keys[i].long_fired = false;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(SCAN_PERIOD_MS));
    }
}

esp_err_t keypad_init(key_cb_t cb)
{
    s_cb = cb;

    gpio_config_t io = {
        .pin_bit_mask = (1ULL << s_pins[0]) | (1ULL << s_pins[1]) |
                        (1ULL << s_pins[2]) | (1ULL << s_pins[3]),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE, /* 板上已有上拉，这里再开一次做保险 */
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io));

    xTaskCreate(keypad_task, "keypad_task", 3072, NULL, 6, NULL);
    ESP_LOGI(TAG, "按键初始化完成（GPIO 1/2/3/6，低电平有效，长按 %d ms）", LONG_PRESS_MS);
    return ESP_OK;
}

bool keypad_is_down(key_id_t id)
{
    if (id >= KEY_COUNT) {
        return false;
    }
    return s_keys[id].stable;
}
