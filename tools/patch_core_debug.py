#!/usr/bin/env python3
"""给上游 libretro 核心加一段「视频统计」探针（默认关闭，靠环境变量开）。

用法: python3 tools/patch_core_debug.py <上游 src/onsyuri_libretro 目录>

为什么要它：设备上 RetroArch 的 GL/KMS 全都初始化成功（Mesa/Panfrost、
1024x768、EGL 1.5），日志里也有 New FB，但用户看到全黑。这时只有两种可能，
而日志里完全区分不出来：
  A. 核心自己在送黑帧        → 视频统计会写「非黑像素 0.0%」
  B. 核心在送正常帧，屏幕没接上 → 统计会写「非黑像素 6x%」，问题在输出端
所以在这里把「核心到底送出了什么」变成一行可读的数字。

幂等：已经打过就跳过。
"""
import pathlib
import sys

ANCHOR_DECL = """static SDL_AudioDevice* _audio = NULL;
static SDL_VideoDevice* _video = NULL;
"""
ADD_DECL = """static SDL_AudioDevice* _audio = NULL;
static SDL_VideoDevice* _video = NULL;

/* --- bananaons 探针：视频统计（ONS_CORE_STATS=1 时每 30 帧写一行） --- */
static int _banana_stats = -1;
static int _banana_frame = 0;
static void
banana_video_stats(SDL_Surface* s)
{
    if (_banana_stats < 0)
        _banana_stats = getenv("ONS_CORE_STATS") ? 1 : 0;
    if (!_banana_stats || !s || !s->pixels)
        return;
    if (++_banana_frame % 30 != 0)
        return;
    unsigned char* p = (unsigned char*)s->pixels;
    long lit = 0, total = 0;
    int bpp = s->format->BytesPerPixel;
    for (int y = 0; y < s->h; y += 4) {
        unsigned char* row = p + (long)y * s->pitch;
        for (int x = 0; x < s->w; x += 4, row += (long)bpp * 4) {
            ++total;
            if (row[0] || row[1] || row[2]) ++lit;
        }
    }
    fprintf(stderr, "[core-stats] 第 %d 帧 %dx%d pitch=%d 非黑像素=%.1f%%\\n",
            _banana_frame, s->w, s->h, s->pitch,
            total ? 100.0 * lit / total : 0.0);
}
"""

ANCHOR_BODY = """void
SDL_libretro_RefreshVideo(retro_video_refresh_t video_cb)
{
    if (_surface_retro == NULL)
        return;
"""

ADD_BODY = """void
SDL_libretro_RefreshVideo(retro_video_refresh_t video_cb)
{
    if (_surface_retro == NULL)
        return;

    banana_video_stats(_surface_ons);
"""


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    d = pathlib.Path(sys.argv[1]).resolve()
    f = d / "SDL_libretro.c"
    if not f.is_file():
        print("找不到 %s" % f)
        return 2
    with open(f, "r", encoding="utf-8", newline="") as fh:
        t = fh.read()

    if "banana_video_stats" in t:
        print("  skip  SDL_libretro.c（已打过）")
        return 0

    if t.count(ANCHOR_DECL) != 1:
        print("FAIL: 声明锚点命中 %d 次" % t.count(ANCHOR_DECL))
        return 1
    if t.count(ANCHOR_BODY) != 1:
        print("FAIL: 函数锚点命中 %d 次" % t.count(ANCHOR_BODY))
        return 1

    # getenv / fprintf 的声明别指望 SDL 头文件顺带带上
    t = t.replace('#include "cursor_png.h"\n',
                  '#include "cursor_png.h"\n#include <stdio.h>\n#include <stdlib.h>\n', 1)
    t = t.replace(ANCHOR_DECL, ADD_DECL, 1).replace(ANCHOR_BODY, ADD_BODY, 1)
    with open(f, "w", encoding="utf-8", newline="") as fh:
        fh.write(t)
    print("  ok    SDL_libretro.c: 视频统计探针")
    return 0


if __name__ == "__main__":
    sys.exit(main())
