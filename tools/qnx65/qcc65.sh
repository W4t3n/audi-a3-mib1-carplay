#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# mib1-carplay - compila un programa C para la MMI (QNX 6.5.0 SP1, ARMv7, EABI5, softfp)
# sin el SDK de QNX: clang + ld.lld + libc.so.3 de pega (solo para enlazar).
# Uso: qcc65.sh -o salida fuente1.c [fuente2.c ...]
# QCC65_NEEDED="libcpp.so.4 ..." anade bibliotecas de la MMI que deben cargarse con el programa
# QCC65_CFLAGS="-I..."  opciones para las fuentes;  QCC65_LIBS="x.a"  bibliotecas que se meten dentro del programa
set -e
D=$(cd "$(dirname "$0")" && pwd)
R=$(cd "$D/../.." && pwd)
B=${QCC65_BUILD:-$D/build}
mkdir -p "$B/stub"
CFLAGS="--target=armv7a-none-eabi -march=armv7-a -marm -mfloat-abi=softfp -mfpu=vfpv3-d16 \
 -O2 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-exceptions \
 -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-common -Wall \
 -DuECC_PLATFORM=uECC_arch_other"
[ "$1" = "-o" ] || { echo "uso: $0 -o salida fuente.c ..."; exit 1; }
OUT=$2; shift 2
clang $CFLAGS -fPIC -c -o "$B/stub/libc_stub.o" "$D/libc_stub.c"
ld.lld -shared -soname libc.so.3 --hash-style=sysv -o "$B/stub/libc.so.3" "$B/stub/libc_stub.o"
clang $CFLAGS -c -o "$B/crt0.o" "$D/crt0.S"
# __aeabi_mem* que genera clang y que la libc de QNX 6.5 no exporta
clang $CFLAGS -I"$D/include" -c -o "$B/aeabi_compat.o" "$D/aeabi_compat.c"
OBJS="$B/aeabi_compat.o"
for s in "$@"; do o="$B/$(basename "$s").o"; \
  clang $CFLAGS -I"$D/include" -I"$R/src/mfi" -I"$R/third_party/micro-ecc" $QCC65_CFLAGS -c -o "$o" "$s"; \
  OBJS="$OBJS $o"; done
EXTRA=""
for n in $QCC65_NEEDED; do
  printf '' | clang $CFLAGS -fPIC -x c -c -o "$B/stub/vacio.o" -
  ld.lld -shared -soname "$n" --hash-style=sysv -o "$B/stub/$n" "$B/stub/vacio.o"; EXTRA="$EXTRA $B/stub/$n"
done
ld.lld -o "$OUT" -e _start --dynamic-linker=/usr/lib/ldqnx.so.2 --hash-style=sysv \
  --image-base=0x100000 -z max-page-size=0x1000 -z norelro -z nognustack --no-rosegment \
  --build-id=none "$B/crt0.o" $OBJS $QCC65_LIBS --gc-sections --no-as-needed $EXTRA "$B/stub/libc.so.3"
# e_flags igual que los binarios de la MMI (0x05000002)
printf '\002\000\000\005' | dd of="$OUT" bs=1 seek=36 conv=notrunc 2>/dev/null
echo "OK: $OUT"
