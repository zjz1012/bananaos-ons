/*
 * display_banana.cpp - BananaOS dual-screen output for ONScripter-Yuri
 *
 * Copyright (C) 2026 zjz1012
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * 上屏 = 游戏画面（等比缩放、居中、黑边）
 * 下屏 = 信息面板（M0 先做静态标识，M1 再接回顾/存档）
 *
 * 为什么不用 SDL2 的 kmsdrm 驱动：
 *   它会 drmSetMaster() 独占 DRM master，而 master 是 per-fd 的，
 *   同一个进程再想驱动第二个 CRTC 就拿不到 master 了。
 *   所以让 SDL 跑 offscreen（只做内存合成），DRM 由本模块单独接管。
 *
 * 像素：ONSBuf = Uint32，software renderer 下是 SDL_PIXELFORMAT_ARGB8888，
 *   内存值 0xAARRGGBB；DRM dumb buffer 用 XRGB8888（0x00RRGGBB，高位忽略），
 *   两者低 24 位一致，可以直接整行拷贝。
 */
#include "display_banana.h"

/* 跟引擎保持一致：非 Android 一律 <SDL2/SDL.h>。
 * 写成 <SDL.h> 在 x86_64 上碰巧能过（/usr/include 在默认搜索路径），
 * 但交叉编译时只有 $SYSROOT/include 在路径里，<SDL.h> 就找不到了。 */
#include <SDL2/SDL.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <xf86drm.h>
#include <xf86drmMode.h>

namespace {

struct Panel {
    uint32_t crtc = 0;
    uint32_t conn = 0;
    uint32_t fb = 0;
    uint32_t handle = 0;
    uint32_t w = 0;
    uint32_t h = 0;
    uint32_t stride = 0;
    uint64_t size = 0;
    uint8_t *map = nullptr;
    drmModeModeInfo mode{};
};

struct Touch {
    int fd = -1;
    int minX = 0, maxX = 1, minY = 0, maxY = 1;
    int x = 0, y = 0;
    bool down = false;
    bool wasDown = false;
};

int g_drm_fd = -1;
Panel g_top;
Panel g_bottom;
int g_logical_w = 640;
int g_logical_h = 480;
bool g_opened = false;
bool g_failed = false;   /* open 失败过一次就别再每帧重试 open() */

const char *env_or(const char *key, const char *fallback)
{
    const char *v = std::getenv(key);
    return (v && *v) ? v : fallback;
}

/* 上屏里游戏画面的位置（等比缩放居中） */
int g_view_x = 0;
int g_view_y = 0;
int g_view_w = 0;
int g_view_h = 0;

std::thread g_input_thread;
std::atomic<bool> g_input_run{false};

constexpr uint32_t kPanelTopBg = 0x000000;
constexpr uint32_t kPanelBottomBg = 0x141824;
constexpr uint32_t kAccent = 0xF0C14D;
constexpr uint32_t kAccentDim = 0x2B395E;

inline uint32_t *row_of(Panel &p, int y)
{
    return reinterpret_cast<uint32_t *>(p.map + static_cast<uint64_t>(y) * p.stride);
}

void fill(Panel &p, uint32_t rgb)
{
    for (uint32_t y = 0; y < p.h; y++) {
        uint32_t *d = row_of(p, static_cast<int>(y));
        for (uint32_t x = 0; x < p.w; x++) d[x] = rgb;
    }
}

void rect_fill(Panel &p, int x, int y, int w, int h, uint32_t rgb)
{
    int x1 = x + w;
    int y1 = y + h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x1 > static_cast<int>(p.w)) x1 = static_cast<int>(p.w);
    if (y1 > static_cast<int>(p.h)) y1 = static_cast<int>(p.h);
    for (int yy = y; yy < y1; yy++) {
        uint32_t *d = row_of(p, yy);
        for (int xx = x; xx < x1; xx++) d[xx] = rgb;
    }
}

