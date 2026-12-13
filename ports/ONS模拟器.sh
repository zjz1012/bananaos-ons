#!/bin/sh
# BananaOS ONS 模拟器入口
# 放置位置：TF 卡 roms/ports/ONS模拟器.sh
#
# 三个必须注意的点：
#  1. 从电脑拷进来的文件不带可执行位（FAT/exFAT 没有 unix 权限位），所以先 chmod。
#     pinyin-loader 的 toggle.sh 也是这么干的：chmod +x "$BIN" || true
#  2. 不用 exec —— 要留住 ons-ui 的退出码，闪退时才能看到它退在几。
#  3. 日志同时写两份：一份在 /data（程序自己看），一份在 roms/ports 下。
#     后者在 TF 卡上，拔卡插电脑就能读 —— /data 在 Windows 上是看不到的。

UI=/data/ons/ons-ui
ENGINE=/data/ons/onsyuri
LOG=/data/ons/launch.log
# 卡根目录：拔卡插电脑直接能看到，这是唯一可靠的回报通道
CARDLOG=/roms/ons-launch.log

mkdir -p /data/ons 2>/dev/null || { LOG=/tmp/ons-launch.log; }

log() {
    echo "$*" >> "$LOG"   2>/dev/null
    echo "$*" >> "$CARDLOG" 2>/dev/null
}

: 2>/dev/null > "$CARDLOG"
log "=== $(date 2>/dev/null) ==="
log "user=$(id -un 2>/dev/null) pwd=$(pwd 2>/dev/null)"
log "--- 基本检查 ---"
log "UI=$UI  exists=$([ -f "$UI" ] && echo yes || echo NO)"

chmod +x "$UI" "$ENGINE" 2>/dev/null

# 文件权限和架构一眼能看出来，省一轮来回
ls -l "$UI" "$ENGINE" 2>&1 | while read -r l; do log "  $l"; done

if [ ! -f "$UI" ]; then
    log "MISSING: $UI"
    log "  放法：TF 卡数据分区根目录下要有 ons/ 这个文件夹，里面是 ons-ui / onsyuri / assets/"
    log "  即路径必须是 /data/ons/ons-ui，不能是 /data/ons/ons/ons-ui"
    exit 1
fi

"$UI" >> "$LOG" 2>&1
rc=$?
log "ons-ui exit rc=$rc"
# 把启动器自己的日志也抄到卡上，闪退原因就在里面
if [ -f /data/ons/ui.log ]; then
    log "--- ons-ui.log ---"
    tail -60 /data/ons/ui.log 2>/dev/null | while read -r l; do log "  $l"; done
fi
exit $rc
