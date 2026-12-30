#!/bin/ksh
# SPDX-License-Identifier: GPL-3.0-or-later
# mib1-carplay - carplay.sh: CARPLAY POR CABLE PARA USARLO A DIARIO (programa carplay_vivo).
# Vive en la SD y no necesita el pendrive. Se queda en marcha hasta que se apaga la MMI: al enchufar el iPhone sale
# CarPlay y al quitarlo vuelve Audi. Se lanza con "PRUEBA: programa propio" del menu verde o con la tarea del pendrive.
#   carplay.sh          lo pone en marcha          carplay.sh parar    lo para
# Imagen por el cable; el sonido, por el Bluetooth del coche. Escribe solo en la SD y una marca en memoria.
trap '' 1 2
export PATH=/proc/boot:/sbin:/bin:/usr/bin:/usr/sbin:/net/mmx/bin:/net/mmx/usr/bin:/net/mmx/usr/sbin:/net/mmx/sbin
unset LD_PRELOAD
SD=/net/mmx/fs/sda0
OUT=$SD/mib1_carplay
PAR=$SD/mib1/pareja
CER=$SD/mib1/certs
MARCA=/dev/shmem/mib1_carplay; [ -d /dev/shmem ] || MARCA=/tmp/mib1_carplay      # en memoria: se borra al reiniciar
LIBMMX=/mnt/app/root/lib-target:/eso/lib:/mnt/app/usr/lib:/mnt/app/armle/lib:/mnt/app/armle/lib/dll:/mnt/app/armle/usr/lib:/root/lib-target
en_marcha() { [ -f $MARCA ] && kill -0 $(cat $MARCA) 2>/dev/null; }

if [ "$1" = parar ]; then
    if en_marcha; then
        kill -9 $(cat $MARCA) 2>/dev/null
        on -f mmx slay -f carplay_vivo >/dev/null 2>&1
        sleep 7
        echo "Parado."
    else echo "No estaba en marcha."; fi
    rm -f $MARCA
    exit 0
fi
# al pulsar la ruleta, el menu verde de debajo puede volver a lanzar esto: solo vale el primero
if en_marcha; then echo "mib1-carplay: CARPLAY YA ESTA EN MARCHA. No salgas de esta pantalla."; exit 0; fi

mount -uw $SD 2>/dev/null
mkdir -p $OUT $PAR || { echo "ERROR: no puedo escribir en la SD"; exit 0; }
[ -f $SD/mib1/bin/carplay_vivo ] || { echo "ERROR: falta mib1/bin/carplay_vivo en la SD"; exit 0; }
rm -f $OUT/fallo_* $OUT/error.log
[ -f $OUT/espejo.txt ] && mv $OUT/espejo.txt $OUT/anterior.txt

# el programa acaba al desenchufar el iPhone y aqui se vuelve a lanzar para la siguiente vez
vigila() {
    n=0
    while :; do
        r=60; [ -f $OUT/lento ] && r=30
        LD_LIBRARY_PATH=$LIBMMX:$LD_LIBRARY_PATH NVRM_ROBUST=DISABLED on -f mmx $SD/mib1/bin/carplay_vivo $OUT 0 an=800 al=800 graba=no aparca=1 sonido=no ritmo=$r \
            pareja=$PAR/iphone.txt semilla=$PAR/semilla airplay=$PAR/airplay.txt cert=$CER/certificate.p7b clave=$CER/identity.pk8 > /dev/null 2> $OUT/error.log
        if grep desenchufado $OUT/espejo.txt > /dev/null 2>&1; then n=0; cp $OUT/espejo.txt $OUT/ultima.txt
        else n=$((n+1)); [ $n -gt 8 ] && n=8; cp $OUT/espejo.txt $OUT/fallo_$n.txt 2>/dev/null; sleep $((n*2)); fi
        sleep 1
    done
}
# al volver a poner el pendrive, los informes se copian solos (sin entrar en ningun menu)
informes() {
    puesto=1; yo=$1
    while [ "$(cat $MARCA 2>/dev/null)" = "$yo" ]; do
        PEN=""
        for d in /net/mmx/fs/usb0_0 /net/mmx/fs/usb1_0; do [ -d $d/mib1/resultados ] && PEN=$d; done
        if [ -z "$PEN" ]; then puesto=0
        elif [ $puesto = 0 ]; then
            puesto=1
            mount -uw $PEN 2>/dev/null
            mkdir -p $PEN/mib1/resultados/carplay
            cp $OUT/*.txt $OUT/error.log $OUT/lento $PEN/mib1/resultados/carplay/ 2>/dev/null
            sync
            mount -ur $PEN 2>/dev/null
        fi
        sleep 3
    done
}
# con "exec" dentro del parentesis: si se redirige la funcion, ksh se guarda una copia de la consola del menu verde, y
# mientras CarPlay siga en marcha el menu no puede lanzar nada mas (pantalla en blanco, 29-12)
( exec < /dev/null > /dev/null 2>&1; vigila ) &
echo $! > $MARCA
( exec < /dev/null > /dev/null 2>&1; informes $(cat $MARCA) ) &
i=0
while [ ! -s $OUT/espejo.txt ] && [ $i -lt 15 ]; do sleep 1; i=$((i+1)); done
if en_marcha && [ -s $OUT/espejo.txt ]; then
    # Con esta consola abierta, el menu verde se queda la ruleta y el menu de Audi no se mueve: aqui girar solo baja o
    # sube el cursor y pulsar un texto no hace nada. Arriba del todo hay un "..." que si se pulsa sale: las lineas de
    # relleno dejan el cursor lejos de el. BACK si sale de la consola: con CarPlay, mejor la flecha de su pantalla.
    i=0; while [ $i -lt 45 ]; do echo " ."; i=$((i+1)); done
    echo "mib1-carplay: CARPLAY EN MARCHA"
    echo ">>> Quita el pendrive (si esta)."
    echo ">>> NO SALGAS DE ESTA PANTALLA: asi la ruleta"
    echo ">>> no mueve el menu de Audi."
    echo ">>> Enchufa el iPhone desbloqueado."
    echo ">>> NO uses BACK: usa la flecha de CarPlay."
else
    echo "NO ARRANCA:"; cat $OUT/error.log 2>/dev/null
fi
exit 0
