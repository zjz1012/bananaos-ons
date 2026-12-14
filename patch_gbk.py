#!/usr/bin/env python3
"""放大 OnscripterYuri 中 coding2utf16.h/.cpp 的静态缓冲区，防止 GBK 中文三字节触发 FORTIFY_SOURCE 溢出闪退。"""
import pathlib
import re
import sys

FORTIFY_FIX = {
    "space": 8,
    "minus": 8,
    "bracket": 16,
    "num_str": 64,
    "DEFAULT_START_KINSOKU": 96,
    "DEFAULT_END_KINSOKU": 32,
    "DEFAULT_SAVE_MENU_NAME": 24,
    "DEFAULT_LOAD_MENU_NAME": 24,
    "DEFAULT_SAVE_ITEM_NAME": 16,
    "MESSAGE_SAVE_EXIST": 48,
    "MESSAGE_SAVE_EMPTY": 64,
    "MESSAGE_SAVE_CONFIRM": 48,
    "MESSAGE_LOAD_CONFIRM": 48,
    "MESSAGE_RESET_CONFIRM": 48,
    "MESSAGE_END_CONFIRM": 48,
    "MESSAGE_YES": 16,
    "MESSAGE_NO": 16,
    "MESSAGE_OK": 16,
    "MESSAGE_CANCEL": 24,
}


def patch_file(path: pathlib.Path, pattern_tpl: str) -> int:
    text = path.read_text(encoding="utf-8")
    changed = 0
    for name, size in FORTIFY_FIX.items():
        pat = re.compile(pattern_tpl.format(name=name))
        text2, n = pat.subn(lambda m: m.group(1) + str(size) + m.group(3), text)
        if n == 1 and text2 != text:
            changed += 1
        text = text2
    path.write_text(text, encoding="utf-8")
    return changed


def main() -> int:
    if len(sys.argv) != 2:
        print("用法: patch_gbk.py <OnscripterYuri 源码根目录>")
        return 2
    ons = pathlib.Path(sys.argv[1]).resolve() / "src" / "onsyuri"
    h = ons / "coding2utf16.h"
    c = ons / "coding2utf16.cpp"
    if not h.is_file() or not c.is_file():
        print(f"找不到 coding2utf16.h/.cpp: {ons}")
        return 2
    nh = patch_file(h, r"(char\s+(?:\w+::)?{name}\[)(\d+)(\])")
    nc = patch_file(c, r"(Coding2UTF16::{name}\[)(\d+)(\])")
    print(f"ok: coding2utf16.h 放大 {nh} 处，coding2utf16.cpp 同步 {nc} 处")
    return 0


if __name__ == "__main__":
    sys.exit(main())
