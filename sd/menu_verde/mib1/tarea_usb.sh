#!/bin/ksh
# SPDX-License-Identifier: GPL-3.0-or-later
# mib1-carplay - tarea_usb.sh  (vive en la SD, no cambia nunca)
# Busca un pendrive en el USB del coche y ejecuta <pendrive>/mib1/tarea.sh.
# Los resultados se guardan en el propio pendrive (<pendrive>/mib1/resultados/).
# Asi la SD se queda en el coche y solo se lleva el pendrive al PC.

trap '' 2
export PATH=/proc/boot:/sbin:/bin:/usr/bin:/usr/sbin:/net/mmx/bin:/net/mmx/usr/bin:/net/mmx/usr/sbin:/net/mmx/sbin:/net/mmx/mnt/app/root/bin-target:/net/mmx/mnt/app/armle/bin:/net/mmx/mnt/app/armle/sbin:/net/mmx/mnt/app/armle/usr/bin:/net/mmx/mnt/app/armle/usr/sbin
export LD_LIBRARY_PATH=/net/mmx/mnt/app/root/lib-target:/net/mmx/mnt/eso/lib:/net/mmx/eso/lib:/net/mmx/mnt/app/usr/lib:/net/mmx/mnt/app/armle/lib:/net/mmx/mnt/app/armle/lib/dll:/net/mmx/mnt/app/armle/usr/lib
unset LD_PRELOAD

echo "mib1-carplay: buscando pendrive..."
USB=""
for d in /net/mmx/fs/usb0_0 /net/mmx/fs/usb1_0 /net/mmx/fs/usb0 /net/mmx/fs/usb1 /net/mmx/fs/usb0_1; do
    if [ -f "$d/mib1/tarea.sh" ]; then USB=$d; break; fi
done

if [ -z "$USB" ]; then
    echo "ERROR: no encuentro mib1/tarea.sh en ningun pendrive."
    echo "Unidades que ve la MMI:"
    ls /net/mmx/fs
    echo ""
    echo "FIN"
    exit 0
fi

echo "Pendrive: $USB"
mount -uw "$USB" 2>/dev/null
export USB
export RES="$USB/mib1/resultados"
mkdir -p "$RES" 2>/dev/null || echo "AVISO: no puedo escribir en el pendrive"
echo ""
ksh "$USB/mib1/tarea.sh"
sync
mount -ur "$USB" 2>/dev/null
echo ""
echo "FIN. Ya puedes sacar el pendrive."
trap 2
exit 0