void close_panel(Panel &p)
{
    if (p.fb) {
        drmModeRmFB(g_drm_fd, p.fb);
        p.fb = 0;
    }
    if (p.map && p.size) {
        munmap(p.map, p.size);
        p.map = nullptr;
    }
    if (p.handle) {
        drm_mode_destroy_dumb destroy{};
        destroy.handle = p.handle;
        drmIoctl(g_drm_fd, DRM_IOCTL_MODE_DESTROY_DUMB, &destroy);
    }
    p = Panel{};
}

/* 找 connector。conn_type 用 DRM_MODE_CONNECTOR_* 数值，
 * 不用 drmModeGetConnectorTypeName()（老 libdrm 没有这个符号）。 */
bool open_panel(int conn_type, int conn_id, Panel &panel)
{
    drmModeRes *res = drmModeGetResources(g_drm_fd);
    if (!res) return false;

    bool found = false;
    for (int i = 0; i < res->count_connectors && !found; i++) {
        drmModeConnector *c = drmModeGetConnector(g_drm_fd, res->connectors[i]);
        if (!c) continue;

        if (c->connector_type == conn_type && c->connector_type_id == conn_id &&
            c->connection == DRM_MODE_CONNECTED && c->count_modes > 0) {
            panel.conn = c->connector_id;
            panel.mode = c->modes[0];
            for (int m = 0; m < c->count_modes; m++)
                if (c->modes[m].type & DRM_MODE_TYPE_PREFERRED) panel.mode = c->modes[m];

            if (c->encoder_id) {
                drmModeEncoder *e = drmModeGetEncoder(g_drm_fd, c->encoder_id);
                if (e) {
                    panel.crtc = e->crtc_id;
                    drmModeFreeEncoder(e);
                }
            }
            if (!panel.crtc) {
                for (int e = 0; e < res->count_encoders && !panel.crtc; e++) {
                    drmModeEncoder *enc = drmModeGetEncoder(g_drm_fd, res->encoders[e]);
                    if (!enc) continue;
                    for (int k = 0; k < res->count_crtcs; k++)
                        if (enc->possible_crtcs & (1u << k)) panel.crtc = res->crtcs[k];
                    drmModeFreeEncoder(enc);
                }
            }
            found = panel.crtc != 0;
        }
        drmModeFreeConnector(c);
    }
    drmModeFreeResources(res);
    if (!found) return false;

    drm_mode_create_dumb create{};
    create.width = panel.mode.hdisplay;
    create.height = panel.mode.vdisplay;
    create.bpp = 32;
    if (drmIoctl(g_drm_fd, DRM_IOCTL_MODE_CREATE_DUMB, &create) < 0) {
        close_panel(panel);
        return false;
    }

    panel.handle = create.handle;
    panel.w = create.width;
    panel.h = create.height;
    panel.stride = create.pitch;
    panel.size = create.size;

    drm_mode_map_dumb map{};
    map.handle = create.handle;
    if (drmIoctl(g_drm_fd, DRM_IOCTL_MODE_MAP_DUMB, &map) < 0) {
        close_panel(panel);
        return false;
    }
    void *m = mmap(nullptr, create.size, PROT_READ | PROT_WRITE, MAP_SHARED, g_drm_fd,
                   static_cast<off_t>(map.offset));
    if (m == MAP_FAILED) {
        close_panel(panel);
        return false;
    }
    panel.map = static_cast<uint8_t *>(m);

    if (drmModeAddFB(g_drm_fd, panel.w, panel.h, 24, 32, panel.stride, panel.handle, &panel.fb)) {
        close_panel(panel);
        return false;
    }
    if (drmModeSetCrtc(g_drm_fd, panel.crtc, panel.fb, 0, 0, &panel.conn, 1, &panel.mode)) {
        close_panel(panel);
        return false;
    }

    return true;
}

