# 基于 ESP32-S2 的多功能电子日历与语音提醒系统

《智能硬件综合实践》课程设计 · 重庆理工大学 电气与电子工程学院

ESP32-S2 + SSD1306 OLED + MAX98357A 功放 + 四路按键：联网 NTP 校时、显示日历与天气、按键设置闹钟、整点语音播报、掉电保存配置。

## 环境要求

ESP-IDF **v5.5.6**，工具链装在 `E:\Espressif`，工程放在纯英文路径下。

装环境的完整步骤见组长发的《ESP32 开发环境搭建指南》。只需一句话：Git 和 VSCode 由 AI 装，ESP-IDF 走图形向导，路径一定别落 C 盘。

## 目录结构

```
main/
  app_main.c      入口，初始化各模块并启动任务
  net/            Wi-Fi 连接、NTP 校时、HTTP 取天气
  ui/             OLED 显示、按键扫描、界面状态机
  audio/          I2S 语音播报（预录片段拼接）
  common/         共用工具：时间格式化、NVS 读写
```

**每个目录只由对应负责人修改**，跨目录改动先在群里说一声。`main/app_main.c` 由组长统一维护。

## 编译与烧录

```
idf.py set-target esp32s2      只需执行一次
idf.py build                   编译
idf.py -p COM3 flash monitor   烧录并打开串口
```

`COM3` 换成设备管理器里的实际端口。

## 协作约定

1. 改代码前先 `git pull`
2. 提交前必须 `idf.py build` 通过
3. `build/`、`sdkconfig`、`.vscode/settings.json` 不提交
4. 主分支 `main` 随时保持可编译；各自在 `dev-姓名` 分支上开发，完成后发 Pull Request

## 成员与分工

| 成员 | 负责模块 |
|---|---|
| 组长 | 整体架构、`app_main.c`、联调 |
| 组员 A | `main/net` 网络与校时 |
| 组员 B | `main/ui` 界面与按键 |
| 组员 C | `main/audio` 语音播报 |
