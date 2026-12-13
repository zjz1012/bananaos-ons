# bananaos-ons — ONScripter 在 BananaOS 双屏掌机上的移植

给 [ONScripter-Yuri](https://github.com/YuriSizuku/OnscripterYuri)（GPL-2.0）加一个 **BananaOS 双屏输出后端**，
外加一个 **像素风启动器**：在 RG DS Plus 这类上下双屏掌机上，上屏出游戏画面，下屏放启动器。

**本仓库不含上游源码**。它是一个补丁集 + 两个自己的组件，CI 里现场拉上游、打补丁、交叉编译、出效果图。

![启动器主界面](previews/ons-ui-list.png)

---

## 三个部件

| 部件 | 是什么 | 大小 |
|---|---|---|
| `src/display_banana.cpp` | 双屏 DRM 后端（补丁进上游引擎） | ~640 行 |
| `ui/ons-ui.cpp` | 像素风启动器：游戏列表 / 设置 / 启动，自绘 Canvas + FreeType + evdev | ~800 行，67KB |
| `apply_patches.py` | 幂等补丁，只改上游 4 处 | ~180 行 |

启动器在**下屏**，跟 BananaOS 其他外挂（拼音输入法、Syncthing）用同一套技术栈和视觉语言：
自绘 Canvas、Fusion Pixel 12px 字体、Tokyo Night 配色。

![设置页](previews/ons-ui-settings.png)

## 为什么要绕这么一圈

| 直路 | 为什么不走 |
|---|---|
| 用 SDL2 的 `kmsdrm` 驱动 | 它 `drmSetMaster()` 独占 DRM。master 是 per-fd 的，同一个进程再驱动第二个 CRTC 就拿不到了 → 第二块屏用不了 |
| 用 `ONScripter-EN` | 只有 SDL **1.2** API，BananaOS 只有 SDL2；而且没有 GBK，中文汉化包跑不了 |
| 自己写 ONS 引擎 | 没必要，Yuri 版已经把内核做完了 |

所以走这条：**SDL 跑 headless（`dummy` 驱动，只做内存合成）→ 后端自己拿一个 DRM fd 管两个 CRTC。**

```
ONScripter 引擎
   └─ flushDirect()  ← 唯一呈现出口，补丁挂在这里
        ├─ SDL_RenderPresent()        （dummy，画到内存，谁都不看）
        └─ banana_display_present()   （读 accumulation_surface → 上屏 DRM）
```

## 目录

```
apply_patches.py            把 src/* 拷进上游 + 改 3 个文件（幂等，锚点找不到就报错退出）
src/display_banana.cpp      双屏 DRM 后端 + evdev 输入线程（引擎用）
src/display_banana.h
ui/ons-ui.cpp               像素风启动器（界面用）
ports/ONS模拟器.sh          Ports 入口，只是 exec ons-ui
previews/                   CI 渲染的界面效果图
.github/workflows/build.yml CI：界面预览 + x86 冒烟 + aarch64 打包
```

## 补丁动了上游什么

只有 4 处，都很浅：

1. `onscripter_main.cpp` — `setenv("SDL_VIDEODRIVER", ... "dummy", 0)`
2. `ONScripter.cpp` — `#include "display_banana.h"`
3. `ONScripter.cpp` — 逻辑尺寸确定后 `banana_display_open()` + `banana_input_start()`
4. `ONScripter.cpp` — `flushDirect()` 末尾 `banana_display_present()`
5. `CMakeLists.txt` — 源码列表 + `BANANA_DRM` 开关（链 `drm`、补 libdrm 的 include）

## 安装（免刷机，两步）

从 CI 的 `ons-loader-full` artifact 拿 zip（或自己构建）：

1. 解压后把整个 `ons` 文件夹复制到 TF 卡数据分区根目录，即 **`/data/ons/`**
2. 把 `ons/ONS模拟器.sh` 复制到 **`roms/ports/`**

然后在掌机主界面进 **Ports** → 打开「ONS模拟器」。

游戏放在 `/roms/ons/<游戏名>/`，一个游戏一个文件夹（里面要有 `nscript.dat` 或 `arc.nsa`）。
想自定义显示名，在游戏目录放一个 `title.txt` 写一行中文名。

按键：`A` 启动 / `X` 设置 / `B` 退出，方向键选，设置里左右改值。

## 三个界面

| | |
|---|---|
| ![空列表](previews/ons-ui-empty.png) | ![启动转场](previews/ons-ui-launch.png) |
| 没找到游戏时告诉你该放哪 | 启动转场，先还 CRTC 再交引擎 |
| ![版本锁](previews/ons-ui-mismatch.png) | |
| 系统版本没适配就锁住，不给黑屏 | |

## 构建

### 界面（x86 上直接出效果图，不需要设备）

```bash
g++ -O2 -std=c++17 -DPREVIEW_ONLY ui/ons-ui.cpp \
  -I/usr/include/freetype2 -lfreetype -o ons-ui-preview

# 字体先放好：assets/fusion-pixel-12px-proportional-zh_hans.ttf
#   （从 BananaLinux 仓库 ui/assets/rnds/fonts/ 取）
./ons-ui-preview --preview list.ppm list      # list / settings / launch / empty / mismatch
```

### 引擎（本地 x86 验证）

```bash
git clone --depth 1 --branch v0.7.7beta https://github.com/YuriSizuku/OnscripterYuri.git upstream
python3 apply_patches.py upstream

sudo apt install libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev libsdl2-mixer-dev \
                 libdrm-dev liblua5.4-dev libjpeg-dev libbz2-dev libfontconfig1-dev

cmake -B upstream/build -S upstream -DBANANA_DRM=ON
cmake --build upstream/build -j$(nproc)
```

没有 DRM 设备也能编、能跑：后端会打印 `bananaons: open /dev/dri/card0: ...` 然后安静退出，
引擎照常在 headless 下跑（CI 的冒烟就是这么测的）。

### aarch64

直接让 CI 出（推 tag / 手动 dispatch 都行）。本地的话见 `.github/workflows/build.yml` 的 `aarch64` job：
复用上游官方 `thirdparty_build.tar.gz`（里面已有 aarch64 静态 SDL2 全家桶），
再从 ports 解包 arm64 的 `libdrm` / `libfreetype`。

产物依赖极简：

```
onsyuri : libdrm.so.2 / libm.so.6 / libc.so.6 / ld-linux-aarch64.so.1
ons-ui  : libdrm.so.2 / libfreetype.so.6 / libstdc++.so.6 / libgcc_s.so.1 / libc.so.6
```

SDL2 / image / ttf / mixer / lua / jpeg / bz2 全部静态链进 `onsyuri`；
`ons-ui` 的外部依赖跟 BananaOS 自带的 `banana-ui` 是同一套，设备上都有。

## 环境变量

| 变量 | 默认 | 说明 |
|---|---|---|
| `BANANA_VIDEO_DRIVER` | `dummy` | SDL 视频驱动。software renderer 需要 window surface，`dummy` 有；`offscreen` 不保证 |
| `BANANA_DRM_DEV` | `/dev/dri/card0` | DRM 设备 |
| `BANANA_TOUCH_MATCH` | `fe5e0000` | 触摸设备匹配（/sys 路径或设备名），找不到再退到 `goodix` |
| `BANANA_STRETCH` | `0` | 上屏等比居中（0）还是拉伸铺满（1） |
| `BANANA_ENC` | `gbk` | 剧本编码（启动器会自己传 `--enc:`） |

## 状态

**M0（当前）**：上屏出游戏画面（等比缩放居中），下屏是启动器（游戏列表 / 设置 / 启动）。
CI 三个 job 全绿：界面预览、x86 编译+冒烟、aarch64 交叉编译+打包。

**M1**：下屏在游戏运行时接真实内容（存档/回顾）。**不改引擎一行**——
ONS 的对话框位置由剧本 `textwindow` 决定，是画面上的固定矩形，在视频层裁剪就能做「上画下字」。

**M2**：pageflip 防撕裂、逐字显示、多存档槽。

## 许可证

GPL-2.0-only。上游 ONScripter-Yuri 是 GPL-2.0，链接它的产物也是 GPL-2.0。