void compute_view()
{
    if (g_top.w == 0 || g_top.h == 0) return;
    g_view_w = static_cast<int>(g_top.w);
    g_view_h = static_cast<int>(static_cast<long long>(g_logical_h) * g_top.w / g_logical_w);
    if (g_view_h > static_cast<int>(g_top.h)) {
        g_view_h = static_cast<int>(g_top.h);
        g_view_w = static_cast<int>(static_cast<long long>(g_logical_w) * g_top.h / g_logical_h);
    }
    g_view_x = (static_cast<int>(g_top.w) - g_view_w) / 2;
    g_view_y = (static_cast<int>(g_top.h) - g_view_h) / 2;
}

void present_rect(const uint32_t *src, int pitch_px, int rx, int ry, int rw, int rh)
{
    if (!g_top.map || pitch_px <= 0) return;

    if (rx < 0) { rw += rx; rx = 0; }
    if (ry < 0) { rh += ry; ry = 0; }
    if (rx + rw > g_logical_w) rw = g_logical_w - rx;
    if (ry + rh > g_logical_h) rh = g_logical_h - ry;
    if (rw <= 0 || rh <= 0) return;

    int dx0 = g_view_x + static_cast<int>(static_cast<long long>(rx) * g_view_w / g_logical_w);
    int dy0 = g_view_y + static_cast<int>(static_cast<long long>(ry) * g_view_h / g_logical_h);
    int dx1 = g_view_x + static_cast<int>(static_cast<long long>(rx + rw) * g_view_w / g_logical_w);
    int dy1 = g_view_y + static_cast<int>(static_cast<long long>(ry + rh) * g_view_h / g_logical_h);

    if (dx0 < 0) dx0 = 0;
    if (dy0 < 0) dy0 = 0;
    if (dx1 > static_cast<int>(g_top.w)) dx1 = static_cast<int>(g_top.w);
    if (dy1 > static_cast<int>(g_top.h)) dy1 = static_cast<int>(g_top.h);
    if (dx1 <= dx0 || dy1 <= dy0) return;

    /* 1:1 时不缩放，直接整行拷贝（常见情况：640x480 画面 -> 640x480 上屏）
     * 注意屏幕坐标 dx0 与逻辑坐标差了 g_view_x 的偏移，取源不能用 dx0。 */
    if (g_view_w == g_logical_w && g_view_h == g_logical_h) {
        for (int y = dy0; y < dy1; y++) {
            const uint32_t *s = src + static_cast<size_t>(y - g_view_y) * pitch_px +
                                (dx0 - g_view_x);
            uint32_t *d = row_of(g_top, y);
            std::memcpy(d + dx0, s, static_cast<size_t>(dx1 - dx0) * sizeof(uint32_t));
        }
        return;
    }

    for (int y = dy0; y < dy1; y++) {
        int sy = g_logical_h * (y - g_view_y) / g_view_h;
        if (sy < ry) sy = ry;
        if (sy >= ry + rh) sy = ry + rh - 1;
        const uint32_t *srow = src + static_cast<size_t>(sy) * pitch_px;
        uint32_t *drow = row_of(g_top, y);
        for (int x = dx0; x < dx1; x++) {
            int sx = g_logical_w * (x - g_view_x) / g_view_w;
            if (sx < rx) sx = rx;
            if (sx >= rx + rw) sx = rx + rw - 1;
            drow[x] = srow[sx];
        }
    }
}

void paint_bottom_idle()
{
    if (!g_bottom.map) return;
    fill(g_bottom, kPanelBottomBg);
    rect_fill(g_bottom, 0, 0, static_cast<int>(g_bottom.w), 3, kAccent);

    int s = static_cast<int>(g_bottom.h) / 8;
    if (s < 8) s = 8;
    int cx = static_cast<int>(g_bottom.w) / 2;
    int cy = static_cast<int>(g_bottom.h) / 2;
    rect_fill(g_bottom, cx - s / 2, cy - s / 2, s, s, kAccentDim);
}

/* ---------------- 输入 ---------------- */

