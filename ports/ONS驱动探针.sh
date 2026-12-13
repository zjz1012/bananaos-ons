#!/bin/sh
# BananaOS ONS 视频驱动探针
#
# 现场已经确认：官方 onsyuri 里的静态 SDL2 **没有编进 kmsdrm**
#   Couldn't initialize SDL: kmsdrm not available
# 这台机器的画面不走 X11/Wayland，SDL 自动探测失败后静默落到 dummy，
# 于是「有声音、全黑」。现在要一次问清楚三件事，别再一轮轮试：
#   1. 这份 SDL 到底带哪些视频驱动（逐个 SDL_VIDEODRIVER 试）
#   2. 系统里有没有 /dev/fb0（有的话 fbcon 这条路能直接出画面）
#   3. 系统里有没有现成的 libSDL2 / freetype（决定要不要自己编引擎）
#
# 每个驱动跑 6 秒自检剧本：**看得见两行英文的那个驱动，就是能用的那个**。

case "$0" in
    */*) SCRIPT_DIR=$(cd "${0%/*}" 2>/dev/null && pwd) ;;
    *)   SCRIPT_DIR=$(pwd) ;;
esac
[ -n "$SCRIPT_DIR" ] || SCRIPT_DIR=$(pwd)

CARDLOG=/roms/ons-probe.log
[ -w /roms ] || CARDLOG=/data/roms/ons-probe.log
if ! { : >> "$CARDLOG"; } 2>/dev/null; then CARDLOG=/dev/null; fi
log() { { echo "$*" >> "$CARDLOG"; } 2>/dev/null; }
: 2>/dev/null > "$CARDLOG"
log "=== ONS 驱动探针 $(date 2>/dev/null) ==="

ONS_ROOT=""
try_root() { if [ -z "$ONS_ROOT" ] && [ -f "$1/onsyuri" ]; then ONS_ROOT="$1"; fi; }
for d in /data/ons "$SCRIPT_DIR/ons" /roms/ports/ons /data/roms/ports/ons "$SCRIPT_DIR" /roms/ons; do
    try_root "$d"
done
if [ -z "$ONS_ROOT" ]; then
    for f in $(find /roms /data -maxdepth 5 -name onsyuri -type f 2>/dev/null | head -n 1); do
        ONS_ROOT=$(dirname "$f")
    done
fi
[ -z "$ONS_ROOT" ] && { log "MISSING: 找不到 onsyuri"; exit 1; }
ENGINE="$ONS_ROOT/onsyuri"
chmod +x "$ENGINE" 2>/dev/null
log "ENGINE=$ENGINE"

# ---------------------------------------------------------------- 系统实况
log "--- 设备 ---"
{ ls -l /dev/fb* /dev/dri/* 2>&1; } | while read -r l; do log "  $l"; done
[ -f /proc/fb ] && { log "  /proc/fb:"; { cat /proc/fb 2>&1; } | while read -r l; do log "    $l"; done; }
for s in /sys/class/drm/card*/status; do
    [ -f "$s" ] || continue
    log "  $s = $(cat "$s" 2>/dev/null)"
done
log "--- 系统库（决定要不要自己编引擎）---"
for d in /usr/lib /usr/lib/aarch64-linux-gnu /lib /lib/aarch64-linux-gnu; do
    [ -d "$d" ] || continue
    hits=$({ ls "$d" 2>/dev/null | grep -iE '^lib(SDL2|freetype|SDL2_(image|mixer|ttf))' ; } | tr '\n' ' ')
    [ -n "$hits" ] && log "  $d: $hits"
done
[ -z "$( { ls /usr/lib/*SDL2* /usr/lib/aarch64-linux-gnu/*SDL2* /lib/*SDL2* 2>/dev/null; } )" ] \
    && log "  （没找到任何 libSDL2 —— 说明引擎必须自带 SDL）"

# RetroArch 现状：这条路能走通的话，显示/按键/音频全部由它接管，
# SDL 视频后端缺什么就都无所谓了（上游自带 libretro 核心源码）。
log "--- RetroArch（第二方案要用到的信息）---"
for p in /usr/bin/retroarch /usr/local/bin/retroarch /data/banana/retroarch/retroarch; do
    [ -e "$p" ] && log "  程序：$p $(ls -l "$p" 2>/dev/null | awk '{print $1, $5}')"
done
for d in /data/retroarch /data/banana/retroarch ~/.config/retroarch /roms/retroarch /roms/ports/retroarch; do
    [ -d "$d" ] || continue
    log "  目录 [$d]"
    { ls -1 "$d" 2>&1 | head -12; } | while read -r l; do log "    $l"; done
done
for f in $(find /usr /data -maxdepth 5 -type d -name cores 2>/dev/null | head -n 5); do
    log "  cores 目录：$f"
    { ls -1 "$f" 2>&1 | head -8; } | while read -r l; do log "    $l"; done
done
log "  （有 cores 目录且可写 → 编一个 onsyuri_libretro.so 丢进去就能跑）"

# ---------------------------------------------------------------- 自检剧本
SEL="$ONS_ROOT/selftest"
mkdir -p "$SEL" 2>/dev/null
{
    echo '*define'
    echo 'game'
    echo '*start'
    i=0
    while [ $i -lt 6 ]; do
        echo "VIDEO OK with this driver -- line $i"
        i=$((i + 1))
    done
    echo 'wait 30000'
    echo 'end'
} > "$SEL/0.txt"
for t in /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf "$ONS_ROOT/assets/fusion-pixel-12px-proportional-zh_hans.ttf"; do
    [ -f "$t" ] && { cp "$t" "$SEL/default.ttf" 2>/dev/null; break; }
done

# ---------------------------------------------------------------- 逐个驱动试
log "--- 逐个驱动试（每个 6 秒；屏幕上出现英文行 = 这个驱动能用）---"
SUMMARY=""
for drv in kmsdrm fbcon fbdev offscreen dummy x11 wayland; do
    AL="$SEL/drv-$drv.log"
    ( cd "$SEL" && SDL_VIDEODRIVER="$drv" SDL_RENDER_DRIVER=software \
        SDL_FRAMEBUFFER_ACCELERATION=0 "$ENGINE" > "$AL" 2>&1 ) &
    P=$!
    sleep 6
    if kill -0 "$P" 2>/dev/null; then
        kill "$P" 2>/dev/null
        wait "$P" 2>/dev/null
        RES="起来了（活着跑满 6 秒）"
    else
        wait "$P" 2>/dev/null
        RC=$?
        if grep -q "Couldn't initialize SDL" "$AL" 2>/dev/null; then
            RES="SDL 初始化失败：$(grep -m1 "Couldn't initialize SDL" "$AL" | cut -c1-70)"
        else
            RES="退出 rc=$RC（不是 SDL 的错，见下）"
        fi
    fi
    log "  $drv → $RES"
    SUMMARY="$SUMMARY$drv: $RES
"
    { head -n 6 "$AL" 2>/dev/null; } | while read -r l; do log "      | $l"; done
done

log "--- 汇总 ---"
log "$SUMMARY"
log "--- 怎么读 ---"
log "  某个驱动写「起来了」→ 直跑脚本里把 SDL_VIDEODRIVER 换成它就行"
log "  全都在 SDL 初始化处失败 → 这份官方二进制没有可用的视频后端，必须自己编（或走 libretro）"
log "日志：$CARDLOG"
exit 0
