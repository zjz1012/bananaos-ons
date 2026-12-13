#!/bin/sh
# BananaOS ONS 模拟器入口
# 放置位置：TF 卡数据分区 roms/ports/ONS模拟器.sh
# 真正的界面是 /data/ons/ons-ui（像素风启动器），这里只是 Ports 的入口转发。

UI=/data/ons/ons-ui

if [ ! -x "$UI" ]; then
    echo "找不到 $UI"
    echo "请确认 ons 文件夹已整个复制到 /data/ 下（即 /data/ons/）"
    sleep 3
    exit 1
fi

exec "$UI"
