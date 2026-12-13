#!/bin/sh
# 在 aarch64 容器里跑：编一套「带 kmsdrm 的 SDL2」，再把 onsyuri 静态链上去。
#
# 为什么必须自己编 SDL2：
#   Debian/Ubuntu 的 libSDL2 都不带 kmsdrm（实测：Debian 2.32.4 的 .so 里
#   连 "kmsdrm" 这个字符串都没有），上游官方预编译包也一样。
#   其它掌机的 ONS 端口之所以能单屏直出，就是因为它们的发行版/端口
#   自己编了 kmsdrm 版本的 SDL2。我们按同样做法来。
#
# 用法（容器内）: sh tools/build_native_kms.sh <仓库根> <输出目录>
set -e

REPO=${1:-/w}
OUT=${2:-/out}
SDL_VER=${SDL_VER:-2.32.0}
PORT=/opt/onsport

echo "=== 1. 依赖 ==="
apt-get update -qq
apt-get install -y -qq --no-install-recommends \
    build-essential cmake pkg-config curl ca-certificates python3 git \
    libdrm-dev libgbm-dev libegl1-mesa-dev libgles2-mesa-dev \
    libasound2-dev libudev-dev
echo "SDL2 构建依赖装好"

echo "=== 2. 上游源码 / 预编译静态库 ==="
cd "$REPO"
if [ ! -d upstream ]; then
    git clone --depth 1 --branch "${ONSYURI_TAG:-v0.7.7beta}" \
        "${ONSYURI_REPO:-https://github.com/YuriSizuku/OnscripterYuri.git}" upstream
fi
if [ ! -d upstream/thirdparty/build/arch_linuxa64 ]; then
    curl -fsSL -o /tmp/tp.tar.gz "${THIRDPARTY_URL}"
    tar xzf /tmp/tp.tar.gz -C upstream
fi
test -d upstream/thirdparty/build/arch_linuxa64 \
    || { echo "FAIL: 没有 arch_linuxa64 静态依赖"; exit 1; }

# GBK 分支 3 字节/字，上游按 SJIS 2 字节算大小，7 处 strcpy 越界。
# Debian 的 gcc 在 -O2 下默认开 fortify，不修就 __chk_fail → SIGABRT。
python3 tools/fortify_fix.py upstream/src/onsyuri

echo "=== 3. 编 SDL2（静态 + kmsdrm） ==="
mkdir -p /opt/sdlroot
rm -rf "/tmp/SDL2-$SDL_VER" /tmp/sdl2build
if [ ! -f "/tmp/SDL2-$SDL_VER.tar.gz" ]; then
    curl -fsSL -o "/tmp/SDL2-$SDL_VER.tar.gz" \
        "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VER/SDL2-$SDL_VER.tar.gz"
fi
tar xzf "/tmp/SDL2-$SDL_VER.tar.gz" -C /tmp

# 先把上游的静态依赖（ttf/image/mixer/jpeg/bz2/lua）铺到 PORT，
# 再让我们的 SDL2 覆盖上去：头文件必须是 2.32 的，库必须是带 kmsdrm 的。
mkdir -p "$PORT"
cp -r upstream/thirdparty/build/arch_linuxa64/. "$PORT/"

cmake -S "/tmp/SDL2-$SDL_VER" -B /tmp/sdl2build \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PORT" \
    -DSDL_SHARED=OFF -DSDL_STATIC=ON \
    -DSDL_KMSDRM=ON -DSDL_KMSDRM_SHARED=ON \
    -DSDL_VIDEO_X11=OFF -DSDL_VIDEO_WAYLAND=OFF \
    -DSDL_PULSEAUDIO=OFF -DSDL_PIPEWIRE=OFF -DSDL_JACK=OFF -DSDL_SNDIO=OFF \
    -DSDL_ALSA=ON -DSDL_LIBUDEV=ON -DSDL_HIDAPI=OFF
cmake --build /tmp/sdl2build -j"$(nproc)"
cmake --install /tmp/sdl2build

echo "=== 4. 断言：SDL2 里真的有 kmsdrm ==="
for lib in "$PORT"/lib/libSDL2.a "$PORT"/lib/libSDL2.so*; do
    [ -f "$lib" ] || continue
    n=$(grep -ac "kmsdrm" "$lib" || true)
    echo "  $(basename "$lib"): kmsdrm 命中 $n"
done
if ! grep -aq kmsdrm "$PORT/lib/libSDL2.a"; then
    echo "FAIL: 编出来的 SDL2 里没有 kmsdrm（CMake 的 CheckKMSDRM 大概没通过）"
    grep -i "kmsdrm\|egl" /tmp/sdl2build/CMakeCache.txt | head -20
    exit 1
fi
echo "OK: SDL2 带 kmsdrm"

echo "=== 5. 编 onsyuri（静态端口模式） ==="
rm -rf /tmp/onsbuild
cmake -S upstream -B /tmp/onsbuild \
    -DCMAKE_BUILD_TYPE=Release \
    -DSTATIC_PORT_ROOT="$PORT" \
    -DCMAKE_C_FLAGS="-O2 -Wno-error" \
    -DCMAKE_CXX_FLAGS="-O2 -Wno-error"
cmake --build /tmp/onsbuild -j"$(nproc)"

BIN=/tmp/onsbuild/onsyuri
test -x "$BIN" || { echo "FAIL: 没产物"; exit 1; }

echo "=== 6. 验产物 ==="
ls -lh "$BIN"
head -c 4 "$BIN" | od -An -tx1
echo "--- 动态依赖（应该只有 libc/libm/dlopened 的三个） ---"
readelf -d "$BIN" | grep NEEDED || true
echo "--- kmsdrm 是否进了二进制（静态链的 SDL2） ---"
if grep -aq kmsdrm "$BIN"; then echo "OK: 二进制里有 kmsdrm"; else echo "FAIL: 二进制里没有 kmsdrm"; exit 1; fi

mkdir -p "$OUT"
cp "$BIN" "$OUT/onsyuri"
chmod 755 "$OUT/onsyuri"
ls -l "$OUT"
echo "DONE"
