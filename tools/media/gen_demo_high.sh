#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Video de demostracion en H.264 HIGH (CABAC, sin B-frames), 10 s, 800x480, 30 fps.
# Misma imagen que gen_demo.sh (baseline) para comparar en pantalla baseline vs high.
# Uso: gen_demo_high.sh <salida.h264> <fuente.ttf>
F=$2
ffmpeg -hide_banner -loglevel error -y -f lavfi -i "gradients=s=800x480:r=30:d=10:c0=0x101830:c1=0x204880:c2=0x5030a0:c3=0x103050:speed=0.02" \
 -f lavfi -i "color=c=0xff5050:s=60x60:r=30:d=10" -filter_complex \
 "[0][1]overlay=x='370+300*sin(2*PI*t/3)':y=390,drawtext=fontfile=$F:text='mib1-carplay HIGH':fontsize=80:fontcolor=white:x=(w-text_w)/2:y=110,\
drawtext=fontfile=$F:text='Video H.264 High en tu Audi':fontsize=38:fontcolor=0xc0e0ff:x=(w-text_w)/2:y=225,\
drawtext=fontfile=$F:text='%{pts\:flt} s':fontsize=48:fontcolor=yellow:x=(w-text_w)/2:y=300,format=yuv420p" \
 -t 10 -c:v libx264 -profile:v high -level 4.0 -bf 0 -g 30 -b:v 1200k -maxrate 1500k -bufsize 1500k -x264-params "annexb=1:repeat-headers=1:cabac=1" -f h264 "$1"
