#!/bin/ksh
# SPDX-License-Identifier: GPL-3.0-or-later
# mib1-carplay - diag_usb.sh
# Diagnostico USB de SOLO LECTURA: que ve el MMX en el USB de la guantera (AMI).
# Cada comando tiene un limite de 20 s para que nada se quede colgado.
# Muestra el resultado en pantalla y lo guarda en <SD>/mib1_diag/

trap '' 2
export PATH=/proc/boot:/sbin:/bin:/usr/bin:/usr/sbin:/net/mmx/bin:/net/mmx/usr/bin:/net/mmx/usr/sbin:/net/mmx/sbin:/net/mmx/mnt/app/root/bin-target:/net/mmx/mnt/app/armle/bin:/net/mmx/mnt/app/armle/sbin:/net/mmx/mnt/app/armle/usr/bin:/net/mmx/mnt/app/armle/usr/sbin
export LD_LIBRARY_PATH=/net/mmx/mnt/app/root/lib-target:/net/mmx/mnt/eso/lib:/net/mmx/eso/lib:/net/mmx/mnt/app/usr/lib:/net/mmx/mnt/app/armle/lib:/net/mmx/mnt/app/armle/lib/dll:/net/mmx/mnt/app/armle/usr/lib
unset LD_PRELOAD

SD=${USB:-/net/mmx/fs/usb0_0}
OUT=${RES:-$SD/mib1_diag}
echo "mib1-carplay: diagnostico USB (solo lectura)"
mount -uw $SD 2>/dev/null
mkdir -p $OUT || { echo "ERROR: no puedo escribir en la SD"; exit 0; }

# t <n> <fichero> <comando...> : ejecuta con limite de 20 s
t() {
    n=$1; f=$OUT/$2; shift 2
    echo "$n $* ..."
    echo "### $*" >> $f
    ( "$@" ) >> $f 2>&1 &
    p=$!
    i=0
    while kill -0 $p 2>/dev/null; do
        if [ $i -ge 20 ]; then
            kill -9 $p 2>/dev/null
            echo "    COLGADO (cortado a los 20 s)"
            echo "### COLGADO, cortado a los 20 s" >> $f
            return
        fi
        sleep 1; i=$((i+1))
    done
    echo "    ok (${i} s)"
    echo "" >> $f
}

rm -f $OUT/*.txt 2>/dev/null
# El comando "usb" usa -N (mayuscula) para elegir el bus (con -n daba error y salia vacio)
t "1/9" usb.txt         on -f mmx usb -N /dev/io-usb/io-usb -vvv
t "2/9" usb1.txt        on -f mmx usb -N /dev/io-usb/io-usb1 -vvv
t "3/9" usbsimple.txt   on -f mmx usb -vv
t "4/9" dev.txt         ls -l /net/mmx/dev /net/mmx/dev/io-usb
t "5/9" fs.txt          ls -l /net/mmx/fs
t "6/9" pps.txt         ls -lR /net/mmx/ramdisk/pps
t "7/9" ppsdev.txt      ksh -c 'for f in /net/mmx/ramdisk/pps/device/* /net/mmx/ramdisk/pps/driver/* /net/mmx/ramdisk/pps/mount/*; do echo "--- $f"; cat $f; echo; done'
t "8/9" slog.txt        ksh -c "on -f mmx sloginfo | grep -i -E 'usb|umass|ehci|ipod|ami|vbus' | tail -60"
t "9/9" ser.txt         ls -l /net/mmx/dev/ser13 /net/mmx/dev/umass /net/mmx/dev/ipod

sync
echo ""
echo "--- Dispositivos USB vistos ---"
grep -iE "Vendor|Product|Manufacturer|Class|Device Address|Speed" $OUT/usb.txt $OUT/usb1.txt $OUT/usbsimple.txt 2>/dev/null | head -30
mount -ur $SD 2>/dev/null
echo ""
echo "FIN. Haz una foto de esta pantalla (sube con la ruleta)."
trap 2
exit 0
