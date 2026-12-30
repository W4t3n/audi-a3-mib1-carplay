#!/bin/ksh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# inventario_rapido.sh — versión corta y de SOLO LECTURA del inventario, pensada para
# ejecutarse dentro de la instalación por SD (FinalScript de M.I.B., límite ~300 s).
# No recorre el sistema de ficheros entero: solo listados y comandos rápidos.
#
# Uso: ksh inventario_rapido.sh <ruta_de_la_SD>
# Deja los resultados en <SD>/mib1_inventario/

SD="${1:-/net/mmx/fs/sda0}"
OUT="$SD/mib1_inventario"
echo "mib1-carplay: inventario rapido (solo lectura de la MMI)"
mount -uw "$SD" 2>/dev/null
mkdir -p "$OUT" 2>/dev/null || { echo "ERROR: no puedo escribir en la SD"; exit 0; }

r() {  # r <fichero> <comando...>
    f="$OUT/$1"; shift
    echo "### $*" >> "$f"
    ( "$@" ) >> "$f" 2>&1
    echo "" >> "$f"
}

echo "mib1-carplay inventario_rapido $(date 2>/dev/null)" > "$OUT/00_resumen.txt"

for n in mmx rcc; do
    [ -d /net/$n ] || continue
    r sistema_$n.txt  on -f $n uname -a
    r sistema_$n.txt  on -f $n pidin info
    r sistema_$n.txt  on -f $n mount
    r sistema_$n.txt  on -f $n df -k
    r procesos_$n.txt on -f $n pidin -F "%a %b %p %J %N"
    r procesos_$n.txt on -f $n pidin arg
    r red_$n.txt      on -f $n ifconfig -a
    r dev_$n.txt      ls -la /net/$n/dev
    r raiz_$n.txt     ls -la /net/$n /net/$n/proc/boot /net/$n/mnt
done

# Ficheros clave del MMX (solo nombres y tamaños, sin recorrer todo)
for d in /net/mmx/mnt/app/armle/lib /net/mmx/mnt/app/armle/usr/lib \
         /net/mmx/mnt/app/armle/lib/dll /net/mmx/mnt/app/armle/bin \
         /net/mmx/mnt/app/armle/usr/bin /net/mmx/mnt/app/armle/sbin \
         /net/mmx/mnt/app/eso/bin /net/mmx/mnt/app/eso/bin/apps \
         /net/mmx/mnt/app/eso/lib /net/mmx/mnt/app/root/lib-target \
         /net/mmx/mnt/app/eso/hmi/lsd/jars /net/mmx/mnt/app/eso/hmi/engdefs \
         /net/mmx/ifs /net/mmx/etc /net/mmx/dev/io-usb; do
    [ -d "$d" ] && r ficheros_mmx.txt ls -la "$d"
done

r usb.txt on -f mmx usb -vvv
r usb.txt ls -la /net/mmx/fs

echo "fin $(date 2>/dev/null)" >> "$OUT/00_resumen.txt"
sync
mount -ur "$SD" 2>/dev/null
echo "FIN. Ya puedes volver atras (BACK)."
exit 0
