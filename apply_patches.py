#!/usr/bin/env python3
"""把 BananaOS 双屏后端打进上游 ONScripter-Yuri 源码树。

用法:  python3 apply_patches.py <onsyuri 源码根目录>
幂等：已经打过就跳过；锚点找不到就报错退出（不静默改错）。
"""
import pathlib
import re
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

    # 4. coding2utf16.h：GBK 的中文串在 UTF-8 源文件里是 3 字节/字，
    #    上游这些缓冲区是按 Shift-JIS 的 2 字节算的（SJIS 分支刚好卡满），
    #    GBK 分支的 strcpy 全部越界。目标是静态数组、大小编译期已知，
    #    Ubuntu 的 GCC 默认 -D_FORTIFY_SOURCE ⇒ __strcpy_chk 直接 __chk_fail
    #    ⇒ SIGABRT(6)，表现就是「进游戏闪退」，日志里只有一行
    #    *** buffer overflow detected ***。
    #    实测越界 7 处：num_str +7 / START_KINSOKU +15 / END_KINSOKU +4 /
    #    SAVE_MENU +1 / LOAD_MENU +1 / MSG_EXIST +4 / MSG_EMPTY +12。
    #    数组都按 GBK 实际需要再留一倍余量；全仓没有代码依赖这些 sizeof。
    coding_h = ons / "coding2utf16.h"
    fortify_fix = {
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
    t = read_exact(coding_h)
    changed = 0
    for name, size in fortify_fix.items():
        pat = re.compile(r"(char\s+(?:\w+::)?" + name + r"\[)(\d+)(\])")
        t2, n = pat.subn(lambda m: m.group(1) + str(size) + m.group(3), t)
        if n == 1 and t2 != t:
            changed += 1
        t = t2
    write_exact(coding_h, t)
    print("  ok    coding2utf16.h: 放大 %d 个缓冲区（GBK 三字节）" % changed)

    # 定义在 .cpp 里还有一份尺寸，两份必须一致，否则编译期就冲突。
    coding_c = ons / "coding2utf16.cpp"
    t = read_exact(coding_c)
    changed = 0
    for name, size in fortify_fix.items():
        pat = re.compile(r"(Coding2UTF16::" + name + r"\[)(\d+)(\])")
        t2, n = pat.subn(lambda m: m.group(1) + str(size) + m.group(3), t)
        if n == 1 and t2 != t:
            changed += 1
        t = t2
    write_exact(coding_c, t)
    print("  ok    coding2utf16.cpp: 同步 %d 个定义" % changed)

    # 5. 崩了要留调用栈。之前只有一行 *** buffer overflow detected ***，
    #    到底哪一处越界全靠猜。用 constructor 注册，不动 main ——
    #    改 main 的锚点会和上面那条 setenv 补丁互相踩（踩过一次）。
    #    栈里的函数名靠 -rdynamic（CI 里加 CMAKE_EXE_LINKER_FLAGS）。
    patch(ons / "onscripter_main.cpp", [(
        '#include "version.h"\n#include "stdlib.h"\n',
        '#include "version.h"\n#include "stdlib.h"\n'
        "\n"
        "#ifdef BANANA_DRM\n"
        "#include <csignal>\n"
        "#include <cstdio>\n"
        "#include <execinfo.h>\n"
        "#include <unistd.h>\n"
        "\n"
        "static void banana_fatal_signal(int sig)\n"
        "{\n"
        "    void *bt[48];\n"
        "    int n = backtrace(bt, 48);\n"
        "    fprintf(stderr, \"\\n=== 引擎收到信号 %d，调用栈（新到旧）===\\n\", sig);\n"
        "    backtrace_symbols_fd(bt, n, 2);\n"
        "    fprintf(stderr, \"=== 栈结束 ===\\n\");\n"
        "    _exit(128 + sig);\n"
        "}\n"
        "\n"
        "/* 在 main 之前装上：abort/段错误都翻成可读的栈，别让人对着信号号猜 */\n"
        "__attribute__((constructor)) static void banana_install_fatal_handler()\n"
        "{\n"
        "    signal(SIGABRT, banana_fatal_signal);\n"
        "    signal(SIGSEGV, banana_fatal_signal);\n"
        "    signal(SIGBUS, banana_fatal_signal);\n"
        "    signal(SIGFPE, banana_fatal_signal);\n"
        "}\n"
        "#endif\n",
        "main: fatal signal backtrace",
    )])

    # 6. CMake：源码列表 + Linux 构建尾部接 drm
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
    ), (
        # MinSizeRel 分支在链接时带了 "-s"（strip -s），符号表和行号表全被抹掉。
        # 结果就是设备崩了只有 +0x8be0c 这种裸偏移，一轮上机只能换一串地址回来。
        # 只留 -flto（代码生成不变，布局不变），去掉 -s。
        '        target_link_options(${TARGET_NAME} PRIVATE "-s" "-flto")',
        '        target_link_options(${TARGET_NAME} PRIVATE "-flto")',
        "CMake: keep symbols (drop -s)",
    )])

    print("\n补丁完成。")
    return 0


if __name__ == "__main__":
    sys.exit(main())
