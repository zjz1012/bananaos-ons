#!/bin/sh
# BananaOS ONS（RetroArch 核心版）
#
# 为什么走这条路：
#   官方 onsyuri 自带的 SDL2 在这台机器上一个视频后端都没有
#   （kmsdrm / fbcon / fbdev / x11 / wayland 全 "not available"，只有 dummy/offscreen
#    能"起来"）—— 那就是有声音、全黑。BananaOS 本身就是 RetroArch，
#   显示/按键/音频全交给 RetroArch，SDL 缺什么后端都无所谓。
#
# 这一版加了「三段试验」：实机上 RetroArch 的 GL/KMS 全都初始化成功了、
# 日志里也有 New FB，但屏幕是黑的。这时只有两种可能，光看日志区分不出来：
#   A. 核心在送黑帧    B. 核心在送正常帧，但输出端（哪块屏/哪个 connector）不对
# 所以一次跑三段，各有明确的日志标记：
#   试验1  RetroArch 自带菜单（不加载核心）→ 能看见菜单 = 显示链路是通的
#   试验2  游戏，默认输出                → 日志里有核心送帧的非黑像素比例
#   试验3  游戏，video_monitor_index=1   → 双屏机器画面可能跑到另一块屏
#
# 用法：进 Ports 点「ONS核心」。选游戏规则同 ONS直跑：
#   1. 命令行给路径  2. <核心目录>/core-game.txt 写一行目录名  3. 自动找剧本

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
if [ -z "$RA" ]; then log "MISSING: 找不到 retroarch"; exit 1; fi
log "RETROARCH=$RA"

RACFG=""
for c in /data/home/.config/retroarch/retroarch.cfg \
         /data/retroarch/retroarch.cfg /roms/retroarch/retroarch.cfg \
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

CONTENT=""
for f in 0.txt nscript.dat 00.txt 0.utf; do
    [ -f "$GAME/$f" ] && { CONTENT="$GAME/$f"; break; }
done
[ -n "$CONTENT" ] || CONTENT="$GAME"
log "GAME=$GAME"
log "CONTENT=$CONTENT"

# ---------------------------------------------------------------- 三段试验
# 核心那边由 ONS_CORE_STATS 每 30 帧往 stderr 写一行非黑像素比例；
# RetroArch 会把核心的 stderr 抄进本日志，所以这里只负责把三段分清楚。
PASS1=10
PASS2=15
PASS3=15

CFG1=/tmp/ons-core-cfg1.cfg
CFG2=/tmp/ons-core-cfg2.cfg
printf '%s\n' 'quit_on_close_content = "true"' 'video_fullscreen = "true"' > "$CFG1"
printf '%s\n' 'quit_on_close_content = "true"' 'video_fullscreen = "true"' \
              'video_monitor_index = "1"' > "$CFG2"

setcfg=""
[ -n "$RACFG" ] && setcfg="--config $RACFG"

# 试验1：只开 RetroArch 菜单，不加载核心。
#   菜单都黑 → 问题在输出端，跟 ONS 核心无关，就别再折腾核心了。
log ""
log "===== 试验1：RetroArch 菜单（$PASS1 秒，不加载核心）====="
log "  屏幕现在应该有：RetroArch 自带菜单（黑底 + 一排图标/文字）"
timeout "$PASS1" "$RA" $setcfg --verbose >> "$CARDLOG" 2>&1
log "  试验1 结束 rc=$?"

# 试验2：游戏，默认输出
log ""
log "===== 试验2：游戏，默认输出（$PASS2 秒）====="
log "  屏幕现在应该有：游戏画面（开场/标题）"
log "  exec: $RA -L $CORE $CONTENT"
ONS_CORE_STATS=1 timeout "$PASS2" "$RA" $setcfg --verbose \
    -L "$CORE" --appendconfig "$CFG1" "$CONTENT" >> "$CARDLOG" 2>&1
log "  试验2 结束 rc=$?"

# 试验3：游戏，强制第二块屏（双屏机器）
log ""
log "===== 试验3：游戏，video_monitor_index=1（$PASS3 秒）====="
log "  屏幕现在应该有：同上，但输出到第二块屏"
ONS_CORE_STATS=1 timeout "$PASS3" "$RA" $setcfg --verbose \
    -L "$CORE" --appendconfig "$CFG2" "$CONTENT" >> "$CARDLOG" 2>&1
log "  试验3 结束 rc=$?"

log ""
log "=== 完 ==="
log "把本日志发回来，并说一句：试验1/2/3 里哪几段屏幕上真有东西。"
log "日志里 [core-stats] 是核心实际送出的帧（非黑像素 0% = 核心自己在送黑屏）。"
sleep 2
exit 0
