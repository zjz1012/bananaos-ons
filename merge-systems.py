#!/usr/bin/env python3
"""安全合并或移除 /data/banana/systems.conf 中的 [ons] 节，其余内容原样保留。"""
import os
import re
import sys

SEC = "ons"
SEC_RE = re.compile(r"^\s*\[\s*([^\]]+?)\s*\]\s*$")

ONS_BLOCK = [
    "[ons]\n",
    "name = ONScripter\n",
    "maker = Visual Novel\n",
    "folder = ons\n",
    "ext = dat txt nt2 nt3 ons\n",
    "run = /usr/libexec/banana/run-retroarch onsyuri %ROM%\n",
    # perf = BananaOS 的 CPU 频率档（banana-perf 实现），不写真名会默认走
    # 图像/PSX 那类"随时能省电"的档，ONS 会明显发涩：
    #   balanced    schedutil 到顶频、无下限 —— 帧间空闲时核会掉到 408~600MHz，
    #               下一帧 1280x720 的软件合成从 400MHz 起步，直接错过刷新
    #   steady      schedutil + 1104MHz 下限（BananaOS 给 PSX/街机用的就是它，
    #               理由写在 banana-perf 里："RetroArch 两帧交换时会睡着"）
    #   performance 钉死最高频，GPU 也是 performance —— 最稳，功耗/发热最高
    # ONS 是纯 CPU 软件合成 720p，比 PSX 更吃持续算力，先给 performance；
    # 想要省电、确认够用后换成 steady。
    "perf = performance\n",
    "always = yes\n",
]


def split_sections(lines):
    out = []
    cur = None
    for ln in lines:
        m = SEC_RE.match(ln)
        if m:
            cur = m.group(1).strip().lower()
        out.append((cur, ln))
    return out


def main(argv):
    if len(argv) != 3 or argv[2] not in ("--install", "--remove"):
        print("用法: merge-systems.py <systems.conf> --install|--remove", file=sys.stderr)
        return 2
    path, mode = argv[1], argv[2]
    try:
        with open(path, encoding="utf-8", newline="") as fh:
            raw = fh.readlines()
    except FileNotFoundError:
        raw = []

    rows = split_sections(raw)
    kept = [ln for sec, ln in rows if sec != SEC]
    while kept and not kept[-1].strip():
        kept.pop()

    if mode == "--install":
        if kept and not kept[-1].endswith("\n"):
            kept[-1] += "\n"
        if kept:
            kept.append("\n")
        kept.extend(ONS_BLOCK)
        result = "installed"
    else:
        if len(kept) == len(raw):
            print("absent")
            return 0
        if kept and not kept[-1].endswith("\n"):
            kept[-1] += "\n"
        result = "removed"

    os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
    tmp = path + ".onstmp"
    with open(tmp, "w", encoding="utf-8", newline="") as fh:
        fh.writelines(kept)
    os.replace(tmp, path)
    print(result)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
