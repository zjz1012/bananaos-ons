#!/bin/sh
# BananaOS ONS 自检 —— 专门用来把「黑屏」拆成两种情况
#
# 症状是「进去有声音、全黑」时，可能性只剩三档，这个脚本一次跑完就能分开：
#   A. 官方引擎在这台设备上压根没能上屏（SDL/DRM 层）→ 试验 A 也黑
#   B. 引擎能上屏，是游戏内容/编码的问题（首帧黑、图没拷全）→ 试验 A 有字，试验 B 黑
#   C. 引擎能上屏，是我们的 ons-ui 交还 DRM 的动作有问题 → A、B 都有画面
#
# 两段试验都**不经过 ons-ui**，直接跑 onsyuri，避免把启动器的嫌疑混进来。

case "$0" in
    */*) SCRIPT_DIR=$(cd "${0%/*}" 2>/dev/null && pwd) ;;
    *)   SCRIPT_DIR=$(pwd) ;;
esac
[ -n "$SCRIPT_DIR" ] || SCRIPT_DIR=$(pwd)

CARDLOG=/roms/ons-selftest.log
[ -w /roms ] || CARDLOG=/data/roms/ons-selftest.log
# sh 的重定向打不开时命令根本不会执行、rc 直接是 1 —— 先硬校验再写
if ! { : >> "$CARDLOG"; } 2>/dev/null; then CARDLOG=/dev/null; fi
log() { { echo "$*" >> "$CARDLOG"; } 2>/dev/null; }

log "=== ONS 自检 $(date 2>/dev/null) ==="
[ -s "$CARDLOG" ] || true

ONS_ROOT=""
try_root() { if [ -z "$ONS_ROOT" ] && [ -f "$1/onsyuri" ]; then ONS_ROOT="$1"; fi; }
try_root /data/ons
try_root "$SCRIPT_DIR/ons"
try_root /roms/ports/ons
try_root /data/roms/ports/ons
try_root "$SCRIPT_DIR"
[ -z "$ONS_ROOT" ] && try_root /roms/ons
if [ -z "$ONS_ROOT" ]; then
    # 这台机器 /roms 和 /data/roms 不一定是同一处，猜错就白上机一轮 → 直接搜
    log "固定位置都没有 onsyuri（脚本目录 $SCRIPT_DIR，pwd $(pwd)），开始搜"
    for base in /roms /data /tmp /mnt; do
        [ -d "$base" ] || continue
        for f in $(find "$base" -maxdepth 5 -name onsyuri -type f 2>/dev/null | head -n 5); do
            log "  找到：$f"
            [ -z "$ONS_ROOT" ] && ONS_ROOT=$(dirname "$f")
        done
    done
fi

if [ -z "$ONS_ROOT" ]; then
    log "MISSING: 找不到 onsyuri（和 ONS模拟器.sh 放在一起即可）"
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
log "ENGINE=$ENGINE"
{ ls -l "$ENGINE" 2>&1; } | while read -r l; do log "  $l"; done

log "--- 显示设备实况 ---"
{ ls -l /dev/dri 2>&1; } | while read -r l; do log "  $l"; done
for s in /sys/class/drm/card*/status; do
    [ -f "$s" ] || continue
    log "  $s = $(cat "$s" 2>/dev/null)"
done

# ---------------------------------------------------------------- 试验 A
# 剧本纯 ASCII：不碰编码，只回答「引擎能不能把像素送上去」。
SEL="$ONS_ROOT/selftest"
mkdir -p "$SEL" 2>/dev/null
{
    echo '*define'
    echo 'game'
    echo '*start'
    i=0
    while [ $i -lt 12 ]; do
        echo "SELFTEST LINE $i -- if you can read this, ONS video is OK"
        i=$((i + 1))
    done
    echo 'wait 15000'
    echo 'end'
} > "$SEL/0.txt"
[ -f "$SEL/default.ttf" ] || cp "$ONS_ROOT/assets/fusion-pixel-12px-proportional-zh_hans.ttf" \
                              "$SEL/default.ttf" 2>/dev/null
log "--- 试验 A：引擎独占屏幕跑自检剧本（应该看得见上面那些英文行）---"
( cd "$SEL" && SDL_VIDEODRIVER=kmsdrm SDL_RENDER_DRIVER=software \
    SDL_FRAMEBUFFER_ACCELERATION=0 "$ENGINE" > "$SEL/a.log" 2>&1 )
arc=$?
log "  试验 A exit=$arc"
[ -s "$SEL/a.log" ] && { tail -n 25 "$SEL/a.log" 2>/dev/null | while read -r l; do log "  A| $l"; done; }

# ---------------------------------------------------------------- 试验 B
# 真实游戏，同样不过 UI。跑 12 秒就收，看它有没有画面。
GAME=""
for base in /roms /data; do
    [ -d "$base" ] || continue
    for m in $(find "$base" -maxdepth 4 \( -name nscript.dat -o -name 0.txt -o -name 00.txt \) \
               -type f 2>/dev/null | head -n 20); do
        d=$(dirname "$m")
        case "$d" in */selftest) continue ;; esac
        [ -z "$GAME" ] && GAME="$d"
        log "  候选：$d（$m）"
    done
done
if [ -n "$GAME" ]; then
    log "--- 试验 B：引擎独占屏幕直接跑游戏 $GAME（12 秒后自动收）---"
    ( cd "$GAME" && SDL_VIDEODRIVER=kmsdrm SDL_RENDER_DRIVER=software \
        SDL_FRAMEBUFFER_ACCELERATION=0 "$ENGINE" --enc:gbk --root "$GAME" \
        > "$SEL/b.log" 2>&1 ) &
    BPID=$!
    sleep 12
    kill $BPID 2>/dev/null
    wait $BPID 2>/dev/null
    log "  试验 B 已停止"
    [ -s "$SEL/b.log" ] && { head -n 25 "$SEL/b.log" 2>/dev/null | while read -r l; do log "  B| $l"; done; }
else
    log "试验 B 跳过：/roms/ons 下没找到 0.txt / nscript.dat"
fi

log "--- 怎么读这份日志 ---"
log "  A 看得见英文行  → 引擎上屏没问题，黑屏是游戏内容/编码的事"
log "  A 也全黑        → 引擎的 SDL/DRM 在这台机器上没跑起来（看 A 里的 SDL 报错）"
log "  A、B 都有画面   → 是 ons-ui 交还 DRM 的时机有问题"
log "日志：$CARDLOG"
exit 0
