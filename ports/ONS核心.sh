#!/bin/sh
# BananaOS ONS（RetroArch + 别人的成品核心）
#
# ★ 这一版不编任何东西：核心直接用 ArkOS（christianhaitian/rk3566_core_builds）
#   编好的 aarch64 版，由 weimingtom/onscripter-libretro_fork 的 out_bin 收集发布：
#     out_bin/arkos_aarch64_not_by_me/onsyuri_libretro_20251207.so
#   掌机上 ONS 本来就是这么跑的 —— Batocera/ROCKNIX 的端口脚本就是
#   从 /usr/lib/libretro 里拷 onscripter_libretro.so 再起 RetroArch。
#
# 包里两个核心：
#   ons/onsyuri_libretro.so            ArkOS 成品（首选，需要 libstdc++）
#   ons/onsyuri_libretro_fallback.so   我这边的备份（libstdc++ 已静态链进去，
#                                      设备上万一没有 libstdc++.so.6 就用它）
#
# 用法：进 Ports 点「ONS核心」。选游戏：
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

# ---------------------------------------------------------------- 找核心目录
D=""
for d in "$SCRIPT_DIR/ons" "$SCRIPT_DIR" /data/ons /data/roms/ports/ons /roms/ports/ons; do
    [ -z "$D" ] && [ -f "$d/onsyuri_libretro.so" ] && D="$d"
done
if [ -z "$D" ]; then
    for base in /roms /data; do
        [ -d "$base" ] || continue
        for f in $(find "$base" -maxdepth 5 -name 'onsyuri_libretro*.so' -type f 2>/dev/null | head -n 5); do
            [ -z "$D" ] && D=$(dirname "$f")
        done
    done
fi
if [ -z "$D" ]; then log "MISSING: 找不到 onsyuri_libretro*.so"; exit 1; fi
log "核心目录=$D"

# ---------------------------------------------------------------- 选核心
# ArkOS 那个成品依赖 libstdc++.so.6 / libgcc_s.so.1。设备上有没有，先看清楚：
# 有就用成品（它才是"别人的版本"），没有就用静态链好的备份，别硬上。
LIBCXX=""
for p in /usr/lib/libstdc++.so.6 /lib/libstdc++.so.6 /usr/lib/aarch64-linux-gnu/libstdc++.so.6; do
    [ -f "$p" ] && LIBCXX="$p"
done
[ -z "$LIBCXX" ] && LIBCXX=$(find /usr/lib /lib -maxdepth 3 -name 'libstdc++.so.6*' 2>/dev/null | head -n 1)
log "libstdc++=$([ -n "$LIBCXX" ] && echo "$LIBCXX" || echo 没有)"

CORE="$D/onsyuri_libretro.so"
if [ -z "$LIBCXX" ] && [ -f "$D/onsyuri_libretro_fallback.so" ]; then
    CORE="$D/onsyuri_libretro_fallback.so"
    log "设备没有 libstdc++，改用静态链好的备份核心"
fi
[ -f "$CORE" ] || { log "MISSING: 没有可用的核心"; exit 1; }
log "CORE=$CORE  $(ls -l "$CORE" 2>/dev/null)"

# ---------------------------------------------------------------- 找 RetroArch
RA=""
for p in /usr/bin/retroarch /usr/local/bin/retroarch /data/banana/retroarch/retroarch; do
    [ -z "$RA" ] && [ -x "$p" ] && RA="$p"
done
[ -z "$RA" ] && { log "MISSING: 找不到 retroarch"; exit 1; }
log "RETROARCH=$RA"

RACFG=""
for c in /data/home/.config/retroarch/retroarch.cfg /data/retroarch/retroarch.cfg \
         /roms/retroarch/retroarch.cfg /data/banana/retroarch/retroarch.cfg \
         "$HOME/.config/retroarch/retroarch.cfg"; do
    [ -z "$RACFG" ] && [ -f "$c" ] && RACFG="$c"
done
log "配置=$([ -n "$RACFG" ] && echo "$RACFG" || echo （用默认）)"

# ---------------------------------------------------------------- 挑游戏
GAME=""
[ -n "$1" ] && [ -d "$1" ] && GAME="$1"
if [ -z "$GAME" ]; then
    for c in "$D/core-game.txt" /roms/ons/core-game.txt /data/roms/ons/core-game.txt; do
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
[ -z "$GAME" ] && { log "MISSING: 没找到游戏目录"; exit 1; }
CONTENT=""
for f in 0.txt nscript.dat 00.txt 0.utf; do
    [ -f "$GAME/$f" ] && { CONTENT="$GAME/$f"; break; }
done
[ -n "$CONTENT" ] || CONTENT="$GAME"
log "GAME=$GAME"
log "CONTENT=$CONTENT"

# ---------------------------------------------------------------- 起 RetroArch
CFG=/tmp/ons-core-cfg.cfg
printf '%s\n' 'quit_on_close_content = "true"' 'video_fullscreen = "true"' > "$CFG"
setcfg=""
[ -n "$RACFG" ] && setcfg="--config $RACFG"

log ""
log "exec: $RA -L $CORE $CONTENT"
t0=$(date +%s 2>/dev/null || echo 0)
"$RA" $setcfg --verbose -L "$CORE" --appendconfig "$CFG" "$CONTENT" >> "$CARDLOG" 2>&1
rc=$?
t1=$(date +%s 2>/dev/null || echo 0)
dur=$((t1 - t0))
log "retroarch exit rc=$rc，跑了 ${dur}s"

# 秒退（<8 秒）说明没跑起来：通常是"另一块屏"或核心加载失败。
# 只在失败时自动换一次输出口，正常玩不会多跑一遍。
if [ "$rc" != "0" ] && [ "$dur" -lt 8 ]; then
    log "  ↳ 秒退，换 video_monitor_index=1 再试一次（双屏机器画面可能在另一块屏）"
    printf '%s\n' 'quit_on_close_content = "true"' 'video_fullscreen = "true"' \
                  'video_monitor_index = "1"' > "$CFG"
    log "exec: $RA -L $CORE $CONTENT （monitor=1）"
    "$RA" $setcfg --verbose -L "$CORE" --appendconfig "$CFG" "$CONTENT" >> "$CARDLOG" 2>&1
    log "retroarch exit rc=$?"
fi

log "=== 完 ==="
log "跑的时候屏幕有没有东西、有没有声音，一句话告诉我就行。"
sleep 1
exit 0
