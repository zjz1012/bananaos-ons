BananaOS ONScripter 双屏版
==========================

安装（免刷机，两步）
1. 把整个 ons 文件夹复制到 TF 卡数据分区根目录，即 /data/ons/
2. 把 ons/ONS模拟器.sh 复制到 roms/ports/

游戏放这里：/roms/ons/<游戏名>/
  一个游戏一个文件夹，里面要有 nscript.dat 或 arc.nsa
  想自定义显示名，在游戏目录里放一个 title.txt 写一行中文名

怎么用
  掌机主界面进 Ports，打开「ONS模拟器」
  A 启动游戏    X 设置    B 退出
  方向键选择，设置里左右改值
  设置里可选文本编码（中文汉化包一般是 GBK）、画面比例、游戏目录

文件
  ons-ui         像素风启动器（界面）
  onsyuri        ONScripter 引擎（双屏输出）
  ONS模拟器.sh    Ports 入口
  README.txt     本文件

依赖
  引擎是静态链接的，只要 libdrm
  启动器要 libfreetype / libstdc++，跟 BananaOS 自带的 banana-ui 同一套
  系统里都有，不用额外装

日志
  /data/ons/config.ini    设置
  /data/ons/last-run.log  上一次启动的输出

已知限制（M0）
  下屏在游戏运行时还是静态面板，存档/回顾信息要 M1 才接
  上屏按等比居中显示，4:3 的游戏在宽屏上会有左右黑边（设置里可改拉伸）
