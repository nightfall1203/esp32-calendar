/* 共用工具 —— 全员可改，改动前在群里说明
 *
 * TODO 待补充：
 *   1. NVS 读写封装（闹钟配置、显示偏好）
 *   2. 时间格式化（"2026-12-02 08:30 星期三"）
 *   3. 农历换算
 */
#include "common_utils.h"

#define APP_VERSION "0.1.0"

const char *app_version(void)
{
    return APP_VERSION;
}
