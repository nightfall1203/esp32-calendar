"""用微软 Edge 的神经网络语音（晓晓）合成播报片段。

相比 Windows 自带的 Huihui（老式拼接引擎），晓晓是神经语音，
语调自然、有真人感，整套几十个片段都是同一个音色，拼接时不串味。

依赖：edge-tts（联网合成）、imageio-ffmpeg（自带 ffmpeg，用来 mp3 转 wav）
用法：python tools/gen_voice.py
输出：voice/*.wav（16kHz / 16bit / 单声道），再由 tools/wav2c.py 转成 C 数组
"""
import asyncio
import os
import subprocess
import sys

import edge_tts
import imageio_ffmpeg

VOICE = "zh-CN-XiaoxiaoNeural"  # 女声，Warm；想换男声可改 zh-CN-YunxiNeural
RATE = "-8%"                    # 稍微放慢，8bit DAC 上更清楚
OUT_DIR = os.path.join("voice")

# 片段名 -> 文本。名字要和 audio_voice.c 里引用的变量一致
CLIPS = {
    # 时段前缀（整句合成，避免"现在是"+"上午"两段拼接的生硬感）
    "pre_am": "现在是上午",
    "pre_pm": "现在是下午",
    "pre_night": "现在是晚上",
    # 小时 1~12 点
    "h01": "一点", "h02": "两点", "h03": "三点", "h04": "四点",
    "h05": "五点", "h06": "六点", "h07": "七点", "h08": "八点",
    "h09": "九点", "h10": "十点", "h11": "十一点", "h12": "十二点",
    # 分钟的十位
    "t1": "十", "t2": "二十", "t3": "三十", "t4": "四十", "t5": "五十",
    # 0~9 单个数字
    "d0": "零", "d1": "一", "d2": "二", "d3": "三", "d4": "四",
    "d5": "五", "d6": "六", "d7": "七", "d8": "八", "d9": "九",
    "fen": "分",
    # 闹钟开头一句：不带"起床"之类的时间限定，任何时段的闹钟都能用
    "alarm_ring": "闹钟响啦",
}


async def synth(name, text, ffmpeg):
    mp3 = os.path.join(OUT_DIR, name + ".mp3")
    wav = os.path.join(OUT_DIR, name + ".wav")
    comm = edge_tts.Communicate(text, VOICE, rate=RATE)
    await comm.save(mp3)
    # 转成 16kHz / 16bit / 单声道 WAV（PCM 小端）
    subprocess.run(
        [ffmpeg, "-y", "-loglevel", "error", "-i", mp3,
         "-ar", "16000", "-ac", "1", "-acodec", "pcm_s16le", wav],
        check=True,
    )
    os.remove(mp3)
    return os.path.getsize(wav)


async def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    ffmpeg = imageio_ffmpeg.get_ffmpeg_exe()
    total = 0
    for i, (name, text) in enumerate(CLIPS.items(), 1):
        try:
            size = await synth(name, text, ffmpeg)
            total += size
            print("[%2d/%d] %-10s %-16s %6d 字节" % (i, len(CLIPS), name, text, size))
        except Exception as e:  # 网络抖动重试一次
            print("  %s 失败（%s），重试一次" % (name, e))
            size = await synth(name, text, ffmpeg)
            total += size
    print("共 %d 个片段，%d 字节" % (len(CLIPS), total))


if __name__ == "__main__":
    if sys.platform == "win32":
        asyncio.set_event_loop_policy(asyncio.WindowsSelectorEventLoopPolicy())
    asyncio.run(main())
