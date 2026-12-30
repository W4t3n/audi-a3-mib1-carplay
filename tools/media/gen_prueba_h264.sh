#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Genera los H.264 de prueba (Annex-B, 800x480, 30 fps, 5 s, sin B-frames, SPS/PPS repetidos)
# que imitan lo que envia el Carlinkit. Salida: <carpeta>/prueba_{base,high}_800x480.h264
D=${1:-.}
for p in baseline:base high:high; do
  ffmpeg -hide_banner -loglevel error -y -f lavfi -i "testsrc2=size=800x480:rate=30" -t 5 \
    -c:v libx264 -profile:v ${p%%:*} -level 4.0 -pix_fmt yuv420p -bf 0 -g 30 \
    -x264-params "annexb=1:repeat-headers=1" -f h264 "$D/prueba_${p##*:}_800x480.h264"
done
