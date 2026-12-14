# bananaos-ons — BananaOS ONScripter 原生菜单外挂（libretro）

**[⬇ 下载最新 bananaos-ons-libretro.zip](https://github.com/zjz1012/bananaos-ons/releases/latest/download/bananaos-ons-libretro.zip)**（含编好的 aarch64 `onsyuri_libretro.so`，解压即用）

## 干什么用

为 BananaOS（Anbernic RG DS / RG DS Plus）增加 **ONScripter** 视觉小说机种支持，**零系统分区改动、无需重编固件、可一键还原**。

## 技术路线

采用 **RetroArch libretro 核心 + `/data/banana/systems.conf` 原生接入**（不再自绘 DRM/KMS 启动器，彻底消除抢屏黑屏与闪退）：

- **引擎核心**：基于 [ONScripter-Yuri](https://github.com/YuriSizuku/OnscripterYuri) 官方 `onsyuri_libretro` 交叉编译为 aarch64 `onsyuri_libretro.so`，并修复了中文 GBK 三字节缓冲区溢出闪退问题。
- **原生集成**：安装脚本仅在 `/data` 分区写入核心与 `[ons]` 配置，直接复用 BananaOS 主菜单的游戏列表、封面、RetroArch 渲染、手柄映射、着色器与热键退出。

## 使用教程

### 1. 部署与安装（免 SSH）

1. 下载并解压 `bananaos-ons-libretro.zip`。
2. 将 `ons` 整个目录复制到 TF 卡的 `roms/ports/ons/`。
3. 将 `ons/ONS安装.sh` 和 `ons/ONS卸载.sh` 复制到 `roms/ports/` 下。
4. 在掌机 **Ports** 中点一次「**ONS安装**」，完成后**重启一次菜单**即可在主界面看到 **ONScripter** 机种。

> （如使用 SSH，也可直接运行 `sh /data/roms/ports/ons/install.sh`）

### 2. 放游戏与游玩

- 将 ONS 游戏文件夹放到 TF 卡的 **`roms/ons/<游戏名>/`**（目录内需包含 `nscript.dat` 或 `0.txt`）。
- 在主界面进入 **ONScripter**，直接选择游戏启动即可。

### 3. 卸载与日志

- **卸载**：在 Ports 中点一次「**ONS卸载**」（或运行 `sh /data/ons/uninstall.sh`），自动还原 `systems.conf` 与 `settings.conf`，不会删除 `/roms/ons` 下的游戏与存档。
- **日志**：安装/卸载日志会写入 TF 卡根目录 `roms/ons-install.log`。
