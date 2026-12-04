# 基于 ESP32-S2 的多功能电子日历与语音提醒系统

《智能硬件综合实践》课程设计 · 重庆理工大学 电气与电子工程学院

在课程定制板 **ESP32-S2-Audio V2.2** 上实现：Wi-Fi + NTP 校时、日历时钟显示、HTTP 天气、按键设置闹钟、语音播报、NVS 掉电保存。

## 功能清单

| 功能 | 状态 | 实现位置 |
|---|---|---|
| Wi-Fi 连接 + NTP 校时 | 完成 | `main/net/net_sntp.c` |
| 日历时钟显示（SSD1306 128×64） | 完成 | `main/ui/ui_display.c`、`ssd1306.c` |
| HTTP 获取天气（open-meteo） | 完成 | `main/net/weather.c` |
| 四路按键 + 5 组闹钟设置 | 完成 | `main/ui/keypad.c`、`main/alarm/alarm.c` |
| 语音播报（时间 + 闹钟提示） | 完成 | `main/audio/audio_voice.c` |
| NVS 掉电保存 | 完成 | `main/alarm/alarm.c`、`main/net/weather.c` |
| 拓展：动态天气界面（图标） | 完成 | `main/ui/ui_display.c`、`weather_icons.h` |

未做的拓展项：农历、倒计时番茄钟。

## 硬件

定制板 **ESP32-S2-Audio V2.2**，主控 ESP32-S2FH4（4MB flash，240MHz）。

| 外设 | 引脚 / 型号 | 备注 |
|---|---|---|
| OLED | SCK=36、MOSI=35、DC=33、RST=34 | **SPI 接口，模块上无 CS 脚** |
| 按键 K1~K4 | GPIO1 / 2 / 3 / 6 | 外部上拉，按下为低电平 |
| 音频输出 | DAC = GPIO17 | 板载 NCP2890 模拟功放 → 8Ω 喇叭或耳机 |
| 功放使能 | GPIO41 | **高电平才出声**，默认是关的 |
| 音源选择 | GPIO42 | 高电平 = ESP32，低电平 = FM 模块 |
| 音量电位器 | 板载蓝色旋钮 | 串在功放输入端，**拧到最小会完全没声** |
| 麦克风 | GPIO10（ADC1_CH9） | 本课题未使用 |
| FM 模块 | RDA5807M，I2C SCL=4 / SDA=5 | 本课题未使用 |

注意两点，器件例程会误导人：

1. 板子**没有 MAX98357A，也不是 I2S 数字音频**。真实通路是 DAC 输出模拟信号 → 模拟开关 → NCP2890 功放 → 喇叭，所以固件用 `dac_continuous` 而不是 I2S。
2. Arduino 例程里 OLED 的 `cs=10` 是无效值，GPIO10 实际是麦克风输入，照抄会把麦克风脚配成输出。

## 环境要求

ESP-IDF **v5.5.6**，工具链装在 `E:\Espressif`，工程放在纯英文路径下。

装环境的完整步骤见组长发的《ESP32 开发环境搭建指南》。一句话概括：Git 和 VSCode 由 AI 装，ESP-IDF 走图形向导，路径一定别落 C 盘。

## 配置（每个人必须自己填）

Wi-Fi 名称、密码、NTP 服务器、时区、天气坐标都在 menuconfig 里：

```
idf.py menuconfig
  → 电子日历项目配置
      Wi-Fi 名称（SSID）
      Wi-Fi 密码
      NTP 服务器            默认 ntp.aliyun.com
      时区字符串            默认 CST-8（东八区）
      天气显示的城市名       仅界面显示，字库是英文点阵，填英文
      天气坐标：纬度/经度     默认重庆 29.56 / 106.55
      天气刷新间隔           默认 30 分钟
```

`sdkconfig` **不进仓库**，所以每个人的网络配置互不干扰。克隆仓库后照上面填一遍就能编译。

