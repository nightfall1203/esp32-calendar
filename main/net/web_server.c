/* 手机网页设置闹钟实现
 *
 * 为什么用最土的表单而不是 JS：
 *   板子上没有前端框架，手机浏览器对 <form> + number 输入支持最稳，
 *   而且不用处理 JSON 解析，代码量小、出错点少。
 *
 * 参数命名：e0/h0/m0/r0 对应第 1 组，e1/h1/m1/r1 对应第 2 组，以此类推
 *   eN=1 表示启用（不勾选时浏览器根本不会提交这个参数，所以"有没有这个键"就是开关）
 *   hN=小时(0~23)，mN=分钟(0~59)，rN=127 每天 / 0 只响一次
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"

#include "alarm.h"
#include "web_server.h"

static const char *TAG = "web";

static httpd_handle_t s_server = NULL;

/* ---------- 页面上半部分（固定不变，直接当字符串发，不经过格式化） ---------- */
static const char HTML_HEAD[] =
    "<!doctype html>\n"
    "<html lang=\"zh-CN\"><head><meta charset=\"utf-8\">\n"
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\n"
    "<title>电子日历 · 闹钟设置</title>\n"
    "<style>\n"
    "body{font-family:-apple-system,\"PingFang SC\",\"Microsoft YaHei\",sans-serif;"
    "margin:0;padding:14px;background:#f2f4f7;color:#1c1c1c}\n"
    "h1{font-size:19px;margin:4px 0 12px}\n"
    ".card{background:#fff;border-radius:10px;padding:10px 12px;margin-bottom:10px;"
    "box-shadow:0 1px 3px rgba(0,0,0,.08)}\n"
    ".top{display:flex;align-items:center;gap:8px;margin-bottom:8px}\n"
    ".top input{width:20px;height:20px}\n"
    ".no{font-size:17px;font-weight:600}\n"
    ".time{display:flex;align-items:center;gap:6px}\n"
    ".time input{width:64px;font-size:22px;text-align:center;padding:4px;"
    "border:1px solid #c8ccd2;border-radius:8px}\n"
    ".time span{font-size:22px;font-weight:600}\n"
    "select{margin-left:auto;font-size:15px;padding:6px;border:1px solid #c8ccd2;"
    "border-radius:8px;background:#fff}\n"
    "button{width:100%;font-size:18px;padding:13px;border:0;border-radius:10px;"
    "background:#1a73e8;color:#fff;margin-top:4px}\n"
    ".tip{font-size:13px;color:#8a8f98;line-height:1.7;margin-top:12px}\n"
    "</style></head><body>\n"
    "<h1>电子日历 · 闹钟设置</h1>\n"
    "<form method=\"get\" action=\"/save\">\n";

/* ---------- 单组闹钟的一行（要填 5 组，所以用 snprintf 拼） ---------- */
static const char ROW_FMT[] =
    "<div class=\"card\"><label class=\"top\">"
    "<input type=\"checkbox\" name=\"e%d\" value=\"1\"%s>"
    "<span class=\"no\">闹钟 %d</span></label>"
    "<div class=\"time\">"
    "<input type=\"number\" name=\"h%d\" min=\"0\" max=\"23\" value=\"%d\" required>"
    "<span>:</span>"
    "<input type=\"number\" name=\"m%d\" min=\"0\" max=\"59\" value=\"%d\" required>"
    "<select name=\"r%d\">"
    "<option value=\"127\"%s>每天</option>"
    "<option value=\"0\"%s>只响一次</option>"
    "</select></div></div>\n";

/* ---------- 页面下半部分 ---------- */
static const char HTML_TAIL[] =
    "<button type=\"submit\">保存到设备</button>\n"
    "</form>\n"
    "<p class=\"tip\">改完点「保存到设备」，屏幕上的闹钟列表立刻同步。<br>"
    "本页面由板子自己的热点提供，离开热点无法访问。</p>\n"
    "</body></html>\n";

