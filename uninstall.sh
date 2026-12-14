#!/bin/sh
# 卸载 BananaOS ONScripter (libretro) 外挂，不删游戏 ROM 与存档。

set -u
DATA=${DATA:-/data}
ONS_DIR=$DATA/ons
CORES=$DATA/retroarch/cores
SYSCONF=$DATA/banana/systems.conf
SETCONF=$DATA/banana/settings.conf

say() { printf '%s\n' "$*"; }

PY=python3
command -v python3 >/dev/null 2>&1 || PY=python

say "1) 移除 $SYSCONF 中的 [ons] 系统项"
if [ -f "$SYSCONF" ] && [ -f "$ONS_DIR/merge-systems.py" ] && command -v "$PY" >/dev/null 2>&1; then
    res=$("$PY" "$ONS_DIR/merge-systems.py" "$SYSCONF" --remove 2>/dev/null || echo failed)
    say "   [ons] → $res"
fi

say "2) 移除 $SETCONF 中的 core.ons"
if [ -f "$SETCONF" ]; then
    grep -v '^[[:space:]]*core\.ons[[:space:]]*=' "$SETCONF" > "$SETCONF.onstmp" 2>/dev/null &&
        mv -f "$SETCONF.onstmp" "$SETCONF"
fi

say "3) 删除核心与外挂脚本"
rm -f "$CORES/onsyuri_libretro.so" "$CORES/onsyuri_libretro.info"
rm -rf "$ONS_DIR"

sync
say "卸载完成（/roms/ons 下的游戏与存档已保留）。重启一次菜单即可生效。"
