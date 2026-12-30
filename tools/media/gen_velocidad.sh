#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Videos de 5 s de la ronda 12: que opcion de H.264 frena el decodificador de la MMI.
# Uso: gen_velocidad.sh <origen.h264 de gen_demo_high.sh> <carpeta de salida>
T=$(mktemp -d)
ffmpeg -v error -y -r 30 -i "$1" -t 5 -pix_fmt yuv420p "$T/src.y4m"
g() { ffmpeg -v error -y -i "$T/src.y4m" -c:v libx264 -profile:v $3 -level $4 -bf 0 -g 30 -b:v $2 -maxrate $2 -bufsize $2 -x264-params "annexb=1:repeat-headers=1:$5" -f h264 "$SAL/$1.h264"; }
SAL=$2
g v1_base 1200k baseline 3.1 "ref=1"
g v3_main_cabac 1200k main 3.1 "cabac=1:ref=1:weightp=0"
g v4_high_cavlc 1200k high 3.1 "cabac=0:ref=1:weightp=0:8x8dct=1"
g v5_high_cabac 1200k high 3.1 "cabac=1:ref=1:weightp=0:8x8dct=1"
g v6_high_lento 400k high 3.1 "cabac=1:ref=1:weightp=0:8x8dct=1"
g v7_high_ref3 1200k high 4.0 "cabac=1:ref=3:weightp=2:8x8dct=1"
g v8_base_ref3 1200k baseline 4.0 "ref=3"
rm -r "$T"
