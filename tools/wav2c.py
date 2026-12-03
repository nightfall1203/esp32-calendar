"""把 voice/*.wav 转成固件里的 8bit / 8kHz PCM 数组。

用法：python tools/wav2c.py
输入：voice/*.wav（由 tools/gen_voice.ps1 用系统 TTS 生成，16kHz 16bit 单声道）
输出：main/audio/voice_clips.h

为什么降采样到 8kHz + 8bit：
  DAC 本身只有 8 位，16bit 数据也会被截掉低 8 位；
  语音的有效带宽在 4kHz 以内，8kHz 采样足够听清。
  两项合起来体积只有原来的 1/8，flash 才放得下。
"""
import glob
import os
import struct
import wave

OUT_HEADER = os.path.join("main", "audio", "voice_clips.h")
TARGET_RATE = 16000
SILENCE_THRESHOLD = 400  # 16bit 域里的静音门限
MARGIN_MS = 20           # 前后各留一点余量，避免把字头削掉


def read_wav(path):
    with wave.open(path, "rb") as w:
        assert w.getnchannels() == 1, path
        assert w.getsampwidth() == 2, path
        rate = w.getframerate()
        frames = w.readframes(w.getnframes())
    samples = list(struct.unpack("<%dh" % (len(frames) // 2), frames))
    return samples, rate


def trim(samples, rate):
    """去掉首尾静音，保留一点余量。"""
    margin = int(rate * MARGIN_MS / 1000)
    start, end = 0, len(samples) - 1
    while start < len(samples) and abs(samples[start]) < SILENCE_THRESHOLD:
        start += 1
    while end > start and abs(samples[end]) < SILENCE_THRESHOLD:
        end -= 1
    start = max(0, start - margin)
    end = min(len(samples) - 1, end + margin)
    return samples[start:end + 1]


def resample(samples, src_rate, dst_rate):
    """线性插值重采样，够用且不需要额外依赖。"""
    if src_rate == dst_rate:
        return samples[:]
    n_out = int(len(samples) * dst_rate / src_rate)
    out = []
    for i in range(n_out):
        pos = i * src_rate / dst_rate
        i0 = int(pos)
        i1 = min(i0 + 1, len(samples) - 1)
        frac = pos - i0
        out.append(samples[i0] * (1 - frac) + samples[i1] * frac)
    return out


def to_uint8(samples, gain):
    """8bit 无符号（中点 128）。gain 由整批数据统一给出，保证段与段音量一致。"""
    return [max(0, min(255, int(128 + s * gain))) for s in samples]


def fade_edges(data):
    """首尾各 10ms 淡入淡出，拼接时不出"咔"声。"""
    fade = int(TARGET_RATE * 0.01)
    for i in range(min(fade, len(data))):
        g = i / fade
        data[i] = int(128 + (data[i] - 128) * g)
        data[-1 - i] = int(128 + (data[-1 - i] - 128) * g)
    return data


def c_array(name, data):
    lines = ["static const uint8_t voice_%s[%d] = {" % (name, len(data))]
    for i in range(0, len(data), 16):
        chunk = ", ".join("0x%02X" % b for b in data[i:i + 16])
        lines.append("    " + chunk + ",")
    lines.append("};")
    return "\n".join(lines)


def main():
    files = sorted(glob.glob(os.path.join("voice", "*.wav")))
    if not files:
        print("voice 目录里没有 wav，先运行 tools/gen_voice.py")
        return

    # 第一遍：全部转成浮点样本，算出整批的峰值
    raw = []
    peak = 1.0
    for path in files:
        name = os.path.splitext(os.path.basename(path))[0]
        samples, rate = read_wav(path)
        samples = trim(samples, rate)
        samples = resample(samples, rate, TARGET_RATE)
        raw.append((name, samples))
        peak = max(peak, max(abs(s) for s in samples))

    # 逐段按 RMS 拉到同一响度（TARGET_RMS），再被峰值上限 124 兜住。
    # 纯按峰值归一化会让"一""四"这种短音节明显比长句小声，拼接后忽大忽小。
    TARGET_RMS = 20.0

    header = [
        "/* 自动生成，请勿手改。生成脚本：tools/wav2c.py",
        " * 8bit 无符号单声道 PCM，采样率 %d Hz。" % TARGET_RATE,
        " * 数据来源：微软 Edge 神经网络语音（zh-CN-XiaoxiaoNeural）合成。 */",
        "#pragma once",
        "#include <stdint.h>",
        "",
        "#define VOICE_SAMPLE_RATE %d" % TARGET_RATE,
        "",
        "typedef struct {",
        "    const uint8_t *pcm;",
        "    uint32_t len;",
        "} voice_clip_t;",
        "",
    ]

    entries = []
    total = 0
    for name, float_samples in raw:
        rms = (sum(s * s for s in float_samples) / max(1, len(float_samples))) ** 0.5
        peak = max(1.0, max(abs(s) for s in float_samples))
        gain = min(TARGET_RMS / max(1.0, rms), 124.0 / peak)
        data = fade_edges(to_uint8(float_samples, gain))
        total += len(data)
        header.append(c_array(name, data))
        header.append("")
        entries.append((name, len(data)))

    header.append("static const voice_clip_t voice_clips[] = {")
    for name, n in entries:
        header.append("    { voice_%s, %d }, /* %s */" % (name, n, name))
    header.append("};")
    header.append("")
    header.append("#define VOICE_CLIP_COUNT %d" % len(entries))
    header.append("")

    with open(OUT_HEADER, "w", encoding="utf-8") as f:
        f.write("\n".join(header))

    print("已生成 %s：%d 个片段，共 %d 字节（%.1f KB），约 %.1f 秒语音"
          % (OUT_HEADER, len(entries), total, total / 1024.0, total / TARGET_RATE))


if __name__ == "__main__":
    main()
