// ons-ui.cpp — BananaOS 像素风 ONScripter 启动器
//
// 技术栈照 pinyin-ui 的模子：自绘 Canvas + FreeType + DRM dumb buffer + evdev。
// 逻辑画布固定 640x480，blit 时缩放到实际 panel。
// 带 --preview 离屏渲染，CI 里能直接出效果图。
//
// 着色沿用 pinyin-ui 的 Tokyo Night 一套（0x1E2233 / 0xF5C542 / 0x7AA2F7 …），
// 保证跟 BananaOS 其他外挂界面是同一个视觉语言。

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <ctime>
#include <string>
#include <vector>
#include <utility>
#include <fstream>
#include <algorithm>
#include <unistd.h>
#include <fcntl.h>
#include <csignal>
#include <sys/stat.h>

#include <ft2build.h>
#include FT_FREETYPE_H

#ifndef PREVIEW_ONLY
#include <dirent.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <linux/input.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#endif

// ---------------------------------------------------------------- 日志
// 用户拿到的现场证据一直是"卡根那份 launch.log"，而 ui.log 在 ons 目录里，
// 经常没被捞出来。所有日志除了走 stderr（freopen 到 ons/ui.log），
// 再镜像一份到卡根 /roms/ons-ui.log —— 插电脑就能看见。
static FILE *gCardLog = nullptr;   // 卡根镜像（插电脑可见）
static FILE *gFileLog = nullptr;    // 自己目录下的 ui.log
#define LOGF(...)                                          \
    do {                                                   \
        std::fprintf(stderr, __VA_ARGS__);                  \
        if (gFileLog) std::fprintf(gFileLog, __VA_ARGS__);  \
        if (gCardLog) std::fprintf(gCardLog, __VA_ARGS__);  \
    } while (0)

// ---------------------------------------------------------------- 配色
namespace color {
constexpr uint32_t bg          = 0x1E2233;
constexpr uint32_t grid        = 0x252A40;
constexpr uint32_t panel       = 0x24283B;
constexpr uint32_t panelDeep   = 0x1A1E2E;
constexpr uint32_t border      = 0x565F89;
constexpr uint32_t borderSoft  = 0x3B4261;
constexpr uint32_t borderInner = 0x414868;

constexpr uint32_t gold        = 0xF5C542;
constexpr uint32_t goldDim     = 0x8A6E28;
constexpr uint32_t blue        = 0x7AA2F7;
constexpr uint32_t cyan        = 0x73DACA;
constexpr uint32_t green       = 0x9ECE6A;
constexpr uint32_t red         = 0xF7768E;
constexpr uint32_t magenta     = 0xBB9AF7;

constexpr uint32_t textHi      = 0xE0E6FF;
constexpr uint32_t text        = 0xC0CAF5;
constexpr uint32_t textDim     = 0x9AA5CE;
constexpr uint32_t textMute    = 0x787C99;
constexpr uint32_t ink         = 0x1A1B26;
} // namespace color

static constexpr int W = 640;
static constexpr int H = 480;

// 列表可视行数。4 行 x 62 比 5 行 x 52 舒展：后者名字(24px)和路径(12px)
// 之间只剩 3px，视觉上贴在一起。
static constexpr int kRows = 4;
static constexpr int kRowH = 62;

// 布局骨架（外框 24..456）
//   header  44..102
//   list    112..360
//   status  366
//   buttons 388..428
static constexpr int kListY = 112;
static constexpr int kListH = kRows * kRowH;   // 248
static constexpr int kStatusY = 366;
static constexpr int kBtnY = 388;
static constexpr int kBtnH = 40;

/* 长按判据：>= 这个时长算"返回"，小于算"确认"。
 * 不认 A/B 键码 —— 这台机器是 Nintendo 布局，物理 A 发 BTN_EAST，
 * 写死键码就会变成"按 A 直接退出"。改成按时长区分，任何映射都能用。 */
static constexpr long long kLongPressMs = 800;

/* 二进制自己报版本。更新外挂时"文件存在"不等于"文件是新的"，
 * 屏幕和日志里能读到版本号，才不用在 PC 上猜时间戳。 */
static constexpr const char *kUiVersion = "ons-ui 2026-12-14.13";

/* 字号只允许 12 的倍数：Fusion Pixel 是 12px 设计的像素字体，
 * 12/24/36 是整数倍放大，锐利；14/15/17/18 这类会糊。 */
namespace fs {
constexpr int small = 12;
constexpr int big = 24;
constexpr int huge = 36;
} // namespace fs

// ---------------------------------------------------------------- Canvas
struct Canvas {
    int w = W, h = H;
    std::vector<uint32_t> px;
    Canvas(int w_ = W, int h_ = H) : w(w_), h(h_), px(size_t(w_) * h_, 0xFF1E2233) {}

    inline void blendPixel(int x, int y, uint32_t argb, uint8_t alpha) {
        if (x < 0 || x >= w || y < 0 || y >= h || alpha == 0) return;
        uint32_t &dst = px[size_t(y) * w + x];
        if (alpha == 255) { dst = 0xFF000000 | (argb & 0xFFFFFF); return; }
        uint32_t sr = (argb >> 16) & 0xFF, sg = (argb >> 8) & 0xFF, sb = argb & 0xFF;
        uint32_t dr = (dst >> 16) & 0xFF, dg = (dst >> 8) & 0xFF, db = dst & 0xFF;
        uint32_t ia = 255 - alpha;
        dst = 0xFF000000 | (((sr * alpha + dr * ia) / 255) << 16) |
              (((sg * alpha + dg * ia) / 255) << 8) | ((sb * alpha + db * ia) / 255);
    }

    void fillRect(int x, int y, int rw, int rh, uint32_t col, uint8_t alpha = 255) {
        for (int j = std::max(0, y); j < std::min(h, y + rh); ++j)
            for (int i = std::max(0, x); i < std::min(w, x + rw); ++i)
                blendPixel(i, j, col, alpha);
    }

    void strokeRect(int x, int y, int rw, int rh, int t, uint32_t col) {
        fillRect(x, y, rw, t, col);
        fillRect(x, y + rh - t, rw, t, col);
        fillRect(x, y, t, rh, col);
        fillRect(x + rw - t, y, t, rh, col);
    }

    void fillRoundRect(int x, int y, int rw, int rh, int r, uint32_t col, uint8_t alpha = 255) {
        for (int j = y; j < y + rh; ++j)
            for (int i = x; i < x + rw; ++i) {
                int dx = 0, dy = 0;
                if (i < x + r) dx = (x + r) - i; else if (i >= x + rw - r) dx = i - (x + rw - r - 1);
                if (j < y + r) dy = (y + r) - j; else if (j >= y + rh - r) dy = j - (y + rh - r - 1);
                if (dx * dx + dy * dy <= r * r) blendPixel(i, j, col, alpha);
            }
    }

    void strokeRoundRect(int x, int y, int rw, int rh, int r, int t, uint32_t col) {
        for (int j = y; j < y + rh; ++j)
            for (int i = x; i < x + rw; ++i) {
                int dx = 0, dy = 0;
                if (i < x + r) dx = (x + r) - i; else if (i >= x + rw - r) dx = i - (x + rw - r - 1);
                if (j < y + r) dy = (y + r) - j; else if (j >= y + rh - r) dy = j - (y + rh - r - 1);
                if (dx * dx + dy * dy > r * r) continue;
                int ix = x + t, iy = y + t, iw = rw - 2 * t, ih = rh - 2 * t, ir = std::max(0, r - t);
                bool inner = false;
                if (i >= ix && i < ix + iw && j >= iy && j < iy + ih) {
                    int idx = 0, idy = 0;
                    if (i < ix + ir) idx = (ix + ir) - i; else if (i >= ix + iw - ir) idx = i - (ix + iw - ir - 1);
                    if (j < iy + ir) idy = (iy + ir) - j; else if (j >= iy + ih - ir) idy = j - (iy + ih - ir - 1);
                    if (idx * idx + idy * idy <= ir * ir) inner = true;
                }
                if (!inner) blendPixel(i, j, col, 255);
            }
    }

    /* 左圆右方的胶囊，给标签用 */
    void pill(int x, int y, int rw, int rh, uint32_t fill, uint32_t line) {
        fillRoundRect(x, y, rw, rh, rh / 2, fill);
        if (line) strokeRoundRect(x, y, rw, rh, rh / 2, 1, line);
    }

    /* 手绘三角：像素字体里没有 ‹ › 这类字形，画出来更稳。
     * dir: 0 尖朝左  1 尖朝右
     * 形状是「中间最宽、两端收到 1px」—— 距离要按到中线的距离算，
     * 按到端点的距离算会画成空心菱形。 */
    void triangle(int x, int y, int size, int dir, uint32_t col) {
        int half = size / 2;
        for (int j = 0; j < size; ++j) {
            int dist = (j < half) ? (half - j) : (j - half + 1);
            int len = half - dist + 1;
            if (len <= 0) continue;
            if (dir == 0) fillRect(x + half - len, y + j, len, 1, col);
            else fillRect(x + half, y + j, len, 1, col);
        }
    }

