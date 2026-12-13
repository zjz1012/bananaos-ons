#!/bin/sh
# BananaOS ONS 模拟器入口
# 放置位置：TF 卡 roms/ports/ONS模拟器.sh
#
# 四个必须注意的点：
#  1. 从电脑拷进来的文件不带可执行位（FAT/exFAT 没有 unix 权限位），所以先 chmod。
#     pinyin-loader 的 toggle.sh 也是这么干的：chmod +x "$BIN" || true
#  2. 不用 exec —— 要留住 ons-ui 的退出码，闪退时才能看到它退在几。
#  3. 日志同时写两份：一份在 /data（程序自己看），一份在卡根目录。
#     后者在 TF 卡上，拔卡插电脑就能读 —— /data 在 Windows 上是看不到的。
#  4. 二进制里写死了 /data/ons/... 这一串路径，所以 ons/ 必须落在 /data 根目录。
#     但用户十有八九是把 zip 直接解进 roms/ports、变成 ports/ons/，这里自己找、
#     自己建软链修好，不让它变成一次无效上机。

# ---------------------------------------------------------------- 脚本位置
case "$0" in
    */*) SCRIPT_DIR=$(cd "${0%/*}" 2>/dev/null && pwd) ;;
    *)   SCRIPT_DIR=$(pwd) ;;
esac
[ -n "$SCRIPT_DIR" ] || SCRIPT_DIR=$(pwd)

LOG=/data/ons/launch.log
# 卡根目录：拔卡插电脑直接能看到，这是唯一可靠的回报通道
CARDLOG=/roms/ons-launch.log
[ -w /roms ] || CARDLOG=/data/roms/ons-launch.log

# 修目录阶段只能写卡日志：那时 /data/ons 可能还不存在，
# 而且绝不能往 /data/ons 里先写文件，否则"空目录"判据就废了。
logc() { { echo "$*" >> "$CARDLOG"; } 2>/dev/null; }
log()  { { echo "$*" >> "$LOG"; } 2>/dev/null; logc "$*"; }

: 2>/dev/null > "$CARDLOG"
logc "=== $(date 2>/dev/null) ==="
logc "user=$(id -un 2>/dev/null) pwd=$(pwd 2>/dev/null) dir=$SCRIPT_DIR"

# ---------------------------------------------------------------- 找 ons 目录
# 按可能性排序：标准位置 → 误解进 ports → 其它常见位置 → 平铺
ONS_ROOT=""
try_root() {
    if [ -z "$ONS_ROOT" ] && [ -f "$1/ons-ui" ]; then ONS_ROOT="$1"; fi
}
try_root /data/ons
try_root "$SCRIPT_DIR/ons"
try_root /roms/ports/ons
try_root /data/roms/ports/ons
try_root "$SCRIPT_DIR"
[ -z "$ONS_ROOT" ] && try_root /roms/ons

if [ -n "$ONS_ROOT" ] && [ "$ONS_ROOT" != "/data/ons" ]; then
    logc "ons 目录在 $ONS_ROOT（不是标准位置 /data/ons），尝试修好"
    # 二进制写死 /data/ons/xxx，让这个路径指到真正的位置
    fixed=no
    [ -L /data/ons ] && rm -f /data/ons 2>/dev/null   # 只删软链，不碰真实目录
    if [ ! -e /data/ons ]; then
        mkdir -p /data 2>/dev/null
        ln -s "$ONS_ROOT" /data/ons 2>/dev/null && fixed=symlink
    fi
    # 上次运行可能留下一个空目录，空就换成软链
    if [ "$fixed" = no ] && [ -d /data/ons ] && [ -z "$(ls -A /data/ons 2>/dev/null)" ]; then
        rmdir /data/ons 2>/dev/null && ln -s "$ONS_ROOT" /data/ons 2>/dev/null && fixed=symlink
    fi
    # 最后手段：/data/ons 里已经有东西，软链建不了就 bind 上去
    if [ "$fixed" = no ] && command -v mount >/dev/null 2>&1; then
        mkdir -p /data/ons 2>/dev/null
        mount --bind "$ONS_ROOT" /data/ons 2>/dev/null && fixed=bind
    fi
    if [ "$fixed" != no ]; then
        logc "  已修好（$fixed）：/data/ons -> $ONS_ROOT"
    else
        logc "  没能修好（/data/ons 已被占用），仍直接用 $ONS_ROOT 启动"
        logc "  注意：字体/设置/日志可能写不进去，界面可能报找不到字体"
    fi
fi

UI=${ONS_ROOT:-/data/ons}/ons-ui
ENGINE=${ONS_ROOT:-/data/ons}/onsyuri
ASSET_ROOT=${ONS_ROOT:-/data/ons}

log "--- 基本检查 ---"
log "UI=$UI  exists=$([ -f "$UI" ] && echo yes || echo NO)"
log "ENGINE=$ENGINE  exists=$([ -f "$ENGINE" ] && echo yes || echo NO)"
log "FONT=$([ -f "$ASSET_ROOT/assets/fusion-pixel-12px-proportional-zh_hans.ttf" ] && echo yes || echo NO)"

chmod +x "$UI" "$ENGINE" 2>/dev/null

# 文件权限和架构一眼能看出来，省一轮来回
{ ls -l "$UI" "$ENGINE" 2>&1; } | while read -r l; do log "  $l"; done

if [ ! -f "$UI" ]; then
    log "MISSING: $UI"
    log "--- 目录实况（用来定位到底解压到哪了）---"
    for d in /data /data/ons /data/roms /data/roms/ports "$SCRIPT_DIR" /roms /roms/ports; do
        log "  [$d]"
        { ls -l "$d" 2>&1; } | head -25 | while read -r l; do log "    $l"; done
    done
    log ""
    log "放法：TF 卡数据分区根目录下要有 ons/ 这个文件夹，里面是 ons-ui / onsyuri / assets/"
    log "  正确：/data/ons/ons-ui"
    log "  错误：/data/ons/ons/ons-ui   /data/roms/ports/ons/ons-ui"
    exit 1
fi

# 引擎输出单独落一份，界面闪退时能分开看是界面挂了还是引擎挂了
"$UI" >> "$LOG" 2>&1
rc=$?
log "ons-ui exit rc=$rc"
# 把启动器自己的日志也抄到卡上，闪退原因就在里面
if [ -f /data/ons/ui.log ]; then
    log "--- ons-ui.log ---"
    tail -60 /data/ons/ui.log 2>/dev/null | while read -r l; do log "  $l"; done
fi
exit $rc
