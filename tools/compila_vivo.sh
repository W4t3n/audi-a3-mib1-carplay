#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Compila bin/carplay_vivo para la MMI. Uso: compila_vivo.sh <mbedtls-3.6.5> <FFmpeg-n7.1.1> <lwip-2.2.0> <salida>
set -e
R=$(cd "$(dirname "$0")/.." && pwd); B=${QCC65_BUILD:-$R/tools/qnx65/build}; mkdir -p "$B"; M=$1; F=$2; L=$3
[ -f "$B/libmbed.a" ] || sh $R/tools/qnx65/mbedtls.sh mmi "$M" "$B/libmbed.a"
[ -f "$B/liblwip.a" ] || sh $R/tools/qnx65/lwip.sh "$L" "$B/liblwip.a"
[ -f "$B/ffmpeg/libavcodec/libavcodec.a" ] || sh $R/tools/qnx65/ffmpeg.sh mmi "$F" "$B/ffmpeg"
G=$(dirname "$(arm-linux-gnueabi-gcc -print-libgcc-file-name)")
QCC65_BUILD=$B QCC65_NEEDED="libecpp.so.4" \
QCC65_LIBS="--start-group $B/libmbed.a $B/liblwip.a $B/ffmpeg/libavcodec/libavcodec.a $B/ffmpeg/libavutil/libavutil.a $G/libgcc.a --end-group" \
QCC65_CFLAGS="-DMIB1_MMI -DMBEDTLS_CONFIG_FILE=<mbedtls_mmi.h> -I$R/tools/qnx65 -I$M/include -I$F -I$B/ffmpeg -I$R/src/pareja -I$R/src/carplay -I$R/src/transport -I$R/third_party/lwip-port -I$L/src/include -I$R/third_party/monocypher" \
sh $R/tools/qnx65/qcc65.sh -o "$4" $R/src/mib1/carplay_vivo.c $R/src/espejo/qt_proto.c $R/src/transport/iphone_qnx.c $R/src/pareja/pareja.c \
  $R/src/pareja/mux_apple.c $R/src/entrada/dsi_teclas.c $R/src/entrada/dsi_red.c $R/tools/qnx65/rt_arm.c $R/tools/qnx65/rt_ffmpeg.c \
  $R/src/transport/carplay_usb_qnx.c $R/src/carplay/iap2.c $R/src/carplay/iap2_carplay.c $R/src/carplay/ncm.c $R/src/carplay/airplay.c \
  $R/src/carplay/red_lwip.c $R/src/carplay/ap_cripto.c $R/src/carplay/cp_bplist.c $R/src/mfi/mfi_identity.c $R/src/mfi/mfi_sha256.c \
  $R/third_party/micro-ecc/uECC.c $R/third_party/monocypher/monocypher.c $R/third_party/monocypher/monocypher-ed25519.c
