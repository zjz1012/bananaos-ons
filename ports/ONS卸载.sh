#!/bin/sh
# Ports 入口：一键卸载 ONScripter (libretro) 外挂
SELF=$(cd "$(dirname "$0")" 2>/dev/null && pwd) || SELF=.
LOG=/roms/ons-install.log
[ -w /roms ] || LOG=/data/roms/ons-install.log

{
    echo "=== $(date 2>/dev/null) 卸载 ONScripter 外挂 ==="
    if [ -f /data/ons/uninstall.sh ]; then
        sh /data/ons/uninstall.sh 2>&1
    else
        for d in "$SELF/ons" "$SELF/../ons" /data/roms/ports/ons /roms/ports/ons; do
            if [ -f "$d/uninstall.sh" ]; then
                sh "$d/uninstall.sh" 2>&1
                break
            fi
        done
    fi
    echo "退出码: $?"
} >> "$LOG" 2>&1

exit 0
