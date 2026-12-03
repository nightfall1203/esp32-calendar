# 用 Windows 自带语音合成（SAPI）生成语音播报片段。
# 用法：pwsh -File tools\gen_voice.ps1
# 输出：voice\*.wav（16kHz / 16bit / 单声道），随后由 tools\wav2c.py 转成 C 数组
Add-Type -AssemblyName System.Speech

$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$outDir = Join-Path $root "voice"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

# 统一 16kHz 单声道，和固件里 DAC 的采样率对齐，省一次重采样
$fmt = New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(
    16000,
    [System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen,
    [System.Speech.AudioFormat.AudioChannel]::Mono)

# 片段表：文件名 -> 播报内容
$clips = [ordered]@{
    "now"     = "现在是"
    "d0"      = "零"
    "d1"      = "一"
    "d2"      = "二"
    "d3"      = "三"
    "d4"      = "四"
    "d5"      = "五"
    "d6"      = "六"
    "d7"      = "七"
    "d8"      = "八"
    "d9"      = "九"
    "ten"     = "十"
    "twenty"  = "二十"
    "thirty"  = "三十"
    "forty"   = "四十"
    "fifty"   = "五十"
    "dian"    = "点"
    "fen"     = "分"
    "am"      = "上午"
    "pm"      = "下午"
    "night"   = "晚上"
    "morning" = "早上"
    "alarm"   = "闹钟时间到了"
    "wakeup"  = "该起床了"
}

$synth = New-Object System.Speech.Synthesis.SpeechSynthesizer
# 慧慧是 zh-CN 女声，播报最清楚；想换男声改成 Microsoft Kangkang
$synth.SelectVoice("Microsoft Huihui")

foreach ($key in $clips.Keys) {
    $path = Join-Path $outDir "$key.wav"
    $synth.SetOutputToWaveFile($path, $fmt)
    $synth.Speak($clips[$key])
}
$synth.SetOutputToNull()
$synth.Dispose()

$total = (Get-ChildItem $outDir -Filter *.wav | Measure-Object -Property Length -Sum).Sum
Write-Output ("已生成 {0} 个片段，共 {1:N0} 字节" -f (Get-ChildItem $outDir -Filter *.wav).Count, $total)
