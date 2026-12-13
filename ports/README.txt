BananaOS ONScripter 双屏版
==========================

安装（免刷机，两步）
1. 把整个 ons 文件夹放到 TF 卡「数据分区根目录」，最终路径必须是 /data/ons/
   放完后 /data 下面应该直接看到 ons/，不是 roms/ports/ons/
2. 把 ons/ONS模拟器.sh 复制到 roms/ports/

  ⚠ 最常见的错：把 zip 整个解到 roms/ports 里，变成 roms/ports/ons/ons-ui，
    启动器找不到就闪退。现在脚本会自己找到这种放错的位置并建软链纠正，
    zip 根目录也带了一份入口脚本，所以整个解到 roms/ports 也能直接用。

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
  onsyuri        ONScripter 引擎（双屏输出）
  assets/        像素字体，界面文字全靠它，必须有
  save/          存档目录（引擎写的）
  ONS模拟器.sh    Ports 入口
  README.txt     本文件

依赖
  引擎是静态链接的，只要 libdrm
  启动器要 libfreetype（libstdc++/libgcc 已静态链进二进制，不再依赖设备版本）
  系统里都有，不用额外装

日志（闪退先看这个）
  roms/ons-launch.log     入口脚本日志：找到的目录、退出码、下面两个日志都会抄进来
  /data/ons/ui.log        启动器自己的日志，闪退原因都写在这
  /data/ons/last-run.log  引擎的输出
  /data/ons/config.ini    设置

已知限制（M0）
  下屏在游戏运行时还是静态面板，存档/回顾信息要 M1 才接
  上屏按等比居中显示，16:9 的游戏在 4:3 屏上会上下留黑边（设置里可改拉伸）