void push_click(int x, int y)
{
    SDL_Event e;

    SDL_zero(e);
    e.type = SDL_MOUSEMOTION;
    e.motion.x = x;
    e.motion.y = y;
    e.motion.state = 0;
    SDL_PushEvent(&e);

    SDL_zero(e);
    e.type = SDL_MOUSEBUTTONDOWN;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.state = SDL_PRESSED;
    e.button.clicks = 1;
    e.button.x = x;
    e.button.y = y;
    SDL_PushEvent(&e);

    SDL_zero(e);
    e.type = SDL_MOUSEBUTTONUP;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.state = SDL_RELEASED;
    e.button.clicks = 1;
    e.button.x = x;
    e.button.y = y;
    SDL_PushEvent(&e);
}

void push_key(SDL_Keycode k)
{
    SDL_Event e;

    SDL_zero(e);
    e.type = SDL_KEYDOWN;
    e.key.state = SDL_PRESSED;
    e.key.keysym.sym = k;
    e.key.repeat = 0;
    SDL_PushEvent(&e);

    SDL_zero(e);
    e.type = SDL_KEYUP;
    e.key.state = SDL_RELEASED;
    e.key.keysym.sym = k;
    SDL_PushEvent(&e);
}

void push_right_click(int x, int y)
{
    SDL_Event e;

    SDL_zero(e);
    e.type = SDL_MOUSEMOTION;
    e.motion.x = x;
    e.motion.y = y;
    SDL_PushEvent(&e);

    SDL_zero(e);
    e.type = SDL_MOUSEBUTTONDOWN;
    e.button.button = SDL_BUTTON_RIGHT;
    e.button.state = SDL_PRESSED;
    e.button.clicks = 1;
    e.button.x = x;
    e.button.y = y;
    SDL_PushEvent(&e);

    SDL_zero(e);
    e.type = SDL_MOUSEBUTTONUP;
    e.button.button = SDL_BUTTON_RIGHT;
    e.button.state = SDL_RELEASED;
    e.button.clicks = 1;
    e.button.x = x;
    e.button.y = y;
    SDL_PushEvent(&e);
}

/* 取某个 ABS 轴的取值范围。轴不存在或范围非法时返回 false
 * （原来的写法用 max<=min 判断，但失败时 max 被填成 1 > min=0，回退分支永远进不去）。 */
bool abs_range(int fd, int code, int *min_out, int *max_out)
{
    struct input_absinfo info {};
    if (ioctl(fd, EVIOCGABS(code), &info) < 0) return false;
    if (info.maximum <= info.minimum) return false;
    *min_out = info.minimum;
    *max_out = info.maximum;
    return true;
}

void open_touch(Touch &t)
{
    for (int i = 0; i < 32 && t.fd < 0; i++) {
        char path[64];
        std::snprintf(path, sizeof path, "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;

        char link[256];
        char real[512];
        std::snprintf(link, sizeof link, "/sys/class/input/event%d/device", i);
        const char *match = env_or("BANANA_TOUCH_MATCH", "fe5e0000");
        bool bottom_touch = false;
        if (realpath(link, real)) bottom_touch = std::strstr(real, match) != nullptr;

        char name[128] = {};
        ioctl(fd, EVIOCGNAME(sizeof name), name);
        if (!bottom_touch && std::strstr(name, match)) bottom_touch = true;
        /* goodix 是这块屏的触摸芯片，作为次要线索 */
        if (!bottom_touch && std::strstr(name, "goodix")) bottom_touch = true;

        if (!bottom_touch) {
            close(fd);
            continue;
        }

        t.fd = fd;
        if (!abs_range(fd, ABS_MT_POSITION_X, &t.minX, &t.maxX))
            abs_range(fd, ABS_X, &t.minX, &t.maxX);
        if (!abs_range(fd, ABS_MT_POSITION_Y, &t.minY, &t.maxY))
            abs_range(fd, ABS_Y, &t.minY, &t.maxY);
    }
}

std::vector<int> open_keys()
{
    std::vector<int> fds;
    for (int i = 0; i < 32; i++) {
        char path[64];
        std::snprintf(path, sizeof path, "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;

        unsigned long bits[8] = {};
        if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof bits), bits) < 0) {
            close(fd);
            continue;
        }
        auto has = [&](int code) {
            return (bits[code / (8 * sizeof(long))] >> (code % (8 * sizeof(long)))) & 1;
        };
        if (has(BTN_EAST) || has(BTN_SOUTH) || has(KEY_ENTER))
            fds.push_back(fd);
        else
            close(fd);
    }
    return fds;
}

