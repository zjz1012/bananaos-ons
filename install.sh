#!/bin/sh
# BananaOS ONScripter (libretro) 外挂安装脚本
# 零系统分区改动：全部写入 /data 分区，接入 BananaOS 原生菜单与 RetroArch。

set -u
SRC=$(cd "$(dirname "$0")" && pwd)
DATA=${DATA:-/data}
ONS_DIR=$DATA/ons
CORES=$DATA/retroarch/cores
SYSCONF=$DATA/banana/systems.conf
SETCONF=$DATA/banana/settings.conf
ROMS=$DATA/roms/ons

say() { printf '%s\n' "$*"; }

PY=python3
command -v python3 >/dev/null 2>&1 || PY=python
command -v "$PY" >/dev/null 2>&1 || {
    say "缺少 python3，无法安全合并 systems.conf"
    exit 1
}

if [ ! -f "$SRC/onsyuri_libretro.so" ]; then
    say "缺少 $SRC/onsyuri_libretro.so（请下载完整的 Release 压缩包）"
    exit 1
fi

say "1) 安装 onsyuri_libretro 核心到 $CORES"
mkdir -p "$CORES" "$ONS_DIR" "$DATA/banana" "$ROMS"
cp -f "$SRC/onsyuri_libretro.so" "$CORES/onsyuri_libretro.so.tmp" &&
    mv -f "$CORES/onsyuri_libretro.so.tmp" "$CORES/onsyuri_libretro.so"
if [ -f "$SRC/onsyuri_libretro.info" ]; then
    cp -f "$SRC/onsyuri_libretro.info" "$CORES/onsyuri_libretro.info"
fi

say "2) 复制管理脚本到 $ONS_DIR"
cp -f "$SRC/merge-systems.py" "$ONS_DIR/merge-systems.py"
cp -f "$SRC/uninstall.sh" "$ONS_DIR/uninstall.sh"
chmod +x "$ONS_DIR/merge-systems.py" "$ONS_DIR/uninstall.sh"

say "3) 在 $SYSCONF 中注册 [ons] 系统项"
if [ -f "$SYSCONF" ] && [ ! -f "$SYSCONF.before-ons" ]; then
    cp -f "$SYSCONF" "$SYSCONF.before-ons"
    say "   已备份原配置到 $SYSCONF.before-ons"
fi
res=$("$PY" "$ONS_DIR/merge-systems.py" "$SYSCONF" --install) || {
    say "   合并 systems.conf 失败"
    exit 1
}
say "   [ons] → $res"

say "4) 在 $SETCONF 中指定 core.ons = onsyuri"
if [ -f "$SETCONF" ]; then
    grep -v '^[[:space:]]*core\.ons[[:space:]]*=' "$SETCONF" > "$SETCONF.onstmp" 2>/dev/null || true
    printf 'core.ons = onsyuri\n' >> "$SETCONF.onstmp"
    mv -f "$SETCONF.onstmp" "$SETCONF"
else
    printf 'core.ons = onsyuri\n' > "$SETCONF"
fi

sync
say
say "安装完成！"
say "  1. 将 ONS 游戏文件夹放到 /roms/ons/<游戏名>/（内含 nscript.dat 或 0.txt）"
say "  2. 重启一次 BananaOS 菜单，主界面即可看到 ONScripter 机种，直接选游戏开玩"
