#!/bin/sh
# BananaOS ONS 直跑 —— 照搬开源掌机（ArkOS / muOS / PortMaster）端口的最简做法：
# 入口脚本只做两件事，**不进任何自绘界面、不碰 DRM**，然后 exec 引擎。
#
#   cd 进游戏目录 → exec onsyuri
#
# 别人的 ONS 端口就是这么起的：谁在系统前面占着屏幕，系统退出时已经交还，
# 引擎自己用 SDL 的 kmsdrm 拿屏。我们之前多塞了一个自绘 UI 在中间，
# 「UI 建 fb → 交还 master → 子进程再抢回来」这一来一回，就是黑屏的来源。
#
# 选游戏（没有界面，所以按顺序定）：
#   1. 命令行给路径：  ONS直跑.sh /roms/ons/haison
#   2. /roms/ons/direct-game.txt 里写一行目录名（想指定就建这个文件）
#   3. /roms/ons 下只有一个游戏目录时，直接用那个
#   4. 有多个又没指定：按名字排序取第一个，并把清单写进日志

case "$0" in
    */*) SCRIPT_DIR=$(cd "${0%/*}" 2>/dev/null && pwd) ;;
    *)   SCRIPT_DIR=$(pwd) ;;
esac
[ -n "$SCRIPT_DIR" ] || SCRIPT_DIR=$(pwd)

CARDLOG=/roms/ons-direct.log
[ -w /roms ] || CARDLOG=/data/roms/ons-direct.log
if ! { : >> "$CARDLOG"; } 2>/dev/null; then CARDLOG=/dev/null; fi
log() { { echo "$*" >> "$CARDLOG"; } 2>/dev/null; }

: 2>/dev/null > "$CARDLOG"
log "=== ONS 直跑 $(date 2>/dev/null) ==="

ONS_ROOT=""
try_root() { if [ -z "$ONS_ROOT" ] && [ -f "$1/onsyuri" ]; then ONS_ROOT="$1"; fi; }
try_root /data/ons
try_root "$SCRIPT_DIR/ons"
try_root /roms/ports/ons
try_root /data/roms/ports/ons
try_root "$SCRIPT_DIR"
[ -z "$ONS_ROOT" ] && try_root /roms/ons
# 老位置都空 → 直接搜。这台机器 /roms 和 /data/roms 不一定指同一个地方，
# 上一篇"猜路径"猜错一次就白上机一轮，所以宁可多搜几层。
if [ -z "$ONS_ROOT" ]; then
    log "固定位置都没有 onsyuri，开始搜（脚本目录 $SCRIPT_DIR，pwd $(pwd)）"
    for base in /roms /data /tmp /mnt; do
        [ -d "$base" ] || continue
        for f in $(find "$base" -maxdepth 5 -name onsyuri -type f 2>/dev/null | head -n 5); do
            log "  找到：$f"
            [ -z "$ONS_ROOT" ] && ONS_ROOT=$(dirname "$f")
        done
    done
fi
if [ -z "$ONS_ROOT" ]; then
    log "MISSING: 找不到 onsyuri"
    for d in /roms /roms/ports /data /data/ons /data/roms /data/roms/ports; do
        [ -d "$d" ] || { log "  [$d] 不存在"; continue; }
        log "  [$d]"
        { ls -l "$d" 2>&1 | head -10; } | while read -r l; do log "    $l"; done
    done
    exit 1
fi
ENGINE="$ONS_ROOT/onsyuri"
chmod +x "$ENGINE" 2>/dev/null
log "ONS_ROOT=$ONS_ROOT"

# ---------------------------------------------------------------- 挑游戏
GAME=""
[ -n "$1" ] && [ -d "$1" ] && GAME="$1"
for c in /roms/ons/direct-game.txt /data/roms/ons/direct-game.txt "$ONS_ROOT/direct-game.txt"; do
    [ -z "$GAME" ] && [ -f "$c" ] || continue
    N=$(head -n 1 "$c" 2>/dev/null | tr -d '\r\n')
    for d in "/roms/ons/$N" "/data/roms/ons/$N"; do
        [ -d "$d" ] && GAME="$d"
    done
done
if [ -z "$GAME" ]; then
    # 别猜目录名：直接找剧本标记文件，找到哪个就是哪个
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
if [ -z "$GAME" ]; then log "MISSING: /roms/ons 下没有游戏目录"; exit 1; fi

ENC=gbk
log "GAME=$GAME  ENC=$ENC"
cd "$GAME" || { log "MISSING: 进不去 $GAME"; exit 1; }
{ ls -1 2>&1 | head -8; } | while read -r l; do log "    $l"; done

# ---------------------------------------------------------------- 起引擎
# 显示：钉 kmsdrm + 软件渲染。这台机器没有 X/Wayland，SDL 自动探测失败时会
# 静默退到 dummy（有声音、全黑），所以必须钉死，让它要么真上屏要么明确报错。
# 音频：不动（现在声音是好的，别去碰）。
SDL_VIDEODRIVER=kmsdrm
SDL_RENDER_DRIVER=software
SDL_FRAMEBUFFER_ACCELERATION=0
export SDL_VIDEODRIVER SDL_RENDER_DRIVER SDL_FRAMEBUFFER_ACCELERATION

log "（引擎退出后脚本会停 2 秒再回 Ports）"

# 参数组合按上游实际接受的写法排：onsyuri 不认裸目录，必须 --root。
# 写错时它会打印 Usage 然后 **退出码 0** —— 以前"秒退"就是这么来的，
# 所以判据是日志里有没有 Usage:，不是退出码。
run_engine() {
    before=$(wc -c < "$CARDLOG" 2>/dev/null || echo 0)
    log "exec: $ENGINE $*"
    "$ENGINE" "$@" >> "$CARDLOG" 2>&1
    rc=$?
    tail -c "+$((before + 1))" "$CARDLOG" 2>/dev/null | grep -q 'Usage:' && return 99
    return $rc
}

rc=99
run_engine --enc:"$ENC" --root "$GAME" && rc=0 || rc=$?
if [ "$rc" = 99 ]; then
    log "  这组参数被拒（打印了 Usage），换下一组"
    run_engine --root "$GAME" --enc:"$ENC" && rc=0 || rc=$?
fi
if [ "$rc" = 99 ]; then
    log "  还不行，只传 --root"
    run_engine --root "$GAME" && rc=0 || rc=$?
fi
if [ "$rc" = 99 ]; then
    log "FATAL: 三组参数都没被接受，看上面引擎原话"
    rc=1
fi
log "engine exit rc=$rc"
# 留一屏给别人看（没用 TTY 也最多停 2 秒）
sleep 2
exit $rc