void handle_key(int code)
{
    switch (code) {
    case BTN_EAST:      /* B：开 ONS 的系统菜单（右键） */
        push_right_click(g_logical_w / 2, g_logical_h / 2);
        break;
    case BTN_SOUTH:     /* A：推进对话 */
    case KEY_ENTER:
        push_click(g_logical_w / 2, g_logical_h / 2);
        break;
    case KEY_UP:
    case BTN_DPAD_UP:
        push_key(SDLK_UP);
        break;
    case KEY_DOWN:
    case BTN_DPAD_DOWN:
        push_key(SDLK_DOWN);
        break;
    case KEY_LEFT:
    case BTN_DPAD_LEFT:
        push_key(SDLK_LEFT);
        break;
    case KEY_RIGHT:
    case BTN_DPAD_RIGHT:
        push_key(SDLK_RIGHT);
        break;
    case KEY_ESC:
    case KEY_BACKSPACE:
        push_right_click(g_logical_w / 2, g_logical_h / 2);
        break;
    case KEY_HOME:
    case KEY_F1: {
        /* 走正常退出路径，让引擎自己收尾（存设置、释放 SDL、drmDropMaster 由 close 做）。
         * 原来直接 _exit(0) 会跳过这些。 */
        SDL_Event e;
        SDL_zero(e);
        e.type = SDL_QUIT;
        SDL_PushEvent(&e);
        break;
    }
    default:
        break;
    }
}

void input_loop()
{
    Touch touch;
    open_touch(touch);
    std::vector<int> keys = open_keys();

    while (g_input_run.load()) {
        pollfd pfds[40];
        int n = 0;
        if (touch.fd >= 0) pfds[n++] = {touch.fd, POLLIN, 0};
        for (int fd : keys) pfds[n++] = {fd, POLLIN, 0};
        if (n == 0) {
            /* 没有输入设备，别空转 */
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            continue;
        }

        int rc = poll(pfds, static_cast<nfds_t>(n), 100);
        if (rc <= 0) continue;

        if (touch.fd >= 0 && pfds[0].revents & POLLIN) {
            input_event ev {};
            while (read(touch.fd, &ev, sizeof ev) == static_cast<ssize_t>(sizeof ev)) {
                if (ev.type == EV_ABS &&
                    (ev.code == ABS_MT_POSITION_X || ev.code == ABS_X))
                    touch.x = ev.value;
                else if (ev.type == EV_ABS &&
                         (ev.code == ABS_MT_POSITION_Y || ev.code == ABS_Y))
                    touch.y = ev.value;
                else if (ev.type == EV_KEY && ev.code == BTN_TOUCH)
                    touch.down = ev.value != 0;
                else if (ev.type == EV_ABS && ev.code == ABS_MT_TRACKING_ID)
                    touch.down = ev.value >= 0;
                else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
                    if (!touch.down && touch.wasDown) {
                        /* M0：下屏点任意处 = 点游戏画面中心（gons 的常规操作） */
                        push_click(g_logical_w / 2, g_logical_h / 2);
                    }
                    touch.wasDown = touch.down;
                }
            }
        }

        for (size_t i = 0; i < keys.size(); i++) {
            int fd = keys[i];
            int idx = (touch.fd >= 0 ? 1 : 0) + static_cast<int>(i);
            if (idx >= n) break;
            if (!(pfds[idx].revents & POLLIN)) continue;
            input_event ev {};
            while (read(fd, &ev, sizeof ev) == static_cast<ssize_t>(sizeof ev))
                if (ev.type == EV_KEY && ev.value == 1) handle_key(ev.code);
        }
    }

    if (touch.fd >= 0) close(touch.fd);
    for (int fd : keys) close(fd);
}

} // namespace

