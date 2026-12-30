#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Prueba en PC del receptor AirPlay. Uso: prueba.sh <mbedtls-3.6.5> <lwip-2.2.0> [carpeta de trabajo]
set -e
R=$(cd "$(dirname "$0")/../.." && pwd); M=$1; L=$2; T=${3:-/tmp/airplay_pc}; mkdir -p "$T"
[ -f "$T/libmbed_pc.a" ] || sh "$R/tools/qnx65/mbedtls.sh" pc "$M" "$T/libmbed_pc.a"
S="$L/src"
gcc -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -w -DLWIP_NETIF_LOOPBACK=1 -DMEM_ALIGNMENT=8 -DMEMP_NUM_TCP_PCB=40 -DuECC_PLATFORM=uECC_arch_other \
  "-DMBEDTLS_CONFIG_FILE=\"mbedtls_mmi.h\"" -I"$R/tests/airplay/pega" -I"$R/third_party/lwip-port" -I"$S/include" -I"$R/src/carplay" -I"$R/src/mfi" \
  -I"$R/third_party/monocypher" -I"$R/third_party/micro-ecc" -I"$R/tools/qnx65" -I"$M/include" -o "$T/banco" \
  "$R/tests/airplay/banco.c" "$R/src/carplay/airplay.c" "$R/src/carplay/red_lwip.c" "$R/src/carplay/ap_cripto.c" "$R/src/carplay/cp_bplist.c" \
  "$R/src/mfi/mfi_identity.c" "$R/src/mfi/mfi_sha256.c" "$R/third_party/micro-ecc/uECC.c" "$R/third_party/monocypher/"*.c "$R/third_party/lwip-port/lwip_glue.c" \
  $(for f in init def inet_chksum ip mem memp netif pbuf stats sys tcp tcp_in tcp_out timeouts udp; do echo "$S/core/$f.c"; done) \
  $(for f in ethip6 icmp6 inet6 ip6 ip6_addr ip6_frag mld6 nd6; do echo "$S/core/ipv6/$f.c"; done) "$S/netif/ethernet.c" "$T/libmbed_pc.a"
python3 "$R/tests/airplay/iphone_airplay.py" "$T/banco" "$T/datos"
