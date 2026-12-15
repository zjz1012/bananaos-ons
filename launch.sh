#!/bin/sh
# BananaOS Store App entry for ONScripter (onsyuri_libretro)
# Ensures [ons] system + core are installed, then opens RetroArch menu (games are launched from the ONScripter shelf).
SELF=$(cd "$(dirname "$0")" 2>/dev/null && pwd) || SELF=/data/ons
if [ ! -f /data/retroarch/cores/onsyuri_libretro.so ] && [ -f "$SELF/install.sh" ]; then
    sh "$SELF/install.sh" >/dev/null 2>&1 || true
fi
exec /usr/libexec/banana/run-retroarch --menu
