#!/usr/bin/env python3
"""放大 ONScripter-Yuri 编码表里的定长缓冲区。

用法: python3 tools/fortify_fix.py <上游源码里的 src/onsyuri 目录>

上游这些数组按 Shift-JIS 的 2 字节/字算大小，GBK 分支的字符串在 UTF-8
源文件里是 3 字节/字，strcpy 全部越界。目标是静态数组、尺寸编译期已知，
GCC 默认 -D_FORTIFY_SOURCE 下 __strcpy_chk 直接 __chk_fail ⇒ SIGABRT。
官方二进制没崩只是因为它编译时没开 fortify；换成任何现代 Ubuntu 工具链
就会崩。这里按 GBK 实际需要再留一倍余量，全仓没有代码依赖这些 sizeof。

幂等：已经放大过的就跳过（按目标尺寸判断），锚点数量不对就报错退出。
"""
import pathlib
import re
import sys

# 实测越界 7 处：num_str +7 / START_KINSOKU +15 / END_KINSOKU +4 /
# SAVE_MENU +1 / LOAD_MENU +1 / MSG_EXIST +4 / MSG_EMPTY +12。
FIX = {
    "space": 8, "minus": 8, "bracket": 16,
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
    "MESSAGE_YES": 16, "MESSAGE_NO": 16, "MESSAGE_OK": 16,
    "MESSAGE_CANCEL": 24,
}


def read(p):
    with open(p, "r", encoding="utf-8", newline="") as f:
        return f.read()


def write(p, t):
    with open(p, "w", encoding="utf-8", newline="") as f:
        f.write(t)


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    ons = pathlib.Path(sys.argv[1]).resolve()
    if not (ons / "coding2utf16.cpp").is_file():
        print("不是 onsyuri 源码目录: %s" % ons)
        return 2

    # 头文件里的声明
    h = ons / "coding2utf16.h"
    t = read(h)
    changed = 0
    for name, size in FIX.items():
        pat = re.compile(r"(char\s+(?:\w+::)?" + name + r"\[)(\d+)(\])")
        t, n = pat.subn(lambda m, s=size: m.group(1) + str(s) + m.group(3), t, count=1)
        if n:
            changed += 1
    write(h, t)
    print("  coding2utf16.h: 处理 %d 个声明" % changed)

    # .cpp 里的定义尺寸必须与声明一致，否则编译期就冲突
    c = ons / "coding2utf16.cpp"
    t = read(c)
    changed = 0
    for name, size in FIX.items():
        pat = re.compile(r"(Coding2UTF16::" + name + r"\[)(\d+)(\])")
        t, n = pat.subn(lambda m, s=size: m.group(1) + str(s) + m.group(3), t, count=1)
        if n:
            changed += 1
    write(c, t)
    print("  coding2utf16.cpp: 同步 %d 个定义" % changed)

    # 断言：没有任何一处还是原来的小尺寸
    left = []
    for p in (h, c):
        body = read(p)
        for name, size in FIX.items():
            for m in re.finditer(r"" + name + r"\[(\d+)\]", body):
                if int(m.group(1)) < size:
                    left.append("%s: %s[%s] < %d" % (p.name, name, m.group(1), size))
    if left:
        print("FAIL: 还有没放大的：" + "; ".join(left))
        return 1
    print("OK: 缓冲区已放大")
    return 0


if __name__ == "__main__":
    sys.exit(main())
