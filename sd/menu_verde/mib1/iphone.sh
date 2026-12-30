#!/bin/ksh
# SPDX-License-Identifier: GPL-3.0-or-later
# mib1-carplay - iphone.sh: LA PANTALLA DEL iPHONE EN LA DEL COCHE, para usarlo a diario (programa espejo).
# Vive en la SD y no necesita el pendrive. Se queda en marcha hasta que se apaga la MMI: al enchufar el iPhone se ve,
# al quitarlo vuelve Audi. Se lanza con "PRUEBA: programa propio" del menu verde o con la tarea del pendrive.
#   iphone.sh          lo pone en marcha (si ya lo esta, solo lo dice)
#   iphone.sh parar    lo para
# No es CarPlay y no usa certificados: es la copia de pantalla que hace QuickTime en un Mac.
# Escribe solo en la SD (mib1_iphone/ y mib1/pareja/) y una marca en memoria (/dev/shmem). No toca la memoria interna,
# salvo para quitar los volcados de fallo de este mismo programa.
trap '' 1 2
export PATH=/proc/boot:/sbin:/bin:/usr/bin:/usr/sbin:/net/mmx/bin:/net/mmx/usr/bin:/net/mmx/usr/sbin:/net/mmx/sbin
unset LD_PRELOAD

SD=/net/mmx/fs/sda0
OUT=$SD/mib1_iphone
BIN=$SD/mib1/bin
PAR=$SD/mib1/pareja
MARCA=/dev/shmem/mib1_iphone; [ -d /dev/shmem ] || MARCA=/tmp/mib1_iphone      # en memoria: se borra al reiniciar
LIBMMX=/mnt/app/root/lib-target:/eso/lib:/mnt/app/usr/lib:/mnt/app/armle/lib:/mnt/app/armle/lib/dll:/mnt/app/armle/usr/lib:/root/lib-target
CORE=/net/mmx/mnt/ota/system/core

en_marcha() { [ -f $MARCA ] && kill -0 $(cat $MARCA) 2>/dev/null; }

if [ "$1" = parar ]; then
    if en_marcha; then
        kill -9 $(cat $MARCA) 2>/dev/null
        on -f mmx slay -f espejo >/dev/null 2>&1
        sleep 7
        echo "Parado."
    else echo "No estaba en marcha."; fi
    rm -f $MARCA
    exit 0
fi

# al pulsar la ruleta, el menu verde de debajo puede volver a lanzar esto: solo vale el primero
if en_marcha; then
    echo "mib1-carplay: el iPhone YA ESTA EN MARCHA."
    echo "Enchufalo. BACK mantenido: ir a Audi y volver."
    exit 0
fi

mount -uw $SD 2>/dev/null
mkdir -p $OUT $PAR || { echo "ERROR: no puedo escribir en la SD"; exit 0; }
[ -f $BIN/espejo ] || { echo "ERROR: falta mib1/bin/espejo en la SD"; exit 0; }
[ -f $OUT/espejo.txt ] && mv $OUT/espejo.txt $OUT/anterior.txt
rm -f $OUT/caida_* $OUT/espejo_cuentas.txt $OUT/aviso_*

# si se cae, se vuelve a lanzar; si se cae muchas veces seguidas, se deja
vigila() {
    n=0
    while [ $n -lt 6 ]; do
        t0=$SECONDS
        LD_LIBRARY_PATH=$LIBMMX:$LD_LIBRARY_PATH NVRM_ROBUST=DISABLED on -f mmx $BIN/espejo $OUT 0 carteles=1 aparca=1 pareja=$PAR/iphone.txt semilla=$PAR/semilla > /dev/null 2> $OUT/error.log
        n=$((n+1))
        cp $OUT/espejo.txt $OUT/caida_$n.txt 2>/dev/null
        for f in $CORE/espejo.* $CORE/espejo; do
            if [ -f "$f" ]; then cp "$f" $OUT/caida_$n.core && rm -f "$f"; fi
        done
        sync
        [ $((SECONDS-t0)) -gt 600 ] && n=1
        sleep 4
    done
    rm -f $MARCA
}
vigila < /dev/null > /dev/null 2>&1 &
echo $! > $MARCA
sleep 3
if en_marcha && [ -s $OUT/espejo.txt ]; then
    echo "mib1-carplay: EN MARCHA"
    echo ""
    echo ">>> Quita el pendrive (si esta) y enchufa el iPhone."
    echo ">>> BACK mantenido 1 s: ir a Audi y volver."
    echo ">>> Ruleta: girar amplia; pulsar cambia a mover."
    echo ">>> Ya puedes salir de este menu."
else
    echo "NO ARRANCA:"
    cat $OUT/error.log 2>/dev/null
fi
exit 0
