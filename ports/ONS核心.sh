#!/bin/sh
# BananaOS ONS（RetroArch 核心版）
#
# 为什么走这条路：
#   上游 OnscripterYuri 自带的 SDL2 在这台机器上一个可用的视频后端都没有
#   （kmsdrm / fbcon / fbdev / x11 / wayland 全部 "not available"，
#     只有 dummy 和 offscreen 能"起来" —— 那就是有声音、全黑）。
#   而 BananaOS 本身就是 RetroArch，显示/按键/音频全由 RetroArch 负责。
#   所以这里不碰任何显示后端，只把上游的 libretro 核心交给 RetroArch。
#
# 用法：进 Ports 点「ONS核心」。选游戏规则同 ONS直跑：
#   1. 命令行给路径  2. <ons目录>/core-game.txt 写一行目录名  3. 自动找剧本

case "$0" in
    */*) SCRIPT_DIR=$(cd "${0%/*}" 2>/dev/null && pwd) ;;
    *)   SCRIPT_DIR=$(pwd) ;;
esac
[ -n "$SCRIPT_DIR" ] || SCRIPT_DIR=$(pwd)

CARDLOG=/roms/ons-core.log
[ -w /roms ] || CARDLOG=/data/roms/ons-core.log
if ! { : >> "$CARDLOG"; } 2>/dev/null; then CARDLOG=/dev/null; fi
log() { { echo "$*" >> "$CARDLOG"; } 2>/dev/null; }

: 2>/dev/null > "$CARDLOG"
log "=== ONS 核心版 $(date 2>/dev/null) ==="
log "SCRIPT_DIR=$SCRIPT_DIR  pwd=$(pwd)"

# ---------------------------------------------------------------- 找核心
CORE=""
try_core() { if [ -z "$CORE" ] && [ -f "$1" ]; then CORE="$1"; fi; }
try_core "$SCRIPT_DIR/ons/onsyuri_libretro.so"
try_core "$SCRIPT_DIR/onsyuri_libretro.so"
try_core /data/ons/onsyuri_libretro.so
try_core /roms/ports/ons/onsyuri_libretro.so
try_core /data/roms/ports/ons/onsyuri_libretro.so
if [ -z "$CORE" ]; then
    log "固定位置都没有核心，开始搜"
    for base in /roms /data; do
        [ -d "$base" ] || continue
        for f in $(find "$base" -maxdepth 5 -name 'onsyuri_libretro*.so' -type f 2>/dev/null | head -n 5); do
            log "  找到：$f"
            [ -z "$CORE" ] && CORE="$f"
        done
    done
fi
if [ -z "$CORE" ]; then
    log "MISSING: 找不到 onsyuri_libretro.so（要和本脚本一起放进 ons 目录）"
    exit 1
fi
log "CORE=$CORE  $(ls -l "$CORE" 2>/dev/null)"

# ---------------------------------------------------------------- 找 RetroArch
RA=""
for p in /usr/bin/retroarch /usr/local/bin/retroarch /data/banana/retroarch/retroarch; do
    [ -z "$RA" ] && [ -x "$p" ] && RA="$p"
done
if [ -z "$RA" ]; then
    log "MISSING: 找不到 retroarch"
    for d in /usr/bin /usr/local/bin /data/banana; do
        [ -d "$d" ] || continue
        { ls -l "$d" 2>&1 | grep -i retro | head -5; } | while read -r l; do log "  $l"; done
    done
    exit 1
fi
log "RETROARCH=$RA"

# 沿用设备上已有的配置（视频驱动、按键映射、音频都靠它，不要自己造）
RACFG=""
for c in /data/retroarch/retroarch.cfg /roms/retroarch/retroarch.cfg \
         /data/banana/retroarch/retroarch.cfg "$HOME/.config/retroarch/retroarch.cfg"; do
    [ -z "$RACFG" ] && [ -f "$c" ] && RACFG="$c"
done
log "配置=$([ -n "$RACFG" ] && echo "$RACFG" || echo "（没有现成的，用 RetroArch 默认）")"

# ---------------------------------------------------------------- 挑游戏
GAME=""
[ -n "$1" ] && [ -d "$1" ] && GAME="$1"
if [ -z "$GAME" ]; then
    for c in "$(dirname "$CORE")/core-game.txt" /roms/ons/core-game.txt /data/roms/ons/core-game.txt; do
        [ -f "$c" ] || continue
        N=$(head -n 1 "$c" 2>/dev/null | tr -d '\r\n')
        for d in "/roms/ons/$N" "/data/roms/ons/$N"; do
            [ -d "$d" ] && GAME="$d"
        done
    done
fi
if [ -z "$GAME" ]; then
    for base in /roms /data; do
        [ -d "$base" ] || continue
        for m in $(find "$base" -maxdepth 4 \( -name nscript.dat -o -name 0.txt \) -type f 2>/dev/null | head -n 20); do
            d=$(dirname "$m")
            case "$d" in */selftest) continue ;; esac
            log "  候选：$d（$m）"
            [ -z "$GAME" ] && GAME="$d"
        done
    done
fi
if [ -z "$GAME" ]; then log "MISSING: 没找到游戏目录"; exit 1; fi
log "GAME=$GAME"

# 核心把 content 的所在目录当作游戏根目录，所以给一个真实存在的文件；
# 目录本身在某些 RetroArch 版本上会被判成「不支持的内容」。
CONTENT=""
for f in 0.txt nscript.dat 00.txt 0.utf; do
    [ -f "$GAME/$f" ] && { CONTENT="$GAME/$f"; break; }
done
[ -n "$CONTENT" ] || CONTENT="$GAME"
log "CONTENT=$CONTENT"

# ---------------------------------------------------------------- 起 RetroArch
# 只加最小覆盖：退出游戏就退 RetroArch，不要落回菜单让人以为卡住。
OVER=/tmp/ons-core-override.cfg
{
    echo 'quit_on_close_content = "true"'
    echo 'video_fullscreen = "true"'
} > "$OVER" 2>/dev/null

set -- --verbose -L "$CORE" --appendconfig "$OVER" "$CONTENT"
[ -n "$RACFG" ] && set -- --config "$RACFG" "$@"
log "exec: $RA $*"
"$RA" "$@" >> "$CARDLOG" 2>&1
rc=$?
log "retroarch exit rc=$rc"
sleep 1
exit $rc
