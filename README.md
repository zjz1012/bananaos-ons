# ONScripter Yuri — BananaOS Store App

<p>
  <img src="assets/icon-256.png" width="72" align="left" style="margin-right: 14px;" alt="ONScripter Yuri" />
  <b>BananaOS 官方商店适配版 ONScripter 视觉小说引擎（<code>onsyuri_libretro</code>）</b><br/>
  纯 <code>/data</code> 安装、零系统分区改动、自动接入 BananaOS 原生 <b>ONScripter</b> 机种菜单。<br/>
  <a href="https://github.com/zjz1012/bananaos-ons/releases/latest"><b>⬇ 前往 Releases 下载最新商店安装包（bananaos-ons-2.0.0-aarch64.zip）</b></a>
</p>

<br clear="left"/>

![ONScripter 预览](store/apps/onsyuri/screen.png)

## 简介

基于上游 [ONScripter-Yuri](https://github.com/YuriSizuku/OnscripterYuri) 官方 `onsyuri_libretro` 核心交叉编译（aarch64，静态链接 C++ 运行时与全部依赖），专为 **Anbernic RG DS / RG DS Plus（BananaOS 0.7.0+）** 打造：

- **原生菜单集成**：安装后自动在 `/data/banana/systems.conf` 注册 **ONScripter** 机种，直接复用 BananaOS 原生游戏列表、封面、着色器、手柄映射与热键退出。
- **中文 GBK 溢出修复**：放大上游 `coding2utf16` 静态缓冲区并关闭 `FORTIFY_SOURCE` 误杀，解决中文视觉小说进游戏闪退问题。
- **性能档位优化**：默认启用 `perf = performance`，保障画面与音频流畅运行。
- **零系统分区改动**：全部文件位于 `/data`，刷机升级不丢失，支持一键干净卸载。

## 安装方式

### 方式一：BananaOS 商店在线安装（推荐）

在掌机 **商店（Store）** 中搜索 **ONScripter Yuri** 直接安装，安装脚本会自动写入核心并注册 `[ons]` 机种。装完后**重启一次菜单**即可在主界面看到 **ONScripter**。

### 方式二：离线手动安装（免 SSH）

1. 前往 [Releases](https://github.com/zjz1012/bananaos-ons/releases/latest) 下载 `bananaos-ons-2.0.0-aarch64.zip` 并解压。
2. 将解压出的 `ons` 整个文件夹复制到 TF 卡的 **`roms/ports/ons/`**。
3. 将 `ons/ONS安装.sh` 和 `ons/ONS卸载.sh` 复制到 **`roms/ports/`** 下。
4. 插回掌机，在 **Ports** 中点击一次「**ONS安装**」，完成后**重启一次菜单**即可生效。

> 如使用 SSH，也可直接执行 `sh /data/roms/ports/ons/install.sh`。

## 放游戏与游玩

1. 将 ONS 游戏文件夹放入 TF 卡的 **`roms/ons/<游戏名>/`**（目录内需包含 `nscript.dat` 或 `0.txt`）。
2. 在掌机主界面进入 **ONScripter** 机种，直接选择游戏即可通过 RetroArch 启动游玩。

## 卸载与日志

- **一键卸载**：在 Ports 中点击「**ONS卸载**」，或运行 `sh /data/ons/uninstall.sh`（自动还原 `systems.conf` 与 `settings.conf`，**不会删除** `/roms/ons` 下的游戏与存档）。
- **安装日志**：离线安装/卸载日志写入 TF 卡 `roms/ons-install.log`。

## 许可证

GPL-2.0-only（遵循上游 ONScripter-Yuri 开源协议）。