天气数据源是 [open-meteo](https://open-meteo.com)，免注册、不需要 API key。器件例程里的心知天气 + 高德定位需要自己注册 key，示例里那个已经过期，不建议沿用。

## 目录结构

```
main/
  app_main.c      入口，按顺序初始化各模块并启动任务
  net/            Wi-Fi 连接、NTP 校时、HTTP 取天气
  ui/             OLED 驱动、字库、按键扫描、界面状态机
  audio/          DAC 音频输出、语音片段拼接
  alarm/          闹钟数据结构与 NVS 持久化
  common/         共用工具
tools/
  gen_voice.py    用 Edge 神经语音合成播报片段（需联网）
  wav2c.py        把 wav 转成固件里的 C 数组
  gen_font.py     生成 5×7 点阵字库
  gen_icons.py    生成 9 种天气图标（24×24 单色）
  preview_page.py 在电脑上预演页面排版，不烧板子也能看布局
```

**每个目录只由对应负责人修改**，跨目录改动先在群里说一声。`main/app_main.c` 由组长统一维护。

## 操作说明

| 位置 | 操作 | 效果 |
|---|---|---|
| 主界面 | 短按 K1 | 进入闹钟列表 |
| 主界面 | 短按 K3 | 进入天气页（大图标 + 温度 + 今日区间） |
| 主界面 | 长按 K1 | 立即演示响铃（答辩用） |
| 主界面 | 长按 K2 | 播报当前时间 |
| 天气页 | 短按 K1 | 返回主界面 |
| 闹钟列表 | K2 / K3 | 上一条 / 下一条 |
| 闹钟列表 | 短按 K4 | 开关该组闹钟 |
| 闹钟列表 | 长按 K4 | 进入编辑 |
| 编辑页 | K2 / K3 | 改小时 / 分钟 |
| 编辑页 | 连按两次 K4 | 保存 |
| 编辑页 | 短按 K1 | 放弃修改 |
| 响铃中 | 任意键 | 关闭闹钟 |

## 编译与烧录

```
idf.py set-target esp32s2      只需执行一次
idf.py build                   编译
idf.py -p COM3 flash           烧录
idf.py -p COM3 monitor         看串口日志
```

`COM3` 换成设备管理器里的实际端口。烧录失败先试：换 USB 口、直插电脑不经过拓展坞、`idf.py -p COM3 -b 115200 flash` 降速。

## 语音片段怎么来的

不用自己录音，也不用云端 TTS。`tools/gen_voice.py` 调微软 Edge 的神经网络语音（`zh-CN-XiaoxiaoNeural`）合成 32 个片段，`tools/wav2c.py` 把它们降采样成 16kHz / 8bit 单声道 PCM 写进 `main/audio/voice_clips.h`。

播报时按「时段 + 整点 + 分钟」拼句子，例如 13:30 → "现在是下午 一点 三十分"。想换男声，把 `gen_voice.py` 里的 `VOICE` 改成 `zh-CN-YunxiNeural` 重跑两个脚本即可。

## 协作约定

1. 改代码前先 `git pull`
2. 提交前必须 `idf.py build` 通过
3. `build/`、`sdkconfig`、`.vscode/settings.json` 不提交
4. 主分支 `main` 随时保持可编译；各自在 `dev-姓名` 分支上开发，完成后发 Pull Request
5. 首次克隆后必须自己 `idf.py menuconfig` 填 Wi-Fi，否则连不上网

## 成员与分工

| 成员 | 负责模块 |
|---|---|
| 组长 | 整体架构、`app_main.c`、`main/alarm`、联调 |
| 组员 A | `main/net` 网络、校时与天气 |
| 组员 B | `main/ui` 界面与按键 |
| 组员 C | `main/audio` 语音播报 |

## 已知限制

- **音频只有 8bit 位深**：ESP32-S2 的 DAC 是 8 位，音质上限就是"清晰的老式电话"，这是硬件决定的，不是实现缺陷。
- **flash 余量 21%**：语音数据占 296KB，9 个天气图标只占 648 字节。若还要加中文全字库，得先改分区表。
- **屏上只能显示 ASCII**：字库是 43 个 5×7 字符，没有 `/` 和 `~`，温度区间和日期一律用 `-` 分隔；天气描述只能是 `SUNNY` 这类英文。
- **天气依赖第三方服务**：open-meteo 在校园网下偶尔超时，已做失败重试 + NVS 缓存，断网时显示上次数据。
