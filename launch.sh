#!/bin/sh
# bananaons — 在 BananaOS 上启动 ONScripter-Yuri
#
# 用法:
#   ./launch.sh /roms/ons/某游戏 [引擎参数...]
#
# 环境变量:
#   BANANA_VIDEO_DRIVER   SDL 视频驱动，默认 dummy（只做内存合成，出图走 DRM）
#                         换 offscreen 试试也可以：dummy 最稳
#   BANANA_DRM_DEV        DRM 设备，默认 /dev/dri/card0
#   BANANA_TOUCH_MATCH    触摸设备匹配串（默认 fe5e0000，再退到 goodix）
#   BANANA_ENC            文本编码，默认 gbk（中文汉化包）
#   BANANA_AUDIO_DRIVER   默认 alsa

set -e

ROOT="$1"
if [ -z "$ROOT" ]; then
    echo "用法: $0 <游戏目录> [引擎参数...]" >&2
    exit 2
fi
shift

HERE=$(dirname "$0")
BIN="${BANANA_ONS_BIN:-$HERE/onsyuri_aarch64_bananaos}"

export SDL_VIDEODRIVER="${BANANA_VIDEO_DRIVER:-dummy}"
export SDL_AUDIODRIVER="${BANANA_AUDIO_DRIVER:-alsa}"
export SDL_AUDIO_CHANNELS="${SDL_AUDIO_CHANNELS:-2}"

exec "$BIN" -r "$ROOT" --enc:"${BANANA_ENC:-gbk}" "$@"
