#!/bin/sh
# Ports 入口：一键安装 ONScripter (libretro) 外挂，日志写入 TF 卡 ons-install.log
SELF=$(cd "$(dirname "$0")" 2>/dev/null && pwd) || SELF=.
LOG=/roms/ons-install.log
[ -w /roms ] || LOG=/data/roms/ons-install.log

SRC=""
for d in "$SELF/ons" "$SELF/../ons" /data/roms/ports/ons /roms/ports/ons /data/ons; do
    if [ -f "$d/install.sh" ] && [ -f "$d/onsyuri_libretro.so" ]; then
        SRC="$d"
        break
    fi
done

{
    echo "=== $(date 2>/dev/null) 安装 ONScripter 外挂 ==="
    if [ -n "$SRC" ]; then
        sh "$SRC/install.sh" 2>&1
        echo "退出码: $?"
    else
        echo "找不到 ons/install.sh 或 onsyuri_libretro.so（请将 ons 目录放在 roms/ports/ons/）"
    fi
} >> "$LOG" 2>&1

exit 0
