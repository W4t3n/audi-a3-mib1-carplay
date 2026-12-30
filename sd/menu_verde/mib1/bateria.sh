#!/bin/ksh
# SPDX-License-Identifier: GPL-3.0-or-later
# mib1-carplay - bateria.sh: todas las pruebas de las etapas 1-3 seguidas, sin
# que nadie tenga que tocar nada (salvo enchufar un movil/raton al principio).
# Orden: de lo mas seguro a lo mas arriesgado. Si la MMI se reinicia o se cuelga a
# mitad, al volver a lanzarla SALTA el paso que fallo y sigue con los demas.
# Solo escribe en la SD (mib1_bateria/) y, al final, copia al pendrive. No toca la
# memoria interna.
trap '' 2
export PATH=/proc/boot:/sbin:/bin:/usr/bin:/usr/sbin:/net/mmx/bin:/net/mmx/usr/bin:/net/mmx/usr/sbin:/net/mmx/sbin
unset LD_PRELOAD

SD=/net/mmx/fs/sda0
OUT=$SD/mib1_bateria
BIN=$SD/mib1/bin
MED=$SD/mib1/media
EST=$OUT/estado

mount -uw $SD 2>/dev/null
mkdir -p $OUT || { echo "ERROR: no puedo escribir en la SD"; exit 0; }