/* GET / ：拼出整个页面 */
static esp_err_t root_get_handler(httpd_req_t *req)
{
    alarm_item_t items[ALARM_MAX];
    alarm_read_all(items); /* 带锁拷一份，避免网页拼到一半被按键任务改了 */

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_send_chunk(req, HTML_HEAD, HTTPD_RESP_USE_STRLEN);

    for (int i = 0; i < ALARM_MAX; i++) {
        char row[640];
        snprintf(row, sizeof(row), ROW_FMT,
                 i, items[i].enabled ? " checked" : "", i + 1,
                 i, items[i].hour,
                 i, items[i].minute,
                 i,
                 items[i].weekdays == ALARM_EVERYDAY ? " selected" : "",
                 items[i].weekdays == 0 ? " selected" : "");
        httpd_resp_send_chunk(req, row, HTTPD_RESP_USE_STRLEN);
    }

    httpd_resp_send_chunk(req, HTML_TAIL, HTTPD_RESP_USE_STRLEN);
    httpd_resp_send_chunk(req, NULL, 0); /* 结束分块响应 */
    return ESP_OK;
}

/* 从查询串里取一个键的整数值，键不存在或者不是数字返回 -1 */
static int query_int(const char *qbuf, const char *key)
{
    char val[8] = {0};
    if (httpd_query_key_value(qbuf, key, val, sizeof(val)) != ESP_OK) {
        return -1;
    }
    if (val[0] < '0' || val[0] > '9') {
        return -1;
    }
    return atoi(val);
}

/* GET /save ：解析 5 组参数 → 写进 alarm 模块 → 跳回 / 重新显示列表 */
static esp_err_t save_get_handler(httpd_req_t *req)
{
    size_t qlen = httpd_req_get_url_query_len(req) + 1;
    if (qlen <= 1 || qlen > 512) {
        ESP_LOGW(TAG, "保存请求没带参数或太长（%d 字节）", (int)qlen);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing query");
        return ESP_FAIL;
    }

    char qbuf[512] = {0};
    if (httpd_req_get_url_query_str(req, qbuf, qlen) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad query");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "收到网页设置：%s", qbuf);

    for (int i = 0; i < ALARM_MAX; i++) {
        char key[8];

        /* 没勾选"启用"时浏览器不会提交 eN，所以键在不在就是开或关 */
        snprintf(key, sizeof(key), "e%d", i);
        char tmp[4];
        bool enabled = (httpd_query_key_value(qbuf, key, tmp, sizeof(tmp)) == ESP_OK);

        snprintf(key, sizeof(key), "h%d", i);
        int hour = query_int(qbuf, key);

        snprintf(key, sizeof(key), "m%d", i);
        int minute = query_int(qbuf, key);

        /* 某一组没提交或者数值不对就跳过这一组，不影响其它组 */
        if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
            ESP_LOGW(TAG, "第 %d 组参数不合法（时 %d 分 %d），跳过", i + 1, hour, minute);
            continue;
        }

        /* 重复规则不认识时按"每天"处理 */
        snprintf(key, sizeof(key), "r%d", i);
        uint8_t weekdays = (query_int(qbuf, key) == 0) ? 0 : ALARM_EVERYDAY;

        alarm_set(i, (uint8_t)hour, (uint8_t)minute, weekdays, enabled);
    }

    /* 303 跳回首页：浏览器会重新 GET /，看到的就是刚保存的数据 */
    httpd_resp_set_status(req, "303 See Other");
    httpd_resp_set_hdr(req, "Location", "/");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

esp_err_t web_server_start(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = 80;
    cfg.stack_size = 6144;      /* 默认 4096 也够，留点余量 */
    cfg.max_open_sockets = 3;   /* 手机浏览器一次会开两三个连接，3 个足够 */
    cfg.lru_purge_enable = true; /* 连接满了踢掉最老的，防止手机占着不放 */

    esp_err_t err = httpd_start(&s_server, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HTTP 服务器启动失败：%s", esp_err_to_name(err));
        return err;
    }

    httpd_uri_t uri_root = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = root_get_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t uri_save = {
        .uri = "/save",
        .method = HTTP_GET,
        .handler = save_get_handler,
        .user_ctx = NULL,
    };
    httpd_register_uri_handler(s_server, &uri_root);
    httpd_register_uri_handler(s_server, &uri_save);

    ESP_LOGI(TAG, "网页配置已启动，剩余内存 %d 字节", (int)esp_get_free_heap_size());
    return ESP_OK;
}