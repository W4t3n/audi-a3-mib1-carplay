#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Compila de FFmpeg 7.1.1 (LGPL-2.1-or-later) solo el descodificador H.264, para el procesador de la MMI (Tegra 2: sin NEON).
# Uso: ffmpeg.sh mmi|pc <carpeta FFmpeg-n7.1.1> <carpeta de salida>     (deja libavcodec.a, libavutil.a y config.h)
# Las fuentes no van en el repositorio: https://github.com/FFmpeg/FFmpeg/archive/refs/tags/n7.1.1.tar.gz
# Para mmi hace falta gcc-arm-linux-gnueabi: se usan sus cabeceras; lo que falta en la MMI lo pone rt_ffmpeg.c
set -e
F=$(cd "$2" && pwd); mkdir -p "$3"; cd "$3"
C="--disable-everything --disable-programs --disable-doc --disable-avdevice --disable-avformat --disable-swscale --disable-swresample
 --disable-postproc --disable-avfilter --disable-network --disable-pthreads --disable-debug --disable-iconv --disable-autodetect
 --enable-decoder=h264 --enable-static --disable-shared --disable-pic"
if [ "$1" = mmi ]; then
  # sin accesos desalineados: no se sabe si QNX los permite
  "$F/configure" --enable-cross-compile --cross-prefix=arm-linux-gnueabi- --arch=arm --cpu=cortex-a9 --target-os=linux --disable-neon --disable-fast-unaligned $C \
    --extra-cflags="-marm -mfloat-abi=softfp -mfpu=vfpv3-d16 -mno-unaligned-access -O3 -fno-stack-protector -ffunction-sections -fdata-sections -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0" > configure.txt 2>&1
else "$F/configure" --disable-asm $C > configure.txt 2>&1; fi
make -j"$(nproc)" > make.txt 2>&1
echo "OK: $(pwd)"