    /* 背景那层 16px 网格 */
    void gridBg() {
        fillRect(0, 0, w, h, color::bg);
        for (int y = 0; y < h; y += 16) fillRect(0, y, w, 1, color::grid);
        for (int x = 0; x < w; x += 16) fillRect(x, 0, 1, h, color::grid);
    }
};

// ---------------------------------------------------------------- 文字
static std::vector<uint32_t> utf8Decode(const std::string &s) {
    std::vector<uint32_t> out;
    size_t i = 0;
    while (i < s.size()) {
        uint8_t c = (uint8_t)s[i];
        uint32_t cp = 0;
        if (c < 0x80) { cp = c; i += 1; }
        else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) { cp = ((c & 0x1F) << 6) | (s[i+1] & 0x3F); i += 2; }
        else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) { cp = ((c & 0x0F) << 12) | ((s[i+1] & 0x3F) << 6) | (s[i+2] & 0x3F); i += 3; }
        else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) { cp = ((c & 0x07) << 18) | ((s[i+1] & 0x3F) << 12) | ((s[i+2] & 0x3F) << 6) | (s[i+3] & 0x3F); i += 4; }
        else { i += 1; continue; }
        out.push_back(cp);
    }
    return out;
}

struct Font {
    FT_Library lib = nullptr;
    FT_Face face = nullptr;

    bool load(const std::string &path) {
        return FT_Init_FreeType(&lib) == 0 && FT_New_Face(lib, path.c_str(), 0, &face) == 0;
    }

    int measure(const std::string &text, int px) {
        if (!face) return 0;
        FT_Set_Pixel_Sizes(face, 0, px);
        int w = 0;
        for (uint32_t cp : utf8Decode(text))
            if (FT_Load_Char(face, cp, FT_LOAD_DEFAULT) == 0) w += face->glyph->advance.x >> 6;
        return w;
    }

    /* align: 0 左 1 居中 2 右（相对 x） */
    void draw(Canvas &cv, const std::string &text, int x, int y, int px, uint32_t col, int align = 0) {
        if (!face) return;
        FT_Set_Pixel_Sizes(face, 0, px);
        int tw = measure(text, px);
        if (align == 1) x -= tw / 2;
        else if (align == 2) x -= tw;
        int penX = x, baseY = y + px;
        for (uint32_t cp : utf8Decode(text)) {
            if (FT_Load_Char(face, cp, FT_LOAD_RENDER) != 0) continue;
            FT_GlyphSlot g = face->glyph;
            int gx = penX + g->bitmap_left, gy = baseY - g->bitmap_top;
            int pitch = g->bitmap.pitch;
            /* FreeType 的 pitch 可能是负数（上翻位图），按绝对值取行更安全 */
            int apitch = pitch < 0 ? -pitch : pitch;
            for (unsigned row = 0; row < g->bitmap.rows; ++row) {
                const unsigned char *src = pitch < 0
                    ? g->bitmap.buffer + (g->bitmap.rows - 1 - row) * apitch
                    : g->bitmap.buffer + row * apitch;
                for (unsigned ci = 0; ci < g->bitmap.width; ++ci)
                    cv.blendPixel(gx + int(ci), gy + int(row), col, src[ci]);
            }
            penX += g->advance.x >> 6;
        }
    }

    /* 超过 maxW 就截断加省略号（中文按字截，不切半个字节） */
    std::string elide(const std::string &text, int px, int maxW) {
        if (measure(text, px) <= maxW) return text;
        auto cps = utf8Decode(text);
        std::string out;
        for (size_t i = 0; i < cps.size(); ++i) {
            uint32_t cp = cps[i];
            std::string ch;
            if (cp < 0x80) ch += char(cp);
            else if (cp < 0x800) { ch += char(0xC0 | (cp >> 6)); ch += char(0x80 | (cp & 0x3F)); }
            else if (cp < 0x10000) { ch += char(0xE0 | (cp >> 12)); ch += char(0x80 | ((cp >> 6) & 0x3F)); ch += char(0x80 | (cp & 0x3F)); }
            else { ch += char(0xF0 | (cp >> 18)); ch += char(0x80 | ((cp >> 12) & 0x3F)); ch += char(0x80 | ((cp >> 6) & 0x3F)); ch += char(0x80 | (cp & 0x3F)); }
            if (measure(out + ch + "…", px) > maxW) break;
            out += ch;
        }
        return out + "…";
    }
};

// ---------------------------------------------------------------- 数据目录
// 原先二进制里写死 /data/ons：用户把 ons/ 放成 roms/ports/ons，而 /data/ons
// 又被别的东西占着（mkdir 失败），结果 ui.log 打不开、字体也找不到，
// 上机表现是 rc=1 且日志里一行输出都没有，等于把现场全丢了。
// 现在一律以「二进制自己所在的目录」为准，/data/ons 只作 fallback。
static std::string gDataDir = "/data/ons";

static std::string exeDir(const char *argv0) {
    char buf[4096];
    ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    std::string p;
    if (n > 0) {
        buf[n] = 0;
        p = buf;
    } else if (argv0 && *argv0 == '/') {
        p = argv0;
    }
    if (p.empty()) return "";
    auto slash = p.find_last_of('/');
    if (slash == std::string::npos) return "";
    return p.substr(0, slash);
}

static bool isDir(const std::string &d) {
    struct stat sb;
    return stat(d.c_str(), &sb) == 0 && S_ISDIR(sb.st_mode);
}

static void initDataDir(const char *argv0) {
    const std::string self = exeDir(argv0);
    const std::string selfAssets = self + "/assets";
    if (!self.empty() && isDir(selfAssets)) { gDataDir = self; return; }
    if (isDir("/data/ons/assets")) { gDataDir = "/data/ons"; return; }
    // 两边都没有 assets：优先自身目录 —— 那里一定能写日志，把问题写清楚
    gDataDir = self.empty() ? std::string("/data/ons") : self;
}

static std::string dataPath(const std::string &rel) { return gDataDir + "/" + rel; }

/* 上一次异常退出（比如 execv 自我重启循环）可能留下进程占着 DRM，
 * 表现就是这次 open("/dev/dri/card0") 失败、rc=1 却看不出原因。
 * 把同名的其它进程列出来，一眼能判断。 */
#ifndef PREVIEW_ONLY
static void logOtherInstances() {
    DIR *d = opendir("/proc");
    if (!d) return;
    const int self = getpid();
    int found = 0;
    while (auto *e = readdir(d)) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        int pid = atoi(e->d_name);
        if (pid == self) continue;
        std::string p = std::string("/proc/") + e->d_name + "/cmdline";
        std::ifstream f(p.c_str(), std::ios::binary);
        if (!f) continue;
        std::string cmd((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        for (auto &ch : cmd) if (ch == '\0') ch = ' ';
        if (cmd.find("ons-ui") == std::string::npos && cmd.find("onsyuri") == std::string::npos)
            continue;
        LOGF("  还在跑的同名进程 pid=%d cmd=%s\n", pid, cmd.c_str());
        ++found;
    }
    closedir(d);
    if (!found) LOGF("  没有其它 ons 进程在跑\n");
}
#endif

/* 引擎自己的报错在 last-run.log 里，抄一份进 ui.log —— 用户只需要发一个文件 */
static void dumpTail(const std::string &path, int maxLines) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) { LOGF("（没有 %s）\n", path.c_str()); return; }
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(f, line)) {
        lines.push_back(line);
        if (int(lines.size()) > maxLines * 4) lines.erase(lines.begin(), lines.begin() + maxLines * 2);
    }
    if (lines.empty()) { LOGF("（%s 是空的）\n", path.c_str()); return; }
    size_t from = lines.size() > size_t(maxLines) ? lines.size() - maxLines : 0;
    LOGF("--- last-run.log（最后 %d 行）---\n", int(lines.size() - from));
    for (size_t i = from; i < lines.size(); ++i) LOGF("  %s\n", lines[i].c_str());
    LOGF("--- 结束 ---\n");
}

static std::string findFont() {
    const std::string paths[] = {
        dataPath("assets/fusion-pixel-12px-proportional-zh_hans.ttf"),
        "/data/ons/assets/fusion-pixel-12px-proportional-zh_hans.ttf",
        "/usr/share/banana/rnds/fonts/fusion-pixel-12px-proportional-zh_hans.ttf",
        "assets/fusion-pixel-12px-proportional-zh_hans.ttf",
    };
    struct stat sb;
    for (const auto &p : paths) if (stat(p.c_str(), &sb) == 0) return p;
    return paths[0];
}

// ---------------------------------------------------------------- 状态
struct Config {
    std::string enc = "gbk";      // gbk / sjis / utf8
    bool stretch = false;         // 拉伸铺满 or 等比居中
    bool bottomHud = true;        // 下屏信息面板
    std::string root = "/roms/ons";
};

