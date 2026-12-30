#!/bin/ksh
# SPDX-License-Identifier: GPL-3.0-or-later
# mib1-carplay - ronda_sonda.sh: se ejecuta DESDE LA SD. CarPlay nativo por cable, de principio a fin (N1-N8):
# negocia con el iPhone, recibe el video de CarPlay unos 40 s y al acabar lo ensena en la pantalla (programa espejo).
# carplay.h264 es lo que se veia en CarPlay: privado. mib1/pareja/ se queda en la SD (lleva claves).
SD=/net/mmx/fs/sda0
OUT=$SD/mib1_sonda
LIBMMX=/mnt/app/root/lib-target:/eso/lib:/mnt/app/usr/lib:/mnt/app/armle/lib:/mnt/app/armle/lib/dll:/mnt/app/armle/usr/lib:/root/lib-target
mkdir -p $OUT || { echo "ERROR: no puedo escribir en la SD"; exit 0; }
rm -f $OUT/*.txt $OUT/*.h264

busca_pen() {
    PEN=""
    for d in /net/mmx/fs/usb0_0 /net/mmx/fs/usb1_0 /net/mmx/fs/usb0 /net/mmx/fs/usb1 /net/mmx/fs/usb0_1; do
        if [ -d $d/mib1 ]; then PEN=$d; return 0; fi
    done
    return 1
}
# ensena las lineas importantes que aun no se han visto
vistas=0
novedades() {
    grep -E "PASO|>>>|RESULTADO|FALLO" $OUT/sonda_nativa.txt > $OUT/avisos.tmp 2>/dev/null
    k=0
    while read l; do
        k=$((k+1))
        [ $k -gt $vistas ] && echo "$l"
    done < $OUT/avisos.tmp
    [ $k -gt $vistas ] && vistas=$k
}

echo ""
echo "--- CARPLAY NATIVO POR CABLE ---"
echo ">>> QUITA el pendrive ahora."
i=0
while busca_pen && [ $i -lt 60 ]; do sleep 1; i=$((i+1)); done
echo ">>> ENCHUFA el iPhone DESBLOQUEADO."
echo ">>> Si pregunta algo de CONFIAR o CarPlay, acepta."
echo ">>> Hasta 4 minutos. Aqui saldran los avisos:"
on -f mmx $SD/mib1/bin/sonda_nativa $OUT \
    $SD/mib1/certs/certificate.p7b $SD/mib1/certs/identity.pk8 \
    $SD/mib1/pareja/iphone.txt $SD/mib1/pareja/semilla 240 $SD/mib1/pareja/airplay.txt > $OUT/consola.txt 2>&1 &
P=$!
while kill -0 $P 2>/dev/null; do sleep 2; novedades; done
novedades
rm -f $OUT/avisos.tmp
sync

if [ -s $OUT/carplay.h264 ]; then
    echo ""
    echo ">>> HA LLEGADO IMAGEN DE CARPLAY."
    echo ">>> La ensenio 30 segundos: MIRA LA PANTALLA."
    sleep 3
    LD_LIBRARY_PATH=$LIBMMX:$LD_LIBRARY_PATH NVRM_ROBUST=DISABLED on -f mmx $SD/mib1/bin/espejo_cp $OUT 30 an=800 al=800 video=$OUT/carplay.h264 ruleta=no > $OUT/espejo_consola.txt 2>&1
    grep -E "RESULTADO|VIDEO" $OUT/espejo.txt 2>/dev/null
fi

echo ""
echo ">>> QUITA el iPhone y vuelve a poner el pendrive (90 s)."
i=0
while ! busca_pen && [ $i -lt 90 ]; do sleep 1; i=$((i+1)); done
if busca_pen; then
    mount -uw $PEN 2>/dev/null
    mkdir -p $PEN/mib1/resultados/sonda && rm -f $PEN/mib1/resultados/sonda/*
    cp $OUT/*.txt $PEN/mib1/resultados/sonda/ && echo "Informe copiado al pendrive."
    [ -s $OUT/carplay.h264 ] && cp $OUT/carplay.h264 $PEN/mib1/resultados/sonda/
    sync
    mount -ur $PEN 2>/dev/null
else
    echo "Sin pendrive: el informe queda en la SD, carpeta mib1_sonda/"
fi
mount -ur $SD 2>/dev/null
echo "FIN."
exit 0
