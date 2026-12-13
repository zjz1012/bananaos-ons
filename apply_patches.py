#!/usr/bin/env python3
"""把 BananaOS 双屏后端打进上游 ONScripter-Yuri 源码树。

用法:  python3 apply_patches.py <onsyuri 源码根目录>
幂等：已经打过就跳过；锚点找不到就报错退出（不静默改错）。
"""
import pathlib
import shutil
import sys

HERE = pathlib.Path(__file__).resolve().parent
SRC = HERE / "src"


def read_exact(path: pathlib.Path) -> str:
    # newline="" 避免 Windows 下把 LF 全部转成 CRLF
    with open(path, "r", encoding="utf-8", newline="") as f:
        return f.read()


def write_exact(path: pathlib.Path, text: str) -> None:
    with open(path, "w", encoding="utf-8", newline="") as f:
        f.write(text)


def patch(path: pathlib.Path, pairs):
    text = read_exact(path)
    for old, new, tag in pairs:
        if new in text:
            print("  skip  %s (已打过)" % tag)
            continue
        n = text.count(old)
        if n != 1:
            print("  FAIL  %s: 锚点命中 %d 次（应为 1）" % (tag, n))
            sys.exit(1)
        text = text.replace(old, new, 1)
        print("  ok    %s" % tag)
    write_exact(path, text)


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    root = pathlib.Path(sys.argv[1]).resolve()
    ons = root / "src" / "onsyuri"
    if not (ons / "ONScripter.cpp").is_file():
        print("不是 ONScripter-Yuri 源码树: %s" % root)
        return 2

    # 1. 把后端源码放进引擎源码目录（CMake 的 ONSYURI_CODE 里只写相对路径）
    for name in ("display_banana.h", "display_banana.cpp"):
        shutil.copy2(SRC / name, ons / name)
        print("  copy  src/%s" % name)

    # 2. main：SDL 的视频驱动只能靠环境变量选。用 dummy 而不是 offscreen ——
    #    software renderer 需要 window surface，dummy 实现了 CreateWindowFramebuffer，
    #    offscreen 不保证有。setenv 第三参 0 = 不覆盖，外部设了就听外部的。
    patch(ons / "onscripter_main.cpp", [(
        "int main(int argc, char *argv[])\n{\n",
        "int main(int argc, char *argv[])\n{\n"
        "#ifdef BANANA_DRM\n"
        "    /* 出图交给 display_banana，SDL 只做内存合成 */\n"
        "    setenv(\"SDL_VIDEODRIVER\",\n"
        "           getenv(\"BANANA_VIDEO_DRIVER\") ? getenv(\"BANANA_VIDEO_DRIVER\") : \"dummy\", 0);\n"
        "#endif\n",
        "main: headless video driver",
    )])

    # setenv 需要 <cstdlib>
    main_cpp = ons / "onscripter_main.cpp"
    t = read_exact(main_cpp)
    if "#include <cstdlib>" not in t:
        t = t.replace("int main(int argc, char *argv[])",
                      "#include <cstdlib>\n\nint main(int argc, char *argv[])", 1)
        write_exact(main_cpp, t)
        print("  ok    main: #include <cstdlib>")

    # 3. ONScripter.cpp：头文件
    patch(ons / "ONScripter.cpp", [(
        '#include "ONScripter.h"\n',
        '#include "ONScripter.h"\n#include "display_banana.h"\n',
        "ONScripter: include display_banana.h",
    ), (
        # 窗口建好、逻辑尺寸确定后，开两个 panel 并起输入线程
        "    dirty_rect.setDimension(screen_width, screen_height);\n",
        "    dirty_rect.setDimension(screen_width, screen_height);\n"
        "\n"
        "#ifdef BANANA_DRM\n"
        "    banana_display_open(screen_width, screen_height);\n"
        "    banana_input_start();\n"
        "#endif\n",
        "ONScripter: open panels + input",
    ), (
        # 所有呈现的唯一出口：flushDirect 的结尾
        "        SDL_RenderCopy(renderer, texture, NULL, &render_view_rect);\n"
        "    }\n"
        "#endif\n"
        "    SDL_RenderPresent(renderer);\n"
        "}\n",
        "        SDL_RenderCopy(renderer, texture, NULL, &render_view_rect);\n"
        "    }\n"
        "#endif\n"
        "    SDL_RenderPresent(renderer);\n"
        "\n"
        "#ifdef BANANA_DRM\n"
        "    banana_display_present((const uint32_t *)accumulation_surface->pixels,\n"
        "                           accumulation_surface->pitch,\n"
        "                           rect.x, rect.y, rect.w, rect.h);\n"
        "#endif\n"
        "}\n",
        "ONScripter: present to DRM panels",
    )])

    # 4. CMake：源码列表 + Linux 构建尾部接 drm
    cm = root / "CMakeLists.txt"
    patch(cm, [(
        "    src/onsyuri/builtin_dll/ONScripter_effect_trig.cpp\n)\n",
        "    src/onsyuri/builtin_dll/ONScripter_effect_trig.cpp\n"
        "    src/onsyuri/display_banana.cpp\n)\n",
        "CMake: add display_banana.cpp",
    ), (
        # config_linux 的 endfunction() 前挂上 BANANA_DRM
        "    endif()\n\nendfunction()\n\nfunction(config_darwin TARGET_NAME)",
        "    endif()\n"
        "\n"
        "    if(BANANA_DRM)\n"
        "        message(\"BananaOS dual-screen backend enabled\")\n"
        "        target_compile_definitions(${TARGET_NAME} PRIVATE BANANA_DRM)\n"
        "        # libdrm 的头装在 <prefix>/include/libdrm/ 下：xf86drm.h 里 #include <drm.h>，\n"
        "        # 不加这一层 -I 就会报 drm.h not found。\n"
        "        if(STATIC_PORT_ROOT)\n"
        "            target_include_directories(${TARGET_NAME} PRIVATE\n"
        "                ${STATIC_PORT_ROOT}/include\n"
        "                ${STATIC_PORT_ROOT}/include/libdrm)\n"
        "        elseif(CMAKE_SYSROOT)\n"
        "            target_include_directories(${TARGET_NAME} PRIVATE\n"
        "                ${CMAKE_SYSROOT}/include\n"
        "                ${CMAKE_SYSROOT}/include/libdrm)\n"
        "        else()\n"
        "            include(FindPkgConfig)\n"
        "            pkg_check_modules(BANANA_LIBDRM QUIET libdrm)\n"
        "            if(BANANA_LIBDRM_FOUND)\n"
        "                target_include_directories(${TARGET_NAME} PRIVATE\n"
        "                    ${BANANA_LIBDRM_INCLUDE_DIRS})\n"
        "            else()\n"
        "                target_include_directories(${TARGET_NAME} PRIVATE /usr/include/libdrm)\n"
        "            endif()\n"
        "        endif()\n"
        "        target_link_libraries(${TARGET_NAME} PRIVATE drm)\n"
        "    endif()\n"
        "\n"
        "endfunction()\n\nfunction(config_darwin TARGET_NAME)",
        "CMake: BANANA_DRM switch",
    )])

    print("\n补丁完成。")
    return 0


if __name__ == "__main__":
    sys.exit(main())
