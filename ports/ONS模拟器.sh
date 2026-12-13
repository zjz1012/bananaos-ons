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

LOG=/data/ons/launch.log   # 找到 ons 目录后会改到它下面（那里一定可写）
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
        logc "  没建软链（/data/ons 已被别的东西占用）—— 不影响启动，"
        logc "  新版 ons-ui 以自己所在的目录为准，不再依赖 /data/ons"
        logc "  /data/ons 实况（下次一看就知道被什么占了）："
        { ls -ld /data/ons 2>&1; ls -la /data/ons 2>&1 | head -8; } | while read -r l; do
            logc "    $l"
        done
    fi
fi

# 日志优先写在 ons 自己的目录下：/data/ons 可能被别的东西占着，写不进去
[ -n "$ONS_ROOT" ] && [ -d "$ONS_ROOT" ] && LOG="$ONS_ROOT/launch.log"

# ★ 必须先验证这个路径真的能写。
#   sh 里 `"$UI" >> "$LOG"` 一旦打不开重定向，**命令根本不会被创建/执行**，
#   而且退出码直接变成 1 —— 表现就是「启动器闪退、日志零输出」，
#   实际上 UI 连进程都没起过。这个坑连踩三轮，所以这里是硬校验。
if ! { : >> "$LOG"; } 2>/dev/null; then
    LOG="$CARDLOG"
    LOGFALLBACK=yes
fi
if ! { : >> "$LOG"; } 2>/dev/null; then
    LOG=/dev/null
fi

UI=${ONS_ROOT:-/data/ons}/ons-ui
ENGINE=${ONS_ROOT:-/data/ons}/onsyuri
ASSET_ROOT=${ONS_ROOT:-/data/ons}

log "LOG=$LOG  CARDLOG=$CARDLOG"
log "--- 基本检查 ---"
log "UI=$UI  exists=$([ -f "$UI" ] && echo yes || echo NO)"
log "ENGINE=$ENGINE  exists=$([ -f "$ENGINE" ] && echo yes || echo NO)"
log "FONT=$([ -f "$ASSET_ROOT/assets/fusion-pixel-12px-proportional-zh_hans.ttf" ] && echo yes || echo NO)"

chmod +x "$UI" "$ENGINE" 2>/dev/null

# 游戏放没放、放对没放对，一次看全（闪退九成是这一步没做）
for d in /roms/ons /data/roms/ons "${ONS_ROOT:-/data/ons}/games"; do
    [ -d "$d" ] || { log "游戏目录 $d 不存在"; continue; }
    log "游戏目录 $d ："
    { ls -1 "$d" 2>&1 | head -12; } | while read -r l; do log "    $l"; done
done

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
# stderr 另外再接一份到卡日志：万一 ui.log 打不开，这里还有字可看
# 重定向单独做：万一失败，能明确写一句，而不是伪装成「启动器闪退」
log "启动 UI：$UI  $(date 2>/dev/null)"
{
    "$UI" >> "$LOG"
} 2>> "$CARDLOG"
rc=$?
log "UI 返回 rc=$rc  $(date 2>/dev/null)"
if [ "$rc" = 1 ] && [ ! -s "$LOG" ] && [ ! -f "${ONS_ROOT:-/data/ons}/ui.log" ]; then
    log "注意：rc=1 且没有任何输出 —— 大概率还是日志重定向没打开（LOG=$LOG）"
fi
log "ons-ui exit rc=$rc"
# 把启动器自己的日志也抄到卡上，闪退原因就在里面
for f in "${ONS_ROOT:-/data/ons}/ui.log" /data/ons/ui.log /tmp/ons-ui.log; do
    [ -f "$f" ] || continue
    log "--- ui.log ($f) ---"
    tail -n 80 "$f" 2>/dev/null | while read -r l; do log "  $l"; done
done
exit $rc
