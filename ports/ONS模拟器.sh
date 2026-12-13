#!/bin/sh
# BananaOS ONS 模拟器入口
# 放置位置：TF 卡 roms/ports/ONS模拟器.sh
#
# 两个必须注意的点：
#  1. 从电脑拷进来的文件不带可执行位（FAT/exFAT 没有 unix 权限位），所以先 chmod。
#     pinyin-loader 的 toggle.sh 也是这么干的：chmod +x "$BIN" || true
#  2. 这里不用 exec —— 要留住 ons-ui 的退出码，闪退时才能看到它退在几。

UI=/data/ons/ons-ui
ENGINE=/data/ons/onsyuri
LOG=/data/ons/launch.log
mkdir -p /data/ons 2>/dev/null || LOG=/tmp/ons-launch.log

chmod +x "$UI" "$ENGINE" 2>/dev/null

{
  echo "=== $(date 2>/dev/null) ==="
  echo "user=$(id -un 2>/dev/null) pwd=$(pwd 2>/dev/null)"
  ls -l "$UI" "$ENGINE" 2>&1
} >> "$LOG" 2>&1

if [ ! -f "$UI" ]; then
  echo "MISSING: $UI  （ons 文件夹要整个放成 /data/ons/，不是 /data/ons/ons/）" >> "$LOG"
  exit 1
fi

"$UI" >> "$LOG" 2>&1
rc=$?
echo "ons-ui exit rc=$rc" >> "$LOG"
exit $rc
