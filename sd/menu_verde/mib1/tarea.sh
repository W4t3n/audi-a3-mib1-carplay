#!/bin/ksh
# SPDX-License-Identifier: GPL-3.0-or-later
# mib1-carplay - tarea.sh (vive en el PENDRIVE; la lanza "EJECUTAR TAREA DEL PENDRIVE").
# Ronda 22. La primera vez instala en la SD la pantalla del iPhone para uso diario y la pone en marcha.
# Las siguientes copia los informes al pendrive (y actualiza, si el pendrive trae otra version).
# Todo lo que dice en pantalla queda tambien en resultados/ronda22/tarea.txt del pendrive, desde la primera vez.
SD=/net/mmx/fs/sda0
OUT=$SD/mib1_iphone
R=ronda22
MARCA=/dev/shmem/mib1_iphone; [ -d /dev/shmem ] || MARCA=/tmp/mib1_iphone
VIEJA=/dev/shmem/mib1_ronda; [ -d /dev/shmem ] || VIEJA=/tmp/mib1_ronda
DIARIO=$USB/mib1/resultados/$R/tarea.txt
mkdir -p $USB/mib1/resultados/$R 2>/dev/null
di() { echo "$*"; echo "$*" 2>/dev/null >> $DIARIO; }
echo "=== tarea lanzada: $(date 2>/dev/null)" 2>/dev/null >> $DIARIO
if [ -f $VIEJA ] && kill -0 $(cat $VIEJA) 2>/dev/null; then di "Hay una prueba de antes en marcha. Espera a que acabe."; exit 0; fi
en_marcha() { [ -f $MARCA ] && kill -0 $(cat $MARCA) 2>/dev/null; }
mount -uw $SD 2>/dev/null
mkdir -p $SD/mib1/bin $SD/mib1/pareja || { di "ERROR: no puedo escribir en la SD"; exit 0; }

# 1. los informes de lo que se haya usado, al pendrive
if [ -d $OUT ]; then
    c=NO
    if mkdir -p $USB/mib1/resultados/$R 2>/dev/null; then
        for f in $OUT/*.txt $OUT/*.log $OUT/*.core; do
            if [ -f "$f" ]; then cp "$f" $USB/mib1/resultados/$R/ && c=SI; fi
        done
    fi
    sync
    di "Informes en el pendrive: $c"
    cat $OUT/espejo_cuentas.txt 2>/dev/null
    ls $OUT/caida_*.txt 2>/dev/null
    echo ""
fi

# 2. instalar o actualizar
nueva=$(cat $USB/mib1/version.txt 2>/dev/null)
puesta=$(cat $SD/mib1/version.txt 2>/dev/null)
if [ "$nueva" != "$puesta" ]; then
    di "Instalando en la SD la version $nueva..."
    en_marcha && ksh $SD/mib1/iphone.sh parar
    if [ -f $SD/mib1/prueba.sh ] && [ ! -f $SD/mib1/prueba_v3.sh ]; then cp $SD/mib1/prueba.sh $SD/mib1/prueba_v3.sh; fi
    [ -f $SD/mib1/pareja/semilla ] || cp $USB/mib1/pareja/semilla $SD/mib1/pareja/semilla
    b=SI
    for f in bin/espejo iphone.sh prueba.sh; do
        if cp $USB/mib1/$f $SD/mib1/$f; then di "  $f"; else di "  $f: NO SE PUDO"; b=NO; fi
    done
    sync
    [ $b = SI ] && cp $USB/mib1/version.txt $SD/mib1/version.txt
    sync
fi
if en_marcha; then
    di "El iPhone YA ESTA EN MARCHA."
else
    ksh $SD/mib1/iphone.sh > $MARCA.txt 2>&1
    cat $MARCA.txt; cat $MARCA.txt 2>/dev/null >> $DIARIO; rm -f $MARCA.txt
    cp $OUT/espejo.txt $USB/mib1/resultados/$R/arranque.txt 2>/dev/null
fi
sync
exit 0
