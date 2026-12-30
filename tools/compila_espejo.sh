#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Compila bin/espejo para la MMI. Uso: compila_espejo.sh <carpeta mbedtls-3.6.5> <carpeta FFmpeg-n7.1.1> <salida>
set -e
R=$(cd "$(dirname "$0")/.." && pwd); B=${QCC65_BUILD:-$R/tools/qnx65/build}; mkdir -p "$B"
[ -f "$B/libmbed.a" ] || sh $R/tools/qnx65/mbedtls.sh mmi "$1" "$B/libmbed.a"
[ -f "$B/ffmpeg/libavcodec/libavcodec.a" ] || sh $R/tools/qnx65/ffmpeg.sh mmi "$2" "$B/ffmpeg"
G=$(dirname "$(arm-linux-gnueabi-gcc -print-libgcc-file-name)")
QCC65_BUILD=$B QCC65_NEEDED="libecpp.so.4" \
QCC65_LIBS="--start-group $B/libmbed.a $B/ffmpeg/libavcodec/libavcodec.a $B/ffmpeg/libavutil/libavutil.a $G/libgcc.a --end-group" \
QCC65_CFLAGS="-DMBEDTLS_CONFIG_FILE=<mbedtls_mmi.h> -I$R/tools/qnx65 -I$1/include -I$2 -I$B/ffmpeg" \
sh $R/tools/qnx65/qcc65.sh -o "$3" $R/src/mib1/espejo.c $R/src/espejo/qt_proto.c $R/src/transport/iphone_qnx.c $R/src/pareja/pareja.c \
  $R/src/pareja/mux_apple.c $R/src/entrada/dsi_teclas.c $R/src/entrada/dsi_red.c $R/tools/qnx65/rt_arm.c $R/tools/qnx65/rt_ffmpeg.c
