# bananaos-ons — ONScripter 在 BananaOS 双屏掌机上的后端

给 [ONScripter-Yuri](https://github.com/YuriSizuku/OnscripterYuri)（GPL-2.0）加一个 **BananaOS 双屏输出后端**，
让 ONS 引擎在 RG DS Plus 这类上下双屏掌机上把画面出到 DRM，而不是 SDL 窗口。

**本仓库不含上游源码**。它是一个补丁集：`apply_patches.py` 把后端打进上游源码树，CI 里现场拉上游、打补丁、编译。

---

## 为什么要这么绕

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
apply_patches.py         把 src/* 拷进上游 + 改 3 个文件（幂等，锚点找不到就报错退出）
src/display_banana.cpp   双屏 DRM 后端 + evdev 输入线程
src/display_banana.h     对外接口
launch.sh                设备上启动脚本
.github/workflows/build.yml  CI：x86_64 冒烟 + aarch64 交叉编译
```

## 补丁动了上游什么

只有 4 处，都很浅：

1. `onscripter_main.cpp` — `setenv("SDL_VIDEODRIVER", ... "dummy", 0)`
2. `ONScripter.cpp` — `#include "display_banana.h"`
3. `ONScripter.cpp` — 逻辑尺寸确定后 `banana_display_open()` + `banana_input_start()`
4. `ONScripter.cpp` — `flushDirect()` 末尾 `banana_display_present()`
5. `CMakeLists.txt` — 源码列表 + `BANANA_DRM` 开关（链 `drm`）

## 构建

### 本地 x86_64（验证代码）

```bash
git clone --depth 1 --branch v0.7.7beta https://github.com/YuriSizuku/OnscripterYuri.git upstream
python3 apply_patches.py upstream

sudo apt install libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev libsdl2-mixer-dev \
                 libdrm-dev liblua5.4-dev libjpeg-dev libbz2-dev libfontconfig1-dev

cmake -B upstream/build -S upstream -DBANANA_DRM=ON
cmake --build upstream/build -j$(nproc)
```

没有 DRM 设备也能编译、能跑：后端会打印 `bananaons: open /dev/dri/card0: ...` 然后安静退出，
引擎照常在 headless 下跑（这就是 CI 的冒烟测试）。

### aarch64（给掌机）

```bash
curl -fsSLO https://github.com/YuriSizuku/OnscripterYuri/releases/download/v0.6/thirdparty_build.tar.gz
tar xzf thirdparty_build.tar.gz -C upstream      # 上游官方预编译的静态 SDL2 全家桶

PORT=$PWD/upstream/thirdparty/build/arch_linuxa64
cmake -B upstream/build_a64 -S upstream \
  -DCMAKE_BUILD_TYPE=MinSizeRel \
  -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc \
  -DCMAKE_CXX_COMPILER=aarch64-linux-gnu-g++ \
  -DCMAKE_SYSROOT=$PORT -DSTATIC_PORT_ROOT=$PORT \
  -DBANANA_DRM=ON
cmake --build upstream/build_a64 -j$(nproc)
```

也可以直接让 CI 产出（推 tag / 手动 dispatch 都行，artifact 名 `onsyuri-aarch64-bananaos`）。

## 设备上跑

```bash
./launch.sh /roms/ons/某游戏
```

环境变量：

| 变量 | 默认 | 说明 |
|---|---|---|
| `BANANA_VIDEO_DRIVER` | `dummy` | SDL 视频驱动。software renderer 需要 window surface，`dummy` 有；`offscreen` 不保证 |
| `BANANA_DRM_DEV` | `/dev/dri/card0` | DRM 设备 |
| `BANANA_TOUCH_MATCH` | `fe5e0000` | 触摸设备匹配（/sys 路径或设备名），找不到再退到 `goodix` |
| `BANANA_ENC` | `gbk` | 剧本编码 |

按键：A / Enter 推进，B / Esc 开 ONS 系统菜单，方向键，Home 退出。

## 状态

**M0（当前）**：上屏出游戏画面（等比缩放居中），下屏是静态色块面板，触摸/按键已接通。
验证标准 = CI 的 x86_64 冒烟绿 + aarch64 产物能起。

**M1**：下屏接真实内容。**不改引擎一行**——ONS 的对话框位置由剧本 `textwindow` 决定，是画面上的固定矩形，
在视频层裁剪就能做「上画下字」。

**M2**：存档/设置界面双屏适配、pageflip 防撕裂、逐字显示。

## 许可证

GPL-2.0-only。上游 ONScripter-Yuri 是 GPL-2.0，链接它的产物也是 GPL-2.0。
