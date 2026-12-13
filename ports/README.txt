BananaOS ONScripter 版
==========================

安装（免刷机）
把 zip 整个解压到 TF 卡「数据分区根目录」就行 —— 解出来的 ons/ 和 roms/ 并排。
入口脚本 roms/ports/ONS模拟器.sh 会在里面。

  解到 roms/ports 里也可以：启动器以自己所在的目录为准，不再要求 /data/ons。
  （以前二进制写死 /data/ons，放错一层就闪退；现在不会了）

游戏放这里：/roms/ons/<游戏名>/
  一个游戏一个文件夹，里面要有 0.txt 或 nscript.dat 或 arc.nsa
  想自定义显示名，在游戏目录里放一个 title.txt 写一行中文名

怎么用
  掌机主界面进 Ports，打开「ONS模拟器」
  短按任意键 = 确认（启动游戏 / 进设置）    长按任意键 ≥0.8 秒 = 返回、退出
  方向键选择，设置里左右改值
  「设置」是列表最后一项，选到它短按进去
  设置里可选文本编码（中文汉化包一般是 GBK）、画面比例、游戏目录

  ⚠ 为什么不写 A/B：各机型物理键映射不一样（这台机器 A/B 是反的），
    写死键位会出现"按 A 直接退出"。所以只认按多久，不认按哪个键。

文件（少一个都可能闪退）
  ons-ui         像素风启动器（界面）
  onsyuri        ONScripter 引擎（官方 v0.7.7beta arm64 预编译，未改动）
  assets/        像素字体，界面文字全靠它，必须有
  save/          存档目录（引擎写的）
  ONS模拟器.sh    Ports 入口
  README.txt     本文件

依赖
  引擎只依赖 libc / libm / ld-linux（SDL2 全家桶都静态编在里面了），
  要求 GLIBC ≤ 2.32，设备是 2.34，够用
  启动器要 libdrm + libfreetype（libstdc++/libgcc 已静态链进二进制）
  系统里都有，不用额外装

为什么用官方版
  自己从源码编出来的版本，在 Ubuntu 的 FORTIFY 下会撞上游一个历史越界，
  一进游戏就 abort；官方发布版是 GCC 11 编的，同一份中文剧本跑得很干净。
  所以引擎用官方预先编好的，我们只在外面加启动器和目录修正。

日志（闪退先看这个）
  roms/ons-launch.log     入口脚本日志：找到的目录、退出码、两个子日志都会抄进来
  ons/ui.log              启动器自己的日志（在 ons 目录里，跟 ons-ui 并排）
  ons/last-run.log        引擎的输出
  ons/config.ini          设置
  以上都跟着 ons/ 走，不再固定写 /data/ons

  引擎如果崩了，last-run.log 里会有「=== 引擎收到信号 N，调用栈 ===」
  和一段函数名，直接把那段发我就能定位，不用再猜。

已知限制（M0）
  游戏画面走 SDL2 的 kmsdrm，只驱动一块屏 —— 双屏输出要另编一版带
  BananaOS 后端的引擎（源码在本仓库 src/display_banana.cpp，等 M1 再接）
  上屏按等比居中显示，16:9 的游戏在 4:3 屏上会上下留黑边
