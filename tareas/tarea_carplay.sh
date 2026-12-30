#!/bin/ksh
# SPDX-License-Identifier: GPL-3.0-or-later
# mib1-carplay - tarea_carplay.sh (vive en el PENDRIVE como mib1/tarea.sh; la lanza "EJECUTAR TAREA DEL PENDRIVE").
# 1) copia al pendrive los informes; 2) instala en la SD el CarPlay de uso diario; 3) lo pone en marcha.
# Solo LEE de la memoria interna (como arranca la MMI, para estudiarlo en casa: ficheros de Audi, privados).
SD=/net/mmx/fs/sda0
RES=$USB/mib1/resultados
mount -uw $SD 2>/dev/null
mkdir -p $SD/mib1/bin $SD/mib1/certs $SD/mib1/pareja || { echo "ERROR: no puedo escribir en la SD"; exit 0; }
mount -uw $USB 2>/dev/null
echo "1. Informes al pendrive..."
mkdir -p $RES/vivo $RES/carplay $RES/arranque
cp $SD/mib1_vivo/*.txt $SD/mib1_vivo/*.log $RES/vivo/ 2>/dev/null
cp $SD/mib1_carplay/*.txt $SD/mib1_carplay/error.log $SD/mib1_carplay/lento $RES/carplay/ 2>/dev/null
cp /net/mmx/etc/mcd.conf /net/mmx/etc/mcd.mnt $RES/arranque/ 2>/dev/null
for d in sbin bin usr/bin usr/sbin proc/boot eso/bin/apps mnt/app/armle/bin mnt/app/armle/sbin mnt/app/armle/usr/bin mnt/app/armle/usr/sbin; do
    [ -f /net/mmx/$d/autorunner ] && cp /net/mmx/$d/autorunner $RES/arranque/ && echo "$d" > $RES/arranque/donde.txt
done
ls -l /net/mmx/mnt/app/eso/hmi/lsd > $RES/arranque/lsd_ls.txt 2>&1
mount > $RES/arranque/mount.txt 2>&1
# el menu de Audi (solo lectura), para preparar y probar en el PC el filtro de la ruleta. Una sola vez; es privado
MENU=$RES/menu_audi
if [ ! -f $MENU/completo.txt ]; then
    echo "   Copiando el menu de Audi (1-3 min, solo la primera vez)..."
    mkdir -p $MENU/jars
    if cp /net/mmx/ifs/lsd.jxe $MENU/lsd.jxe && cp /net/mmx/mnt/app/eso/hmi/lsd/jars/* $MENU/jars/ && cp /net/mmx/mnt/app/eso/hmi/lsd/lsd.sh $MENU/lsd.sh; then
        cksum /net/mmx/ifs/lsd.jxe $MENU/lsd.jxe > $MENU/completo.txt 2>&1
        ls -lR /net/mmx/mnt/app/eso/hmi/lsd >> $MENU/completo.txt 2>&1
        df -k >> $MENU/completo.txt 2>&1
        cp /net/mmx/etc/boot/startup.sh $MENU/ 2>/dev/null
        ls -l /net/mmx/etc /net/mmx/etc/boot /net/mmx/etc/eso/production /net/mmx/mnt /net/mmx/mnt/app /net/mmx/mnt/ota /net/mmx/dev > $MENU/carpetas.txt 2>&1
        pidin -n mmx ar > $MENU/procesos.txt 2>&1
    else echo "   AVISO: no se ha copiado entero"; fi
fi
sync

echo "2. Instalando en la SD..."
[ -f $SD/mib1/carplay.sh ] && ksh $SD/mib1/carplay.sh parar
[ -f $SD/mib1/iphone.sh ] && ksh $SD/mib1/iphone.sh parar
cp $USB/mib1/bin/carplay_vivo $SD/mib1/bin/carplay_vivo || { echo "ERROR: falta mib1/bin/carplay_vivo"; exit 0; }
chmod 755 $SD/mib1/bin/carplay_vivo 2>/dev/null
for f in certificate.p7b identity.pk8; do cp $USB/mib1/certs/$f $SD/mib1/certs/$f || { echo "ERROR: falta mib1/certs/$f"; exit 0; }; done
[ -f $SD/mib1/pareja/semilla ] || cp $USB/mib1/pareja/semilla $SD/mib1/pareja/semilla 2>/dev/null
cp $USB/mib1/carplay.sh $SD/mib1/carplay.sh || { echo "ERROR: falta mib1/carplay.sh"; exit 0; }
# "PRUEBA: programa propio" pasa a lanzar CarPlay; lo de antes (la copia de pantalla) queda en prueba_espejo.sh
[ -f $SD/mib1/prueba.sh ] && [ ! -f $SD/mib1/prueba_espejo.sh ] && cp $SD/mib1/prueba.sh $SD/mib1/prueba_espejo.sh
echo 'exec ksh /net/mmx/fs/sda0/mib1/carplay.sh' > $SD/mib1/prueba.sh
sync
mount -ur $USB 2>/dev/null
echo "3. Arrancando..."
exec ksh $SD/mib1/carplay.sh
