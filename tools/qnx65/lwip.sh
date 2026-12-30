#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Compila lwIP 2.2.0 (BSD-3-Clause) en modo NO_SYS para la MMI (QNX 6.5 ARM).
# Uso: lwip.sh <carpeta lwip> <salida.a>
# Las fuentes de lwIP no van en el repo: https://github.com/lwip-tcpip/lwip (STABLE-2_2_0_RELEASE).
set -e
D=$(cd "$(dirname "$0")" && pwd)
R=$(cd "$D/../.." && pwd)
L=$1/src
PORT=$R/third_party/lwip-port
B=$(mktemp -d)
CC="clang --target=armv7a-none-eabi -march=armv7-a -marm -mfloat-abi=softfp -mfpu=vfpv3-d16 -O2 \
 -ffreestanding -fno-builtin -fno-stack-protector -fno-common -w"
INC="-I$L/include -I$PORT -I$D/include"
AR=llvm-ar-18; command -v $AR >/dev/null || AR=llvm-ar

CORE="init def inet_chksum ip mem memp netif pbuf stats sys tcp tcp_in tcp_out timeouts udp"
CORE6="ethip6 icmp6 inet6 ip6 ip6_addr ip6_frag mld6 nd6"
for f in $CORE;  do $CC $INC -c -o "$B/$f.o"   "$L/core/$f.c";      done
for f in $CORE6; do $CC $INC -c -o "$B/i6_$f.o" "$L/core/ipv6/$f.c"; done
$CC $INC -c -o "$B/ethernet.o" "$L/netif/ethernet.c"
$CC $INC -c -o "$B/glue.o"     "$PORT/lwip_glue.c"
rm -f "$2"; $AR rcs "$2" "$B"/*.o; rm -rf "$B"
echo "OK: $2"