struct Game {
    std::string name;   // 显示名
    std::string path;   // 绝对路径
    std::string enc;    // 探测到的编码（覆盖全局）
    bool hasEnc = false;
};

struct SysInfo {
    std::string version = "未知";
    bool compatible = true;
};

static std::string configPath() { return dataPath("config.ini"); }

static SysInfo querySys() {
    SysInfo s;
    std::ifstream vf("/etc/banana/version");
    if (vf) {
        std::getline(vf, s.version);
        while (!s.version.empty() &&
               (s.version.back() == '\r' || s.version.back() == '\n' || s.version.back() == ' '))
            s.version.pop_back();
    }
    /* 双屏输出依赖 DSI 双 panel + libdrm，0.6.x 起稳定。
     * 注意：读不到版本时**不能**当成不兼容 —— 那会把 [A] 锁死，
     * 用户看到红条却完全不知道为什么点不动。未知就放行。 */
    if (s.version == "未知")
        s.compatible = true;
    else
        s.compatible = (s.version.rfind("0.6.", 0) == 0 || s.version.rfind("0.7.", 0) == 0);
    return s;
}

static Config loadConfig() {
    Config c;
    std::ifstream f(configPath().c_str());
    std::string line;
    while (std::getline(f, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "enc") c.enc = v;
        else if (k == "stretch") c.stretch = (v == "1");
        else if (k == "bottom_hud") c.bottomHud = (v == "1");
        else if (k == "root") c.root = v;
    }
    return c;
}

static void saveConfig(const Config &c) {
    ::mkdir(gDataDir.c_str(), 0755);
    std::ofstream f(configPath().c_str(), std::ios::trunc);
    f << "enc=" << c.enc << "\n"
      << "stretch=" << (c.stretch ? 1 : 0) << "\n"
      << "bottom_hud=" << (c.bottomHud ? 1 : 0) << "\n"
      << "root=" << c.root << "\n";
}

// ---------------------------------------------------------------- 游戏扫描
#ifndef PREVIEW_ONLY
static bool looksLikeOns(const std::string &dir) {
    const char *probe[] = {"nscript.dat", "nscript.___", "0.txt", "default.ttf", "arc.nsa", "arc.sar"};
    struct stat sb;
    for (auto p : probe) {
        std::string full = dir + "/" + p;
        if (stat(full.c_str(), &sb) == 0) return true;
    }
    return false;
}

static void scanInto(const std::string &root, std::vector<Game> &out) {
    DIR *d = opendir(root.c_str());
    if (!d) return;
    while (auto *e = readdir(d)) {
        if (e->d_name[0] == '.') continue;
        std::string full = root + "/" + e->d_name;
        struct stat sb;
        if (stat(full.c_str(), &sb) != 0 || !S_ISDIR(sb.st_mode)) continue;
        if (!looksLikeOns(full)) continue;

        Game g;
        g.path = full;
        g.name = e->d_name;
        /* title.txt 优先（放一行中文名进去就行） */
        std::ifstream tf(full + "/title.txt");
        if (tf) {
            std::string t;
            std::getline(tf, t);
            if (!t.empty()) g.name = t;
        }
        out.push_back(g);
    }
    closedir(d);
}

static std::vector<Game> scanGames(const Config &c) {
    std::vector<Game> games;
    scanInto(c.root, games);
    if (c.root != gDataDir) scanInto(gDataDir, games);
    if (c.root != "/data/ons") scanInto("/data/ons", games);
    std::sort(games.begin(), games.end(),
              [](const Game &a, const Game &b) { return a.name < b.name; });
    return games;
}
#endif

// ---------------------------------------------------------------- 绘制
static void frame(Canvas &cv) {
    cv.gridBg();
    cv.fillRoundRect(24, 24, 592, 432, 14, color::panel, 240);
    cv.strokeRoundRect(24, 24, 592, 432, 14, 2, color::border);
}

static void header(Canvas &cv, Font &f, const std::string &title, const std::string &sub,
                   uint32_t accent = color::gold) {
    cv.fillRoundRect(44, 44, 552, 58, 10, color::panelDeep);
    cv.strokeRoundRect(44, 44, 552, 58, 10, 2, color::borderSoft);
    /* 左边一条强调色，垂直居中 */
    cv.fillRoundRect(44, 50, 4, 46, 2, accent);
    f.draw(cv, title, 64, 61, fs::big, accent);
    f.draw(cv, sub, 580, 67, fs::small, color::textDim, 2);
}

/* 主界面：游戏列表 */
static void renderList(Canvas &cv, Font &f, const Config &c, const std::vector<Game> &games,
                       size_t sel, int scroll, const SysInfo &sys) {
    frame(cv);
    header(cv, f, "ONScripter", "BananaOS 双屏版");

    cv.fillRoundRect(44, kListY, 552, kListH, 12, color::panelDeep);
    cv.strokeRoundRect(44, kListY, 552, kListH, 12, 2, color::borderSoft);

    /* 列表项 = 游戏 + 末尾一个「设置」项。
     * 不再用固定键进设置：这台机器 A/B 是反的，任何写死键码的入口都会翻车。 */
    const int total = int(games.size()) + 1;
    const bool onSetting = (sel >= games.size());

    auto drawSettingRow = [&](int y, bool on) {
        const int itemH = kRowH - 4;
        if (on) {
            cv.fillRoundRect(54, y, 532, itemH, 8, 0x2C3350);
            cv.strokeRoundRect(54, y, 532, itemH, 8, 2, color::blue);
            cv.fillRoundRect(54, y + 8, 4, itemH - 16, 2, color::blue);
        }
        /* 图标用三条横杠画，不依赖字体里有没有齿轮字形 */
        cv.fillRoundRect(68, y + 13, 30, 30, 7, on ? color::blue : color::panel, on ? 255 : 200);
        for (int i = 0; i < 3; ++i)
            cv.fillRoundRect(76, y + 20 + i * 7, 14, 3, 1,
                             on ? color::ink : color::textMute, on ? 255 : 200);
        f.draw(cv, "设置", 112, y + 4, fs::big, on ? color::textHi : color::text);
        f.draw(cv, "文本编码 · 画面比例 · 游戏目录", 112, y + 32, fs::small, color::textMute);
    };

    if (games.empty()) {
        f.draw(cv, "没找到游戏", 320, kListY + 56, fs::huge, color::textDim, 1);
        f.draw(cv, "把 ONS 游戏目录放到这里：", 320, kListY + 106, fs::small, color::textDim, 1);
        f.draw(cv, c.root, 320, kListY + 126, fs::big, color::cyan, 1);
        f.draw(cv, "一个游戏一个文件夹，里面要有 0.txt / nscript.dat / arc.nsa",
               320, kListY + 164, fs::small, color::textMute, 1);
        drawSettingRow(kListY + kListH - kRowH, sel == 0);
    } else {
        for (int row = 0; row < kRows; ++row) {
            int idx = scroll + row;
            if (idx >= total) break;
            int y = kListY + 4 + row * kRowH;
            if (idx == int(games.size())) { drawSettingRow(y, idx == int(sel)); continue; }
            bool on = (size_t(idx) == sel);
            const Game &g = games[size_t(idx)];
            const int itemH = kRowH - 4;   // 58

            if (on) {
                cv.fillRoundRect(54, y, 532, itemH, 8, 0x2C3350);
                cv.strokeRoundRect(54, y, 532, itemH, 8, 2, color::gold);
                cv.fillRoundRect(54, y + 8, 4, itemH - 16, 2, color::gold);
            }

            /* 序号方块 */
            cv.fillRoundRect(68, y + 13, 30, 30, 7,
                             on ? color::gold : color::panel, on ? 255 : 200);
            char num[8];
            std::snprintf(num, sizeof num, "%02d", idx + 1);
            f.draw(cv, num, 83, y + 20, fs::small, on ? color::ink : color::textMute, 1);

            /* 名字 24px + 路径 12px，上距 4 下距 14 */
            const int nameX = 112;
            f.draw(cv, f.elide(g.name, fs::big, 330), nameX, y + 4, fs::big,
                   on ? color::textHi : color::text);
            f.draw(cv, f.elide(g.path, fs::small, 400), nameX, y + 32, fs::small,
                   color::textMute);

            /* 编码 pill */
            const char *enc = g.hasEnc ? g.enc.c_str() : c.enc.c_str();
            int ew = f.measure(enc, fs::small) + 18;
            uint32_t ec = (std::string(enc) == "gbk") ? color::magenta
                        : (std::string(enc) == "sjis") ? color::cyan : color::green;
            cv.pill(570 - ew, y + 17, ew, 22, 0x2A2F45, ec);
            f.draw(cv, enc, 570 - ew / 2, y + 22, fs::small, ec, 1);
        }

        /* 滚动条 */
        if (total > kRows) {
            int trackX = 588, trackY = kListY + 8, trackH = kListH - 16;
            cv.fillRoundRect(trackX, trackY, 3, trackH, 2, color::borderSoft);
            int thumbH = std::max(24, trackH * kRows / total);
            int thumbY = trackY + (trackH - thumbH) * scroll /
                         std::max(1, total - kRows);
            cv.fillRoundRect(trackX, thumbY, 3, thumbH, 2, color::gold);
        }
    }

    /* 版本锁：未适配的系统版本不许启动。
     * 双屏输出要自己管 DRM master + DSI 双 CRTC，版本不对很可能黑屏，
     * 与其让用户看到黑屏，不如先拦住 —— 这也跟 pinyin-loader 的做法一致。 */
    if (!sys.compatible) {
        cv.fillRoundRect(54, kListY + 6, 532, 56, 8, 0x4C1D24);
        cv.strokeRoundRect(54, kListY + 6, 532, 56, 8, 2, color::red);
        f.draw(cv, "! 系统 " + sys.version + " 尚未适配", 320, kListY + 14, fs::big,
               color::red, 1);
        f.draw(cv, "双屏输出已锁定，升级外挂包后再试", 320, kListY + 42, fs::small,
               color::text, 1);
    }

    /* 状态行 */
    f.draw(cv, "系统 " + sys.version, 48, kStatusY, fs::small,
           sys.compatible ? color::textMute : color::red);
    char cnt[64];
    std::snprintf(cnt, sizeof cnt, "%d 个游戏", int(games.size()));
    f.draw(cv, cnt, 180, kStatusY, fs::small, color::textMute);
    f.draw(cv, kUiVersion, 580, kStatusY, fs::small, color::textMute, 2);

    /* 两个按钮，说的是"按多久"，不是"按哪个键" —— 物理键位映射各机型都不一样 */
    bool canPlay = !games.empty() && sys.compatible;
    const char *act = !sys.compatible ? "系统未适配"
                    : onSetting ? "进 设置"
                    : games.empty() ? "先放游戏" : "启动游戏";
    cv.fillRoundRect(44, kBtnY, 240, kBtnH, 8, canPlay ? color::gold : color::panel);
    if (!canPlay) cv.strokeRoundRect(44, kBtnY, 240, kBtnH, 8, 2, color::borderSoft);
    f.draw(cv, std::string("短按 → ") + act, 164, kBtnY + 9, fs::big,
           canPlay ? color::ink : color::textMute, 1);

    cv.fillRoundRect(292, kBtnY, 304, kBtnH, 8, color::panel);
    cv.strokeRoundRect(292, kBtnY, 304, kBtnH, 8, 2, color::borderSoft);
    f.draw(cv, "长按任意键 → 退出", 444, kBtnY + 9, fs::big, color::textDim, 1);
}

