#!/bin/ksh
# SPDX-License-Identifier: GPL-3.0-or-later
# mib1-carplay - prueba.sh v3: lanza el programa propio que diga prueba.cfg.
# Busca prueba.cfg primero en el pendrive (<pendrive>/mib1/prueba.cfg) y luego en la SD.
# Los programas se buscan igual: <pendrive>/mib1/bin/ y <SD>/mib1/bin/.
# prueba.cfg define:  PROG=nombre  SEG=segundos  ARGS="argumentos extra"
# Los resultados se guardan en la SD (mib1_prueba/) y, si hay pendrive,
# tambien en <pendrive>/mib1/resultados/. No toca la memoria interna.
trap '' 2
export PATH=/proc/boot:/sbin:/bin:/usr/bin:/usr/sbin:/net/mmx/bin:/net/mmx/usr/bin:/net/mmx/usr/sbin:/net/mmx/sbin
unset LD_PRELOAD

SD=/net/mmx/fs/sda0
OUT=$SD/mib1_prueba
PROG=usb_lista
SEG=60
ARGS=""

# pendrive de la MMI (si hay)
USB=""
for d in /net/mmx/fs/usb0_0 /net/mmx/fs/usb1_0 /net/mmx/fs/usb0 /net/mmx/fs/usb1 /net/mmx/fs/usb0_1; do
    if [ -d "$d/mib1" ]; then USB=$d; break; fi
done

CFG=""
if [ -n "$USB" ] && [ -f "$USB/mib1/prueba.cfg" ]; then CFG=$USB/mib1/prueba.cfg
elif [ -f "$SD/mib1/prueba.cfg" ]; then CFG=$SD/mib1/prueba.cfg; fi
[ -n "$CFG" ] && . $CFG

BIN=""
if [ -n "$USB" ] && [ -f "$USB/mib1/bin/$PROG" ]; then BIN=$USB/mib1/bin/$PROG
elif [ -f "$SD/mib1/bin/$PROG" ]; then BIN=$SD/mib1/bin/$PROG; fi

echo "mib1-carplay: prueba '$PROG' ($SEG s) $ARGS"
echo "config: ${CFG:-(por defecto)}   pendrive: ${USB:-(no)}"
if [ -z "$BIN" ]; then
    echo "ERROR: no encuentro el programa $PROG (mib1/bin/)"
    echo "FIN"
    exit 0
fi
mount -uw $SD 2>/dev/null
mkdir -p $OUT || { echo "ERROR: no puedo escribir en la SD"; exit 0; }
rm -f $OUT/$PROG.txt $OUT/salida_$PROG.txt 2>/dev/null

LIMITE=$((SEG+30))
on -f mmx $BIN $OUT $SEG $ARGS > $OUT/salida_$PROG.txt 2>&1 &
p=$!
i=0
while kill -0 $p 2>/dev/null; do
    if [ $i -ge $LIMITE ]; then
        kill -9 $p 2>/dev/null
        echo "COLGADO: cortado a los $LIMITE s" | tee -a $OUT/salida_$PROG.txt
        break
    fi
    sleep 1; i=$((i+1))
done
sync

# copia de los resultados al pendrive (si se puede)
if [ -n "$USB" ]; then
    mount -uw $USB 2>/dev/null
    mkdir -p $USB/mib1/resultados 2>/dev/null && \
        cp $OUT/$PROG.txt $OUT/salida_$PROG.txt $USB/mib1/resultados/ 2>/dev/null
    sync
    mount -ur $USB 2>/dev/null
fi

echo ""
echo "--- Resultado ---"
if [ -s $OUT/$PROG.txt ]; then
    grep -v "vigilando" $OUT/$PROG.txt
else
    echo "NO ARRANCO. Mensajes:"
    tail -12 $OUT/salida_$PROG.txt 2>/dev/null
fi
mount -ur $SD 2>/dev/null
echo ""
echo "FIN. Haz una foto de esta pantalla (sube con la ruleta)."
trap 2
exit 0