# ¿vuelta nueva o continuacion tras un cuelgue?
if [ -f $EST/COMPLETA ]; then rm -rf $EST; fi
mkdir -p $EST
echo "mib1-carplay: BATERIA DE PRUEBAS (~8 min)"
if ls $EST/*.ini >/dev/null 2>&1; then echo "(continuo una bateria anterior interrumpida)"; fi
echo ""
echo "TOMA AMI: empieza SIN pendrive. Si lo tienes puesto, QUITALO."
echo "Ten a mano el RATON y, si quieres, el MOVIL con su cable."
echo "Empiezo en 20 s..."
sleep 20
echo ""

RES=""
# paso <id> <titulo> <limite_s> <archivo_salida_del_programa|-> <comando...>
paso() {
    id=$1; tit=$2; lim=$3; fo=$4; shift 4
    if [ -f $EST/$id.fin ]; then echo "$id $tit: ya hecho"; return; fi
    if [ -f $EST/$id.ini ]; then
        echo "$id $tit: SALTADO (la vez anterior se colgo)"
        RES="$RES\n$id $tit: SALTADO (colgo/reinicio antes)"
        echo "colgo o reinicio la MMI en la vez anterior" > $OUT/$id.log
        touch $EST/$id.fin; return
    fi
    touch $EST/$id.ini
    sync
    echo "$id $tit ..."
    ( "$@" ) > $OUT/$id.log 2>&1 &
    p=$!
    i=0
    while kill -0 $p 2>/dev/null; do
        if [ $i -ge $lim ]; then
            kill -9 $p 2>/dev/null
            echo "COLGADO: cortado a los $lim s" >> $OUT/$id.log
            echo "    COLGADO (cortado)"
            break
        fi
        sleep 1; i=$((i+1))
    done
    [ "$fo" != "-" ] && [ -f "$OUT/$fo" ] && mv $OUT/$fo $OUT/$id.txt
    touch $EST/$id.fin
    sync
    echo "    ok ($i s)"
}

# 0. informacion del sistema (solo lectura)
paso 00_info "informacion del sistema" 20 - on -f mmx pidin info
paso 00_dev "dispositivos /dev nvidia" 20 - ksh -c "ls -l /net/mmx/dev | grep -i -E 'nv|usb|snd|audio|input|screen|kanzi'; ls /net/mmx/dev/io-usb"

# 1. USB con dispositivos que NO son pendrive (el pendrive no puede estar puesto)
echo ""
echo ">>> AHORA: ENCHUFA EL RATON (o teclado) en la toma. 60 s"
paso 01_usb_raton "USB: abrir dispositivo (raton)" 90 usb_abre.txt on -f mmx $BIN/usb_abre $OUT 60
echo ""
echo ">>> AHORA: QUITA el raton y enchufa el MOVIL (desbloqueado). 60 s"
echo "    (si no tienes movil, deja el raton)"
paso 01b_usb_movil "USB: abrir dispositivo (movil)" 90 usb_abre.txt on -f mmx $BIN/usb_abre $OUT 60
echo ""
echo ">>> Ya puedes QUITAR todo de la toma. Ahora video y pantalla."

# 2. video (OpenMAX)
paso 04_omx_lista "OMX: lista de componentes" 40 omx_prueba.txt on -f mmx $BIN/omx_prueba $OUT 30 lista
paso 05_omx_sonda "OMX: abrir decodificador H.264" 40 omx_prueba.txt on -f mmx $BIN/omx_prueba $OUT 30 sonda
paso 06_omx_base "OMX: decodificar H.264 baseline" 60 omx_prueba.txt on -f mmx $BIN/omx_prueba $OUT 40 decodifica $MED/prueba_base_800x480.h264 $OUT/06_frame0.yuv
paso 07_omx_high "OMX: decodificar H.264 high" 60 omx_prueba.txt on -f mmx $BIN/omx_prueba $OUT 40 decodifica $MED/prueba_high_800x480.h264 $OUT/07_frame0.yuv

# 3. pantalla (solo lectura)
paso 08_egl "PANTALLA: EGL (consulta)" 30 gfx_sondeo_egl.txt on -f mmx $BIN/gfx_sondeo $OUT 20 egl
paso 09_wfd "PANTALLA: WFD (consulta)" 30 gfx_sondeo_wfd.txt on -f mmx $BIN/gfx_sondeo $OUT 20 wfd

# 4. USB con el pendrive (ahora si)
echo ""
echo ">>> AHORA: PON EL PENDRIVE en la toma. 40 s"
sleep 40
paso 02_usb_todo "USB: abrir tambien el pendrive" 50 usb_abre.txt on -f mmx $BIN/usb_abre $OUT 15 todo
paso 03_usb_bulk "USB: transferencia bulk (INQUIRY)" 50 usb_abre.txt on -f mmx $BIN/usb_abre $OUT 15 bulk

touch $EST/COMPLETA

# copia al pendrive (si hay)
USB=""
for d in /net/mmx/fs/usb0_0 /net/mmx/fs/usb1_0 /net/mmx/fs/usb0 /net/mmx/fs/usb1 /net/mmx/fs/usb0_1; do
    if [ -d "$d" ]; then USB=$d; break; fi
done
if [ -n "$USB" ]; then
    mount -uw $USB 2>/dev/null
    if mkdir -p $USB/mib1/resultados/bateria 2>/dev/null; then
        cp $OUT/* $USB/mib1/resultados/bateria/ 2>/dev/null
        sync
        echo "copiado tambien al pendrive: mib1/resultados/bateria"
    fi
    mount -ur $USB 2>/dev/null
fi

echo ""
echo "--- RESUMEN (detalle en la SD: mib1_bateria) ---"
for f in $OUT/01_usb_raton.txt $OUT/01b_usb_movil.txt $OUT/02_usb_todo.txt $OUT/03_usb_bulk.txt; do
    [ -f $f ] && grep -E "ENTRA|SALE|attach|BULK:|CORRIENTE|clase" $f | head -8
done
for f in $OUT/05_omx_sonda.txt $OUT/06_omx_base.txt $OUT/07_omx_high.txt; do
    [ -f $f ] && grep -E "GetHandle|ALCANZADO|RESULTADO|FALLO|PRIMER" $f | head -6
done
for f in $OUT/08_egl.txt $OUT/09_wfd.txt; do
    [ -f $f ] && grep -E "Initialize|dispositivos|puertos|pipelines|fabricante" $f | head -5
done
mount -ur $SD 2>/dev/null
echo ""
echo "FIN. Haz foto de esta pantalla (sube con la ruleta) y ve pasando."
trap 2
exit 0