/* 设置页 */
static void renderSettings(Canvas &cv, Font &f, const Config &c, int sel) {
    frame(cv);
    header(cv, f, "设置", "ONScripter 启动参数", color::blue);

    struct Row { const char *label; std::string value; const char *hint; };
    std::vector<Row> rows = {
        {"文本编码", c.enc, "中文汉化包一般是 GBK"},
        {"画面比例", c.stretch ? "拉伸铺满" : "等比居中", "拉伸会让 4:3 的画面变形"},
        {"下屏面板", c.bottomHud ? "显示" : "关闭", "存档 / 回顾信息（M1 接入）"},
        {"游戏目录", c.root, "扫这里的一级子目录"},
    };

    const int y0 = kListY;
    const int rowH = 60;
    for (int i = 0; i < int(rows.size()); ++i) {
        int y = y0 + i * rowH;
        bool on = (i == sel);
        cv.fillRoundRect(44, y, 552, rowH - 4, 10, on ? 0x2C3350 : color::panelDeep);
        cv.strokeRoundRect(44, y, 552, rowH - 4, 10, on ? 2 : 1,
                           on ? color::blue : color::borderSoft);
        if (on) cv.fillRoundRect(44, y + 6, 4, rowH - 16, 2, color::blue);

        f.draw(cv, rows[i].label, 68, y + 4, fs::big, on ? color::textHi : color::text);
        f.draw(cv, rows[i].hint, 68, y + 32, fs::small, color::textMute);

        /* 值居中在右侧那块，两侧各一个手绘三角 */
        f.draw(cv, rows[i].value, 490, y + 4, fs::big, color::gold, 1);
        if (on) {
            cv.triangle(408, y + 12, 14, 0, color::blue);
            cv.triangle(558, y + 12, 14, 1, color::blue);
        }
    }

    f.draw(cv, "方向键选择 · 左右改值 · 短按保存返回 · 长按放弃", 320, kStatusY, fs::small,
           color::textMute, 1);

    cv.fillRoundRect(44, kBtnY, 552, kBtnH, 8, color::blue);
    f.draw(cv, "短按 保存并返回          长按 放弃改动", 320, kBtnY + 9, fs::big,
           color::ink, 1);
}

/* 启动转场 */
static void renderLaunching(Canvas &cv, Font &f, const Game &g, const Config &c) {
    cv.gridBg();
    cv.fillRoundRect(24, 24, 592, 432, 14, color::panel, 240);
    cv.strokeRoundRect(24, 24, 592, 432, 14, 2, color::gold);

    f.draw(cv, "正在启动", 320, 148, fs::small, color::textDim, 1);
    f.draw(cv, f.elide(g.name, fs::huge, 520), 320, 172, fs::huge, color::gold, 1);
    f.draw(cv, f.elide(g.path, fs::small, 520), 320, 226, fs::small, color::textMute, 1);

    /* 装饰性进度条：引擎起来后画面就被它接管了，这里只是别让屏幕空着 */
    int bw = 420, bx = 110, by = 268;
    cv.fillRoundRect(bx, by, bw, 10, 5, color::panelDeep);
    cv.strokeRoundRect(bx, by, bw, 10, 5, 1, color::borderSoft);
    cv.fillRoundRect(bx, by, bw * 2 / 3, 10, 5, color::gold);

    f.draw(cv, "编码 " + std::string(c.enc) + "   画面 " +
           (c.stretch ? std::string("拉伸") : std::string("等比")),
           320, 304, fs::big, color::textDim, 1);
    f.draw(cv, "首次进入大游戏可能要几秒", 320, 346, fs::small, color::textMute, 1);
}

