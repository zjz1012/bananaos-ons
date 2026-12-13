#!/bin/sh
# BananaOS ONS 单屏直跑（原生 kmsdrm）
#
# 就是别的 Linux 掌机上 ONS 端口的做法，没有任何中间层：
#   自己编一套**带 kmsdrm 的 SDL2** 静态链进引擎 → cd 进游戏目录 → exec 引擎
#
# 之前为什么不行：官方预编译的 onsyuri 里那份静态 SDL2 没编 kmsdrm，
# Debian/Ubuntu 的 libSDL2 也没编（实测 .so 里连 "kmsdrm" 字符串都没有），
# 所以 SDL 只能退到 dummy/offscreen —— 进程活着、有声音、永远全黑。
#
# 这个包里 ons/onsyuri 是自编版：SDL2 2.32 + kmsdrm 静态链进去，
# 运行时只需要设备自带 libEGL / libgbm / libdrm（Mesa，RetroArch 刚证明了它们在）。
#
# 单屏优先：只点亮 kmsdrm 报出来的第一块屏，不碰第二块。

case "$0" in
    */*) SCRIPT_DIR=$(cd "${0%/*}" 2>/dev/null && pwd) ;;
    *)   SCRIPT_DIR=$(pwd) ;;
esac
[ -n "$SCRIPT_DIR" ] || SCRIPT_DIR=$(pwd)

CARDLOG=/roms/ons-single.log
[ -w /roms ] || CARDLOG=/data/roms/ons-single.log
if ! { : >> "$CARDLOG"; } 2>/dev/null; then CARDLOG=/dev/null; fi
log() { { echo "$*" >> "$CARDLOG"; } 2>/dev/null; }

: 2>/dev/null > "$CARDLOG"
log "=== ONS 单屏 $(date 2>/dev/null) ==="
log "SCRIPT_DIR=$SCRIPT_DIR  pwd=$(pwd)"

# ---------------------------------------------------------------- 找引擎
ROOT=""
try_root() { if [ -z "$ROOT" ] && [ -f "$1/onsyuri" ]; then ROOT="$1"; fi; }
try_root "$SCRIPT_DIR/ons"
try_root "$SCRIPT_DIR"
try_root /data/ons
try_root /data/roms/ports/ons
try_root /roms/ports/ons
if [ -z "$ROOT" ]; then
    log "固定位置都没有 onsyuri，开始搜"
    for base in /roms /data; do
        [ -d "$base" ] || continue
        for f in $(find "$base" -maxdepth 5 -name onsyuri -type f 2>/dev/null | head -n 5); do
            log "  找到：$f"
            [ -z "$ROOT" ] && ROOT=$(dirname "$f")
        done
    done
fi
if [ -z "$ROOT" ]; then
    log "MISSING: 找不到 onsyuri"
    for d in /roms /data /data/ons /data/roms /data/roms/ports; do
        [ -d "$d" ] || { log "  [$d] 不存在"; continue; }
        log "  [$d]"; { ls -l "$d" 2>&1 | head -8; } | while read -r l; do log "    $l"; done
    done
    exit 1
fi
ENGINE="$ROOT/onsyuri"
chmod +x "$ENGINE" 2>/dev/null
log "ENGINE=$ENGINE  $(ls -l "$ENGINE" 2>/dev/null)"

# 自编版特征：fstat 一下 size，跟官方 3,795,296 不同；只记录，不做判据
log "  引擎大小 $(wc -c < "$ENGINE" 2>/dev/null)"

# ---------------------------------------------------------------- 挑游戏
GAME=""
[ -n "$1" ] && [ -d "$1" ] && GAME="$1"
if [ -z "$GAME" ]; then
    for c in "$ROOT/single-game.txt" /roms/ons/single-game.txt /data/roms/ons/single-game.txt; do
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
{ ls -1 "$GAME" 2>&1 | head -8; } | while read -r l; do log "    $l"; done

# ---------------------------------------------------------------- 起引擎
# ★ 只钉视频驱动，**不要**钉 SDL_RENDER_DRIVER：
#   kmsdrm 没有 CreateWindowFramebuffer，软件渲染器在它上面建不了窗口，
#   钉 software 等于直接把自己废掉。让 SDL 自己用 GLES2 渲染器。
SDL_VIDEODRIVER=kmsdrm
export SDL_VIDEODRIVER
unset SDL_RENDER_DRIVER SDL_FRAMEBUFFER_ACCELERATION
log "SDL_VIDEODRIVER=$SDL_VIDEODRIVER（单屏，只点第一块屏）"

cd "$GAME" || { log "MISSING: 进不去 $GAME"; exit 1; }

before=$(wc -c < "$CARDLOG" 2>/dev/null || echo 0)
log "exec: $ENGINE --enc:gbk --root \"$GAME\""
"$ENGINE" --enc:gbk --root "$GAME" >> "$CARDLOG" 2>&1
rc=$?
tail -c "+$((before + 1))" "$CARDLOG" 2>/dev/null | grep -q 'Usage:' && {
    log "  这组参数被拒（打印了 Usage），换下一组"
    before=$(wc -c < "$CARDLOG" 2>/dev/null || echo 0)
    log "exec: $ENGINE --root \"$GAME\" --enc:gbk"
    "$ENGINE" --root "$GAME" --enc:gbk >> "$CARDLOG" 2>&1
    rc=$?
}
log "engine exit rc=$rc"
log "=== 完 ==="
sleep 2
exit $rc
