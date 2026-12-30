#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Compila bin/sonda_nativa para la MMI (vía CarPlay nativo).
#   N1-N5: USB mux cfg6 + pareja/TLS + carkit + iAP2 + MFi (probado en coche).
#   N6: enlace CDC-NCM + pila lwIP (NO_SYS) + receptor AirPlay (escucha) + CarPlayStartSession.
# Uso: compila_sonda.sh <carpeta mbedtls-3.6.5> <salida> [carpeta lwip-2.2.0]
# lwIP: https://github.com/lwip-tcpip/lwip (STABLE-2_2_0_RELEASE). Monocypher va incorporado.
set -e
R=$(cd "$(dirname "$0")/.." && pwd); B=${QCC65_BUILD:-$R/tools/qnx65/build}; mkdir -p "$B"
M=$1; OUT=$2; LW=${3:-${LWIP_DIR:-$R/../lwip-src}}
[ -n "$M" ] && [ -n "$OUT" ] || { echo "uso: compila_sonda.sh <mbedtls-3.6.5> <salida> [lwip-2.2.0]"; exit 1; }
[ -d "$LW/src/include" ] || { echo "falta lwIP en $LW (pasa la carpeta como 3er argumento o LWIP_DIR=...)"; exit 1; }
[ -f "$B/libmbed.a" ] || sh "$R/tools/qnx65/mbedtls.sh" mmi "$M" "$B/libmbed.a"
[ -f "$B/liblwip.a" ] || sh "$R/tools/qnx65/lwip.sh" "$LW" "$B/liblwip.a"
# libgcc no hace falta: rt_arm.c + aeabi_compat.c dan los helpers de ARM. Se añade solo si existe.
GCCLIB=$(arm-linux-gnueabi-gcc -print-libgcc-file-name 2>/dev/null || true)
[ -f "$GCCLIB" ] && GRP="--start-group $B/libmbed.a $B/liblwip.a $GCCLIB --end-group" \
                 || GRP="--start-group $B/libmbed.a $B/liblwip.a --end-group"
QCC65_BUILD="$B" \
QCC65_LIBS="$GRP" \
QCC65_CFLAGS="-DMIB1_MMI -DMBEDTLS_CONFIG_FILE=<mbedtls_mmi.h> -I$R/tools/qnx65 -I$M/include \
 -I$R/src/pareja -I$R/src/carplay -I$R/src/mfi -I$R/third_party/micro-ecc -I$R/src/transport \
 -I$R/third_party/lwip-port -I$LW/src/include -I$R/third_party/monocypher" \
sh "$R/tools/qnx65/qcc65.sh" -o "$OUT" \
  "$R/src/mib1/sonda_nativa.c" \
  "$R/src/transport/carplay_usb_qnx.c" \
  "$R/src/pareja/pareja.c" "$R/src/pareja/mux_apple.c" \
  "$R/src/carplay/iap2.c" "$R/src/carplay/iap2_carplay.c" \
  "$R/src/carplay/ncm.c" "$R/src/carplay/airplay.c" "$R/src/carplay/red_lwip.c" "$R/src/carplay/ap_cripto.c" "$R/src/carplay/cp_bplist.c" \
  "$R/src/mfi/mfi_identity.c" "$R/src/mfi/mfi_sha256.c" \
  "$R/third_party/micro-ecc/uECC.c" \
  "$R/third_party/monocypher/monocypher.c" "$R/third_party/monocypher/monocypher-ed25519.c" \
  "$R/tools/qnx65/rt_arm.c"
echo "OK: $OUT"