extern "C" int banana_display_open(int logical_w, int logical_h)
{
    if (g_opened) return 0;
    /* 已经失败过就别再试：present() 每帧都会走到这里，
     * 否则在没有 /dev/dri 的机器上会变成每帧一次 open() 的忙等风暴。 */
    if (g_failed) return -1;
    if (logical_w > 0) g_logical_w = logical_w;
    if (logical_h > 0) g_logical_h = logical_h;

    const char *dev = env_or("BANANA_DRM_DEV", "/dev/dri/card0");
    g_drm_fd = open(dev, O_RDWR | O_CLOEXEC);
    if (g_drm_fd < 0) {
        std::fprintf(stderr, "bananaons: open %s: %s\n", dev, std::strerror(errno));
        g_failed = true;
        return -1;
    }

    /* 别人可能还拿着 master，先试着要一次；要不到也让 SetCrtc 自己报错 */
    if (drmSetMaster(g_drm_fd) != 0)
        std::fprintf(stderr, "bananaons: drmSetMaster failed, 继续尝试设置 CRTC\n");

    bool ok = open_panel(DRM_MODE_CONNECTOR_DSI, 2, g_top) &&
              open_panel(DRM_MODE_CONNECTOR_DSI, 1, g_bottom);
    if (!ok) {
        std::fprintf(stderr, "bananaons: DSI 2/1 not usable, trying Virtual 2/1\n");
        close_panel(g_top);
        close_panel(g_bottom);
        ok = open_panel(DRM_MODE_CONNECTOR_VIRTUAL, 2, g_top) &&
             open_panel(DRM_MODE_CONNECTOR_VIRTUAL, 1, g_bottom);
    }
    if (!ok) {
        std::fprintf(stderr, "bananaons: no two usable panels, 画面只走 SDL（无输出）\n");
        close_panel(g_top);
        close_panel(g_bottom);
        drmDropMaster(g_drm_fd);
        close(g_drm_fd);
        g_drm_fd = -1;
        g_failed = true;
        return -2;
    }

    std::fprintf(stderr, "bananaons: top %ux%u, bottom %ux%u, logical %dx%d\n",
                 g_top.w, g_top.h, g_bottom.w, g_bottom.h, g_logical_w, g_logical_h);

    compute_view();
    fill(g_top, kPanelTopBg);
    paint_bottom_idle();
    g_opened = true;
    return 0;
}

extern "C" void banana_display_present(const uint32_t *pixels, int pitch_bytes,
                                       int rx, int ry, int rw, int rh)
{
    if (!g_opened) {
        if (banana_display_open(g_logical_w, g_logical_h) != 0) return;
    }
    if (!pixels) return;
    if (rw <= 0 || rh <= 0) {
        rx = 0;
        ry = 0;
        rw = g_logical_w;
        rh = g_logical_h;
    }
    present_rect(pixels, pitch_bytes / 4, rx, ry, rw, rh);
}

extern "C" void banana_display_close(void)
{
    banana_input_stop();
    if (g_drm_fd >= 0) {
        drmDropMaster(g_drm_fd);
        close(g_drm_fd);
        g_drm_fd = -1;
    }
    g_opened = false;
}

extern "C" void banana_input_start(void)
{
    if (g_input_run.exchange(true)) return;
    g_input_thread = std::thread(input_loop);
    g_input_thread.detach();
}

extern "C" void banana_input_stop(void)
{
    g_input_run.store(false);
}