// ---------------------------------------------------------------- 输出
static void savePPM(const Canvas &cv, const std::string &path) {
    FILE *f = fopen(path.c_str(), "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", cv.w, cv.h);
    for (uint32_t p : cv.px) {
        uint8_t rgb[3] = { uint8_t((p >> 16) & 0xFF), uint8_t((p >> 8) & 0xFF), uint8_t(p & 0xFF) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

// ---------------------------------------------------------------- main
int main(int argc, char **argv) {
    initDataDir(argc > 0 ? argv[0] : nullptr);
#ifndef PREVIEW_ONLY
    /* Ports 起的进程看不到 stdout/stderr，闪退就等于什么都没留下。
     * 先把 stderr 落盘：后面每一步失败都能追到原因。
     * 用追加模式 —— execv 重启自己时不会把上一次的现场抹掉。 */
    ::mkdir(gDataDir.c_str(), 0755);
    /* 不再 freopen 到 ui.log：上一版 freopen 到 /data/ons/ui.log（现在是 bind
     * 挂载点），结果连一行都没落盘，说明这条路不能依赖。
     * 现在 stderr 保持指向脚本给的日志（那条已经验证可写），另外再 fopen
     * ui.log 与卡根镜像两份 —— 三路各写各的，断哪条都还有别的能看。 */
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    const std::string uiLog = dataPath("ui.log");
    gFileLog = std::fopen(uiLog.c_str(), "a");
    {
        const char *cands[] = {"/roms/ons-ui.log", "/data/roms/ons-ui.log"};
        for (auto c : cands) if ((gCardLog = std::fopen(c, "a")) != nullptr) break;
    }
    const std::string logWhere = gFileLog ? uiLog : std::string("(ui.log 打不开)");
    LOGF("\n=== ons-ui start %lld (%s) ===\n",
                 static_cast<long long>(std::time(nullptr)), kUiVersion);
    LOGF("exeDir=%s\ndataDir=%s\nlog=%s\nmirror=%s\n",
         exeDir(argc > 0 ? argv[0] : nullptr).c_str(),
         gDataDir.c_str(), logWhere.c_str(), gCardLog ? "卡根已开" : "卡根未开");
#endif

    Font font;
    const std::string fontPath = findFont();
    if (!font.load(fontPath)) {
        LOGF("FATAL: 字体加载失败: %s\n", fontPath.c_str());
        LOGF("  修法: 把 fusion-pixel-12px-proportional-zh_hans.ttf\n"
                             "        放到 %s/assets/ 下面（要带 assets 这一层）\n",
                     gDataDir.c_str());
        return 2;
    }
    LOGF("font ok: %s\n", fontPath.c_str());

    /* ---- 离屏预览：CI 出效果图用 ---- */
    if (argc >= 3 && std::string(argv[1]) == "--preview") {
        std::string out = argv[2];
        std::string mode = (argc >= 4) ? argv[3] : "list";
        Config c;
        SysInfo sys{"0.7.0", true};

        if (mode == "settings") {
            Canvas cv;
            c.enc = "gbk";
            renderSettings(cv, font, c, 0);
            savePPM(cv, out);
        } else if (mode == "launch") {
            Canvas cv;
            Game g{"某科学的超电磁炮", "/roms/ons/toaru", "gbk"};
            renderLaunching(cv, font, g, c);
            savePPM(cv, out);
        } else if (mode == "empty") {
            Canvas cv;
            std::vector<Game> none;
            renderList(cv, font, c, none, 0, 0, sys);
            savePPM(cv, out);
        } else if (mode == "mismatch") {
            Canvas cv;
            std::vector<Game> gs = {
                {"月姬", "/roms/ons/tsukihime", "gbk"},
                {"Fate/stay night", "/roms/ons/fate", "gbk"},
            };
            SysInfo bad{"0.9.9", false};
            renderList(cv, font, c, gs, 0, 0, bad);
            savePPM(cv, out);
        } else {
            Canvas cv;
            std::vector<Game> gs = {
                {"CLANNAD 完全版", "/roms/ons/clannad", "gbk"},
                {"月姬", "/roms/ons/tsukihime", "gbk"},
                {"寒蝉鸣泣之时 第一章", "/roms/ons/higurashi", "gbk"},
                {"Fate/stay night", "/roms/ons/fate", "gbk"},
                {"车轮之国", "/roms/ons/sharyn", "gbk"},
                {"冬のポラリス", "/roms/ons/polaris", "sjis"},
                {"沙耶の唄", "/roms/ons/saya", "sjis"},
            };
            renderList(cv, font, c, gs, 1, 0, sys);
            savePPM(cv, out);
        }
        return 0;
    }

#ifndef PREVIEW_ONLY
    Config cfg = loadConfig();
    SysInfo sys = querySys();

    /* ---- 手写一遍 DRM 初始化，退出时能把 CRTC 还回去 ---- */
    LOGF("euid=%d\n", int(geteuid()));
    logOtherInstances();
    int drmErrno0 = 0, drmErrno1 = 0;
    int drmFd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
    if (drmFd < 0) drmErrno0 = errno;
    if (drmFd < 0) {
        drmFd = open("/dev/dri/card1", O_RDWR | O_CLOEXEC);
        if (drmFd < 0) drmErrno1 = errno;
    }
    if (drmFd < 0) {
        /* 打不开要能自证：errno + /dev/dri 实况 + 谁还开着它 */
        LOGF("FATAL: 两个 card 都打不开 card0=%s card1=%s\n",
                strerror(drmErrno0), strerror(drmErrno1));
        if (DIR *dd = opendir("/dev/dri")) {
            while (auto *e = readdir(dd)) {
                if (e->d_name[0] == '.') continue;
                std::string p = std::string("/dev/dri/") + e->d_name;
                struct stat sb;
                if (stat(p.c_str(), &sb) == 0)
                    LOGF("  /dev/dri/%s mode=%04o\n", e->d_name,
                            unsigned(sb.st_mode & 07777));
            }
            closedir(dd);
        } else {
            LOGF("  /dev/dri 打不开: %s\n", strerror(errno));
        }
        return 1;
    }
    int masterRc = drmSetMaster(drmFd);
    LOGF("drm fd=%d setMaster=%d%s%s\n", drmFd, masterRc,
            masterRc ? " " : "", masterRc ? strerror(errno) : "");

    /* 接管**所有** connected 的 connector：这台机器是上下双屏（DSI 74/76，
     * 各 1024x768），只认第一个时画面可能画在用户看不见的那块屏上。 */
    struct Screen {
        drmModeConnector *conn = nullptr;
        drmModeCrtc *saved = nullptr;
        uint32_t crtcId = 0, fbId = 0;
        drm_mode_create_dumb dumb{};
        uint8_t *map = nullptr;
        drmModeModeInfo mode{};
        bool setOk = false, warned = false;
        int setRc = -99, setErr = 0;
    };
    std::vector<Screen> screens;

    auto releaseScreen = [&](Screen &s) {
        if (s.map) { munmap(s.map, s.dumb.size); s.map = nullptr; }
        if (s.fbId) { drmModeRmFB(drmFd, s.fbId); s.fbId = 0; }
        if (s.dumb.handle) {
            drm_mode_destroy_dumb d{};
            d.handle = s.dumb.handle;
            drmIoctl(drmFd, DRM_IOCTL_MODE_DESTROY_DUMB, &d);
            s.dumb.handle = 0;
        }
        if (s.saved) { drmModeFreeCrtc(s.saved); s.saved = nullptr; }
        if (s.conn) { drmModeFreeConnector(s.conn); s.conn = nullptr; }
    };

    drmModeRes *res = drmModeGetResources(drmFd);
    if (!res) {
        LOGF("FATAL: drmModeGetResources: %s\n", strerror(errno));
        logOtherInstances();
        return 1;
    }
    LOGF("connectors=%d crtcs=%d\n", res->count_connectors, res->count_crtcs);

    for (int i = 0; i < res->count_connectors; ++i) {
        drmModeConnector *c = drmModeGetConnector(drmFd, res->connectors[i]);
        if (!c) continue;
        LOGF("  conn id=%u type=%d %s modes=%d  first=%dx%d\n",
                c->connector_id, c->connector_type,
                c->connection == DRM_MODE_CONNECTED ? "CONNECTED" : "disconnected",
                c->count_modes,
                c->count_modes ? c->modes[0].hdisplay : 0,
                c->count_modes ? c->modes[0].vdisplay : 0);
        if (c->connection != DRM_MODE_CONNECTED || c->count_modes == 0) {
            drmModeFreeConnector(c);
            continue;
        }

        /* crtc 优先用 connector 自己 encoder 绑的那个，没有就挑一个空着的 */
        uint32_t crtcId = 0;
        drmModeEncoder *enc = c->encoder_id ? drmModeGetEncoder(drmFd, c->encoder_id) : nullptr;
        if (enc) { crtcId = enc->crtc_id; drmModeFreeEncoder(enc); }
        if (!crtcId) {
            for (int k = 0; k < res->count_crtcs; ++k) {
                bool used = false;
                for (auto &s : screens) if (s.crtcId == res->crtcs[k]) used = true;
                if (!used) { crtcId = res->crtcs[k]; break; }
            }
        }
        if (!crtcId) {
            LOGF("    跳过：没有可用 crtc\n");
            drmModeFreeConnector(c);
            continue;
        }

        Screen s;
        s.conn = c;
        s.crtcId = crtcId;
        s.mode = c->modes[0];
        s.saved = drmModeGetCrtc(drmFd, crtcId);

        /* 每个失败点都要留下 errno —— 静默 return 等于把现场丢掉 */
        s.dumb.width = s.mode.hdisplay;
        s.dumb.height = s.mode.vdisplay;
        s.dumb.bpp = 32;
        if (drmIoctl(drmFd, DRM_IOCTL_MODE_CREATE_DUMB, &s.dumb) < 0) {
            LOGF("    FATAL: CREATE_DUMB(%ux%u): %s\n",
                    s.dumb.width, s.dumb.height, strerror(errno));
            releaseScreen(s);
            continue;
        }
        if (drmModeAddFB(drmFd, s.dumb.width, s.dumb.height, 24, 32,
                         s.dumb.pitch, s.dumb.handle, &s.fbId)) {
            LOGF("    FATAL: AddFB: %s\n", strerror(errno));
            releaseScreen(s);
            continue;
        }
        drm_mode_map_dumb mreq{};
        mreq.handle = s.dumb.handle;
        if (drmIoctl(drmFd, DRM_IOCTL_MODE_MAP_DUMB, &mreq) < 0) {
            LOGF("    FATAL: MAP_DUMB: %s\n", strerror(errno));
            releaseScreen(s);
            continue;
        }
        /* mmap 不检查就是向 (void*)-1 写像素，直接段错误。必须挡。 */
        void *m = mmap(nullptr, s.dumb.size, PROT_READ | PROT_WRITE,
                       MAP_SHARED, drmFd, mreq.offset);
        if (m == MAP_FAILED) {
            LOGF("    FATAL: mmap(%u): %s\n", s.dumb.size, strerror(errno));
            releaseScreen(s);
            continue;
        }
        s.map = static_cast<uint8_t *>(m);
        LOGF("  接管 crtc %u %ux%u pitch=%u saved=%s\n",
                s.crtcId, s.dumb.width, s.dumb.height, s.dumb.pitch,
                s.saved ? "yes" : "no");
        screens.push_back(s);
    }
    drmModeFreeResources(res);

    if (screens.empty()) {
        LOGF("FATAL: 没有一个能用的屏幕（connector / crtc / dumb 全失败）\n");
        return 3;
    }

    /* ---- 诊断：为什么画面可能不出现 ----
     * SetCrtc 返回 0 也可能什么都看不见，两种原因：
     *  a) 自己这块 fb 被上层 plane（菜单残留的 overlay / cursor）盖住
     *  b) 主菜单进程还活着，它把 DRM master 又抢回去，一帧就把我们顶掉
     * 这两条都必须在日志里留下证据，否则只能靠猜。 */
    {
        drmVersion *ver = drmGetVersion(drmFd);
        if (ver) {
            LOGF("drm 驱动=%s %d.%d.%d\n", ver->name,
                    ver->version_major, ver->version_minor, ver->version_patchlevel);
            drmFreeVersion(ver);
        }
    }

    for (auto &s : screens) {
        drmModePlaneRes *pr = drmModeGetPlaneResources(drmFd);
        if (!pr) { LOGF("  读不到 plane 列表: %s\n", strerror(errno)); break; }
        for (uint32_t i = 0; i < pr->count_planes; ++i) {
            drmModePlane *p = drmModeGetPlane(drmFd, pr->planes[i]);
            if (!p) continue;
            if (p->crtc_id != s.crtcId) { drmModeFreePlane(p); continue; }

            /* plane 的 type 在属性里：0=OVERLAY 1=PRIMARY 2=CURSOR（内核枚举顺序） */
            int ptype = -1;
            drmModeObjectProperties *props =
                drmModeObjectGetProperties(drmFd, p->plane_id, DRM_MODE_OBJECT_PLANE);
            if (props) {
                for (uint32_t k = 0; k < props->count_props; ++k) {
                    drmModePropertyRes *pr2 = drmModeGetProperty(drmFd, props->props[k]);
                    if (!pr2) continue;
                    if (strcmp(pr2->name, "type") == 0) ptype = int(props->prop_values[k]);
                    drmModeFreeProperty(pr2);
                }
                drmModeFreeObjectProperties(props);
            }
            LOGF("  plane %u crtc=%u fb=%u type=%d(%s)\n",
                    p->plane_id, p->crtc_id, p->fb_id, ptype,
                    ptype == 1 ? "primary" : ptype == 0 ? "overlay" : ptype == 2 ? "cursor" : "?");

            /* 非 primary 还挂着别人的 fb，就是盖在我们上面那层，关掉。
             * primary 绝对不能碰 —— 那正是 SetCrtc 挂上去的我们自己。 */
            if (ptype != 1 && p->fb_id != 0) {
                int rc = drmModeSetPlane(drmFd, p->plane_id, s.crtcId, 0, 0,
                                         0, 0, 0, 0, 0, 0, 0, 0);
                LOGF("    关掉这层非主 plane: rc=%d %s\n", rc, rc ? strerror(errno) : "ok");
            }
            drmModeFreePlane(p);
        }
        drmModeFreePlaneResources(pr);
    }

    /* 谁还开着 /dev/dri —— 主菜单如果还活着，它会来回抢 master */
    {
        DIR *pd = opendir("/proc");
        if (pd) {
            while (auto *e = readdir(pd)) {
                if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
                std::string base = std::string("/proc/") + e->d_name;
                char comm[64] = "";
                FILE *cf = fopen((base + "/comm").c_str(), "r");
                if (!cf) continue;
                if (!fgets(comm, sizeof comm, cf)) { fclose(cf); continue; }
                fclose(cf);
                for (char *q = comm; *q; ++q) if (*q == '\n') *q = 0;
                DIR *fd = opendir((base + "/fd").c_str());
                if (!fd) continue;
                bool hasDri = false;
                while (auto *f = readdir(fd)) {
                    if (f->d_name[0] == '.') continue;
                    char buf[256];
                    ssize_t n = readlink((base + "/fd/" + f->d_name).c_str(), buf, sizeof buf - 1);
                    if (n <= 0) continue;
                    buf[n] = 0;
                    if (strncmp(buf, "/dev/dri/", 9) == 0) { hasDri = true; break; }
                }
                closedir(fd);
                if (hasDri) LOGF("  开着 DRM 的进程: %s (pid %s)\n", comm, e->d_name);
            }
            closedir(pd);
        }
    }

    Canvas cv;
    auto blit = [&]() {
        for (auto &s : screens) {
            for (int y = 0; y < int(s.dumb.height); ++y) {
                int sy = y * cv.h / int(s.dumb.height);
                uint32_t *row = (uint32_t *)(s.map + size_t(y) * s.dumb.pitch);
                for (int x = 0; x < int(s.dumb.width); ++x)
                    row[x] = cv.px[size_t(sy) * cv.w + (x * cv.w / int(s.dumb.width))];
            }
            int rc = drmModeSetCrtc(drmFd, s.crtcId, s.fbId, 0, 0,
                                    &s.conn->connector_id, 1, &s.mode);
            s.setRc = rc;
            s.setErr = errno;
            if (rc == 0) {
                s.setOk = true;
            } else if (!s.warned) {
                /* SetCrtc 一直失败时屏幕永远不更新，看起来就像闪退 —— 报一次别刷屏 */
                s.warned = true;
                LOGF("WARN: SetCrtc(crtc %u conn %u) failed: %s\n",
                        s.crtcId, s.conn->connector_id, strerror(errno));
                /* 典型原因：别人还握着 DRM master。抢一次再试（net-boost 同款） */
                if (drmSetMaster(drmFd) == 0) {
                    rc = drmModeSetCrtc(drmFd, s.crtcId, s.fbId, 0, 0,
                                        &s.conn->connector_id, 1, &s.mode);
                    LOGF("  抢到 master 后重试 SetCrtc: rc=%d %s\n",
                            rc, rc ? strerror(errno) : "ok");
                    s.setRc = rc;
                }
            }
        }
    };

    auto restore = [&]() {
        for (auto &s : screens) {
            if (s.saved) {
                drmModeSetCrtc(drmFd, s.saved->crtc_id, s.saved->buffer_id, s.saved->x, s.saved->y,
                               &s.conn->connector_id, 1, &s.saved->mode);
            }
            releaseScreen(s);
        }
        screens.clear();
    };

    /* 开机自检：先推一屏纯品红 400ms。
     * 用户只要回答"有没有闪一下紫色"，就能把问题切成两半：
     *  闪了  = 面板确实由我们驱动，问题在内容/合成
     *  没闪  = CRTC 根本不是这块面板的来源，或 master 已被别人抢回 */
    {
        Canvas hot(W, H);
        hot.px.assign(size_t(W) * H, 0xFFFF00FFu);
        cv = hot;
        blit();
        usleep(400000);
        cv = Canvas();
        LOGF("自检：已推一屏品红 400ms\n");
    }

    /* ---- 输入：不认 A/B 键码，只认"按了多久" ----
     * 这台机器物理 A 发出 BTN_EAST（Nintendo 布局），老代码把 BTN_EAST 当返回，
     * 于是"按 A 启动"变成"按 A 立刻退出、退出码 0" —— 跟 net-boost 同一个坑。
     * 现在：短按(<800ms) = 确认，长按(>=800ms) = 返回；音量/电源/肩键不参与。 */
    auto isNavKey = [](int k) {
        return k == KEY_UP || k == KEY_DOWN || k == KEY_LEFT || k == KEY_RIGHT ||
               k == BTN_DPAD_UP || k == BTN_DPAD_DOWN || k == BTN_DPAD_LEFT || k == BTN_DPAD_RIGHT;
    };
    auto isSystemKey = [](int k) {
        switch (k) {
        case KEY_POWER: case KEY_VOLUMEUP: case KEY_VOLUMEDOWN: case KEY_MUTE:
        case KEY_HOME: case KEY_BACK: case KEY_MENU: case KEY_SLEEP: case KEY_WAKEUP:
        case BTN_TL: case BTN_TR: case BTN_TL2: case BTN_TR2:
        case BTN_SELECT: case BTN_START: case BTN_MODE:
        case BTN_THUMBL: case BTN_THUMBR:
            return true;
        default:
            return false;
        }
    };

    struct EvDev { int fd; std::string path; };
    std::vector<EvDev> inFds;
    DIR *d = opendir("/dev/input");
    if (d) {
        while (auto *e = readdir(d)) {
            if (strncmp(e->d_name, "event", 5) != 0) continue;
            std::string path = std::string("/dev/input/") + e->d_name;
            int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK);
            if (fd < 0) continue;
            unsigned long bits[8] = {};
            if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof bits), bits) < 0) { close(fd); continue; }
            auto has = [&](int code) {
                return (bits[code / (8 * sizeof(long))] >> (code % (8 * sizeof(long)))) & 1;
            };
            /* 只要带手柄键的设备，别把单纯触摸/电源键的设备也收进来 */
            if (!(has(BTN_SOUTH) || has(BTN_EAST) || has(BTN_NORTH) || has(BTN_WEST) ||
                  has(KEY_ENTER))) { close(fd); continue; }
            char nm[64] = "";
            ioctl(fd, EVIOCGNAME(sizeof nm), nm);
            LOGF("  input %s \"%s\"\n", path.c_str(), nm);
            inFds.push_back(EvDev{fd, path});
        }
        closedir(d);
    }
    LOGF("输入设备 %d 个\n", int(inFds.size()));

    std::vector<Game> games = scanGames(cfg);
    size_t sel = 0;
    int scroll = 0;
    int page = 0;        // 0 列表, 1 设置
    int settingSel = 0;
    bool dirty = true;
    bool quit = false;
    bool launch = false;

    auto nowMs = [] {
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    };
    std::vector<std::pair<int, long long>> downAt;   // 按下还没松开的键

    auto totalItems = [&] { return int(games.size()) + 1; };   // 末尾那个"设置"
    auto clampSel = [&] { if (sel >= size_t(totalItems())) sel = size_t(totalItems() - 1); };

    auto cycleSetting = [&](bool fwd) {
        if (settingSel == 0) {
            const char *opts[] = {"gbk", "sjis", "utf8"};
            int i = 0;
            for (int j = 0; j < 3; ++j) if (cfg.enc == opts[j]) i = j;
            cfg.enc = opts[(i + (fwd ? 1 : 2)) % 3];
        } else if (settingSel == 1) {
            cfg.stretch = !cfg.stretch;
        } else if (settingSel == 2) {
            cfg.bottomHud = !cfg.bottomHud;
        } else {
            const char *roots[] = {"/roms/ons", "/data/roms/ons", "/roms"};
            int i = 0;
            for (int j = 0; j < 3; ++j) if (cfg.root == roots[j]) i = j;
            cfg.root = roots[(i + (fwd ? 1 : 2)) % 3];
            games = scanGames(cfg);
            scroll = 0;
            clampSel();
            LOGF("切换游戏目录：%s → %d 个游戏\n", cfg.root.c_str(), int(games.size()));
        }
        dirty = true;
    };

    auto handleNav = [&](int k) {
        const bool up = (k == KEY_UP || k == BTN_DPAD_UP);
        const bool down = (k == KEY_DOWN || k == BTN_DPAD_DOWN);
        const bool left = (k == KEY_LEFT || k == BTN_DPAD_LEFT);
        const bool right = (k == KEY_RIGHT || k == BTN_DPAD_RIGHT);
        if (page == 0) {
            if (up || left) {
                if (sel > 0) { --sel; if (int(sel) < scroll) scroll = int(sel); dirty = true; }
            }
            if (down || right) {
                if (int(sel) + 1 < totalItems()) {
                    ++sel;
                    if (int(sel) >= scroll + kRows) scroll = int(sel) - kRows + 1;
                    dirty = true;
                }
            }
            return;
        }
        if (up) { settingSel = (settingSel + 3) % 4; dirty = true; }
        if (down) { settingSel = (settingSel + 1) % 4; dirty = true; }
        if (left) cycleSetting(false);
        if (right) cycleSetting(true);
    };

    int lastKey = -1;
    long long lastHeld = 0;

    auto handleConfirm = [&] {
        if (page == 1) { saveConfig(cfg); page = 0; dirty = true; return; }
        if (sel >= games.size()) { page = 1; dirty = true; return; }   // 末项 = 设置
        if (!games.empty() && sys.compatible) launch = true;
    };
    auto handleBack = [&] {
        if (page == 1) { page = 0; dirty = true; }    // 返回不保存
        else quit = true;
    };

    LOGF("%s\n", kUiVersion);
    LOGF("--- 进入主循环：games=%d 屏数=%d ---\n",
            int(games.size()), int(screens.size()));

    bool probed = false;
    while (!quit) {
        if (dirty) {
            if (page == 0) renderList(cv, font, cfg, games, sel, scroll, sys);
            else renderSettings(cv, font, cfg, settingSel);
            blit();
            dirty = false;

            /* 首次上屏后回读两次：CRTC 上挂的还是不是我们这块 fb？
             * SetCrtc 返回 0 不算证据，"回读到的 buffer_id 是我们"才算。
             * 隔两次是为了抓"先上去、随后被别人一帧顶掉"的情况。 */
            if (!probed) {
                probed = true;
                for (int round = 0; round < 2; ++round) {
                    usleep(round == 0 ? 300000 : 900000);
                    for (auto &s : screens) {
                        drmModeCrtc *now = drmModeGetCrtc(drmFd, s.crtcId);
                        LOGF("  回读#%d crtc %u: 挂着的 fb=%u 我们=%u %s"
                                        "（SetCrtc rc=%d %s）\n",
                                round + 1, s.crtcId, now ? now->buffer_id : 0u, s.fbId,
                                (now && now->buffer_id == s.fbId) ? "是我们的" : "被别人顶掉了",
                                s.setRc, s.setRc ? strerror(s.setErr) : "ok");
                        if (now) drmModeFreeCrtc(now);
                    }
                }
            }
        }

        std::vector<pollfd> pfds;
        for (auto &e : inFds) pfds.push_back({e.fd, POLLIN, 0});
        if (pfds.empty()) { usleep(100000); continue; }   // 一个输入设备都没有：别忙转
        if (poll(pfds.data(), pfds.size(), 1000) <= 0) continue;

        for (auto &p : pfds) {
            if (!(p.revents & POLLIN)) continue;
            input_event ev;
            while (read(p.fd, &ev, sizeof ev) == ssize_t(sizeof ev)) {
                if (ev.type != EV_KEY) continue;
                const int k = ev.code;

                if (ev.value == 1) {                       // 按下
                    if (isNavKey(k)) { handleNav(k); continue; }
                    if (isSystemKey(k)) continue;
                    downAt.push_back({k, nowMs()});
                    continue;
                }
                if (ev.value != 0) continue;               // 2 = 系统自动重复，忽略

                long long t0 = -1;
                for (size_t j = 0; j < downAt.size(); ++j) {
                    if (downAt[j].first == k) {
                        t0 = downAt[j].second;
                        downAt.erase(downAt.begin() + j);
                        break;
                    }
                }
                if (t0 < 0) continue;                      // 方向键/系统键没登记过

                lastKey = k;
                lastHeld = nowMs() - t0;
                if (lastHeld >= kLongPressMs) handleBack();
                else handleConfirm();
            }
        }

        if (launch && !games.empty() && sel < games.size()) {
            launch = false;
            const Game &g = games[sel];
            LOGF("启动：%s（编码 %s）\n", g.name.c_str(),
                    (g.hasEnc ? g.enc : cfg.enc).c_str());

            Canvas lv;
            renderLaunching(lv, font, g, cfg);
            cv = lv;
            blit();

            /* 交还显示，才让引擎能拿走 DRM */
            restore();
            drmDropMaster(drmFd);
            close(drmFd);

            std::string encArg = "--enc:" + (g.hasEnc ? g.enc : cfg.enc);
            const std::string engine = dataPath("onsyuri");
            /* 一定要先 cd 进游戏目录：ONS 会往 cwd 写存档；
             * 但游戏目录本身必须用 --root 传 —— onsyuri 不认裸目录参数，
             * 上一版传了位置参数，它直接打 Usage 然后退出 0，看起来就是
             * 「进游戏闪退」。参数组合用几组常见写法各试一次，谁不打印
             * Usage 就用谁，省得再来回猜。 */
            const std::string runLog = dataPath("last-run.log");
            /* pin=true 表示"钉死 kmsdrm+软件渲染"。第一组先钉：钉住之后 SDL
             * 要么真的上屏，要么立刻报错 —— 不会再有"静默退到 dummy、只有声音"
             * 这种既不成功也不失败的状态。万一这版官方二进制的 SDL 没编进
             * kmsdrm（会直接 SDL_Init 失败），下一组就退回让它自己挑，不至于
             * 因为一条环境变量把整条路堵死。 */
            struct Attempt {
                std::vector<std::string> args;
                std::string desc;
                bool pin;
            };
            std::vector<Attempt> attempts = {
                {{encArg, "--root", g.path}, encArg + " --root \"" + g.path + "\"  [钉 kmsdrm]", true},
                {{encArg, "--root", g.path}, encArg + " --root \"" + g.path + "\"  [SDL 自选]", false},
                {{"--root", g.path, encArg}, "--root \"" + g.path + "\" " + encArg + "  [钉 kmsdrm]", true},
                {{"--root", g.path}, "--root \"" + g.path + "\"  [钉 kmsdrm]", true},
            };

            auto readAll = [&]() {
                std::ifstream ef(runLog.c_str(), std::ios::binary);
                return std::string((std::istreambuf_iterator<char>(ef)),
                                    std::istreambuf_iterator<char>());
            };

            int status = 0;
            pid_t pid = -1;
            bool running = false;
            int printed = 0;
            std::string lastLine;
            int dupCount = 0;
            size_t loggedLines = 0;   // 已经抄过的完整行数（按行号而不是字节偏移推进：
                                      // 引擎可能写半行就被截断，按字节偏移会把这半行抄成一行）

            /* ★ 探针：交还 DRM 之后，「引擎到底有没有拿显示」必须亲眼看到。
             *   以前只按「进程还活着 + 有声音」就以为起来了 —— 全黑也能满足这两条。
             *   这里另开一个 fd（不 SetMaster，不抢持有者）回读 CRTC 挂的 fb，
             *   再看一眼引擎进程的 fd 表里有没有 /dev/dri。 */
            auto engineHasDri = [&](pid_t ep) {
                char dirp[64];
                std::snprintf(dirp, sizeof dirp, "/proc/%d/fd", int(ep));
                DIR *d = opendir(dirp);
                if (!d) return false;
                bool hit = false;
                while (dirent *e = readdir(d)) {
                    char p[320], t[512];
                    std::snprintf(p, sizeof p, "/proc/%d/fd/%s", int(ep), e->d_name);
                    ssize_t n = readlink(p, t, sizeof t - 1);
                    if (n <= 0) continue;
                    t[n] = 0;
                    if (std::strstr(t, "/dev/dri") || std::strstr(t, "/dev/fb")) { hit = true; break; }
                }
                closedir(d);
                return hit;
            };
            auto probeEngine = [&](pid_t ep, const char *tag) {
                bool dri = engineHasDri(ep);
                int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC | O_NONBLOCK);
                if (fd < 0) {
                    LOGF("  [探针 %s] 打不开 /dev/dri/card0: %s\n", tag, strerror(errno));
                    return dri;
                }
                for (auto &s : screens) {
                    drmModeCrtc *now = drmModeGetCrtc(fd, s.crtcId);
                    uint32_t orig = s.saved ? s.saved->buffer_id : 0u;
                    bool taken = now && now->buffer_id && now->buffer_id != orig;
                    LOGF("  [探针 %s] crtc %u: 现在挂的 fb=%u，交还前=%u → %s\n",
                            tag, s.crtcId, now ? now->buffer_id : 0u, orig,
                            taken ? "别人接手了（引擎上屏）" : "还是原来那块（没上屏）");
                    if (now) drmModeFreeCrtc(now);
                }
                close(fd);
                LOGF("  [探针 %s] 引擎握着显示设备：%s\n", tag,
                        dri ? "有（SDL 走的是真的 kmsdrm）"
                            : "没有（SDL 落在 dummy/离屏 —— 所以只有声音没有画面）");
                return dri;
            };

            for (size_t ai = 0; ai < attempts.size() && pid < 0; ++ai) {
                LOGF("执行（参数组 %d）：%s\n", int(ai + 1),
                     attempts[ai].desc.c_str());
                std::vector<std::string> argv_ = {engine};
                for (auto &x : attempts[ai].args) argv_.push_back(x);
                std::vector<char *> cp;
                for (auto &x : argv_) cp.push_back(const_cast<char *>(x.c_str()));
                cp.push_back(nullptr);

                pid_t c = fork();
                if (c == 0) {
                    if (chdir(g.path.c_str()) != 0) _exit(97);
                    setenv("BANANA_STRETCH", cfg.stretch ? "1" : "0", 1);
                    setenv("BANANA_BOTTOM_HUD", cfg.bottomHud ? "1" : "0", 1);
                    /* ★ 官方二进制是给桌面 Linux 编的，SDL 的自动探测顺序是
                     *   wayland → x11 → kmsdrm → offscreen → dummy。
                     *   前两个设备上必然失败，kmsdrm 只要有一点不顺（比如 EGL/
                     *   GLES 缺失、拿不到 master），SDL 会**静默**退到 dummy：
                     *   进程活着、音频照放、画面永远黑 —— 就是「有声音、黑屏」。
                     *   所以这里把驱动钉死：要么 kmsdrm 真跑起来，要么 SDL_Init
                     *   直接失败并在 last-run.log 里留下一句明确的错，不再装没事。 */
                    if (attempts[ai].pin) {
                        setenv("SDL_VIDEODRIVER", "kmsdrm", 1);
                        /* 视觉小说只需要软件渲染。设备上的 GLES 是 rockchip 私有
                         * libmali，官方二进制未必对得上，强行走 GL 反而拿不到画面。 */
                        setenv("SDL_RENDER_DRIVER", "software", 1);
                        setenv("SDL_FRAMEBUFFER_ACCELERATION", "0", 1);
                    } else {
                        unsetenv("SDL_VIDEODRIVER");
                        unsetenv("SDL_RENDER_DRIVER");
                        unsetenv("SDL_FRAMEBUFFER_ACCELERATION");
                    }
                    int fd = open(runLog.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
                    if (fd >= 0) {
                        dup2(fd, STDOUT_FILENO);
                        dup2(fd, STDERR_FILENO);
                        if (fd > 2) close(fd);
                    }
                    execv(engine.c_str(), cp.data());
                    _exit(127);
                }
                if (c < 0) {
                    LOGF("FATAL: fork 失败: %s\n", strerror(errno));
                    break;
                }

                /* ★ 观察窗 2.4 秒，判三件事：
                 *   1) 参数被拒（打印 Usage 后秒退）
                 *   2) SDL 起不来（钉了 kmsdrm 就会明确报错，不再假装成功）
                 *   3) 起来了但**没拿显示**（fd 里没有 /dev/dri）—— 这正是
                 *      「有声音、全黑」。钉住驱动仍拿不到，说明这版官方二进制里
                 *      的 kmsdrm 在这台机器上用不了，立刻退到下一组让它自选。
                 *   三件都不成立才认这一组。 */
                bool exited = false;
                for (int t = 0; t < 80; ++t) {
                    if (waitpid(c, &status, WNOHANG) == c) { exited = true; break; }
                    usleep(30000);
                }
                std::string out = readAll();
                bool rejected = exited && (out.find("Usage:") != std::string::npos ||
                                           out.find("Couldn't initialize") != std::string::npos ||
                                           out.find("SDL_Init") != std::string::npos);
                bool noDisplay = !exited && attempts[ai].pin && !engineHasDri(c);
                if (!exited) probeEngine(c, attempts[ai].pin ? "钉kmsdrm" : "SDLi自选");
                if (rejected) {
                    LOGF("  这组不行（引擎秒退并报错），换下一组\n");
                    continue;
                }
                if (noDisplay) {
                    LOGF("  钉了 kmsdrm 也没拿到显示 —— 换下一组，让它自己挑驱动\n");
                    kill(c, SIGKILL);
                    waitpid(c, &status, 0);
                    continue;
                }
                pid = c;
                running = !exited;
            }

            if (pid > 0) {
                long long engineAt = nowMs();
                bool probedAgain = false;   // 起手已探过一次，跑满 6 秒再复检一遍
                while (running) {
                    pid_t w = waitpid(pid, &status, WNOHANG);
                    if (w == pid || w < 0) break;
                    if (!probedAgain && nowMs() - engineAt >= 6000) {
                        probedAgain = true;
                        probeEngine(pid, "6s");
                    }
                    /* 引擎每吐一行就抄一行：卡在启动画面上也知道它停在哪 */
                    if (printed < 400) {
                        std::string all = readAll();
                        size_t lastNl = all.rfind('\n');
                        if (lastNl != std::string::npos) {
                            size_t at = 0, idx = 0;
                            while (at <= lastNl) {
                                size_t nl = all.find('\n', at);
                                if (nl == std::string::npos || nl > lastNl) break;
                                std::string line = all.substr(at, nl - at);
                                at = nl + 1;
                                ++idx;
                                if (idx <= loggedLines) continue;   // 已经抄过
                                loggedLines = idx;
                                /* 同一行连刷（找不到 cursor*.bmp 就是这样）会几十毫秒
                                 * 把 400 行额度吃光，后面真正有用的一行都留不下。
                                 * 连刷超过 3 次就折叠成一句计数。 */
                                if (line == lastLine) {
                                    if (++dupCount <= 3) { LOGF("  [引擎] %s\n", line.c_str()); ++printed; }
                                } else {
                                    if (dupCount > 3)
                                        LOGF("  [引擎] …上面那行又重复了 %d 次\n", dupCount - 3);
                                    lastLine = line;
                                    dupCount = 1;
                                    LOGF("  [引擎] %s\n", line.c_str());
                                    ++printed;
                                }
                                if (printed >= 400) break;
                            }
                        }
                    }
                    usleep(300000);
                }
                if (WIFEXITED(status))
                    LOGF("onsyuri 退出码 %d\n", WEXITSTATUS(status));
                else if (WIFSIGNALED(status))
                    LOGF("onsyuri 被信号 %d 杀掉\n", WTERMSIG(status));
                if (printed == 0) dumpTail(runLog, 60);
            } else {
                LOGF("FATAL: 三组参数都没能让引擎起来\n");
                dumpTail(runLog, 60);
            }

            /* 回来之后重新拿 DRM 画列表 —— M0 先直接重启自己最简单可靠 */
            ::system("sync");
            execv("/proc/self/exe", argv);
            return 0;
        }
    }

    LOGF("退出：key=%d 按住 %lldms page=%d\n", lastKey, lastHeld, page);
    restore();
    drmDropMaster(drmFd);
    close(drmFd);
#endif
    return 0;
}
