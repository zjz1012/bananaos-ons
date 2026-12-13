/*
 * display_banana.h - BananaOS dual-screen output for ONScripter-Yuri
 *
 * Copyright (C) 2026 zjz1012
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * This file is part of the BananaOS port of ONScripter-Yuri (GPL-2.0).
 *
 * 设计：ONScripter-Yuri 的 SDL 视频后端跑在 "offscreen" driver 上（不出图），
 * 由本模块接管两个 DRM panel：
 *   上屏 = 游戏画面（按逻辑分辨率等比缩放居中）
 *   下屏 = 信息面板
 * 不走 SDL2 的 kmsdrm driver，因为那会 drmSetMaster() 独占 DRM，
 * 同一个 DRM fd 就没办法再驱动第二个 CRTC 了。
 */
#ifndef BANANA_DISPLAY_H
#define BANANA_DISPLAY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 打开两个 panel。logical_w/h 是游戏逻辑分辨率（如 640x480）。
 * 返回 0 成功，负值失败。重复调用无副作用。 */
int banana_display_open(int logical_w, int logical_h);

/* 把 pixels 中 (rx,ry,rw,rh) 这块脏区呈现到上屏。
 * pixels 必须是 logical 尺寸的 ARGB8888/XRGB8888（低 24 位 RGB），
 * pitch_bytes 是一行的字节数。rw/rh 传 0 表示整屏。 */
void banana_display_present(const uint32_t *pixels, int pitch_bytes,
                            int rx, int ry, int rw, int rh);

void banana_display_close(void);

/* 输入线程：轮询 evdev，转成 SDL 事件 push 给引擎的 SDL_WaitEvent 队列。 */
void banana_input_start(void);
void banana_input_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* BANANA_DISPLAY_H */
