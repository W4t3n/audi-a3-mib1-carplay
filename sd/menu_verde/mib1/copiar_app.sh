#!/bin/ksh
# SPDX-License-Identifier: GPL-3.0-or-later
# mib1-carplay - copiar_app.sh  (v3: cp -cr, igual que "backupplus -appf" de M.I.B.)
# Copia a la SD, SOLO LEYENDO, el software del procesador MMX que no entra en el
# backup de M.I.B.:
#   - /mnt/app   (programas y librerias: video, pantalla, USB, HMI)  ~400 MB
#   - /proc/boot (sistema de arranque ya descomprimido)
#   - /lib /usr/lib /bin /sbin del MMX
# No modifica nada de la MMI. Resultado en <SD>/mib1_app/
# Se lanza desde el menu verde: m.i.b -> mib1_carplay.

trap '' 2
export PATH=/proc/boot:/sbin:/bin:/usr/bin:/usr/sbin:/net/mmx/bin:/net/mmx/usr/bin:/net/mmx/usr/sbin:/net/mmx/sbin:/net/mmx/mnt/app/armle/bin:/net/mmx/mnt/app/armle/sbin:/net/mmx/mnt/app/armle/usr/bin:/net/mmx/mnt/app/armle/usr/sbin
export LD_LIBRARY_PATH=/net/mmx/mnt/app/root/lib-target:/net/mmx/mnt/eso/lib:/net/mmx/eso/lib:/net/mmx/mnt/app/usr/lib:/net/mmx/mnt/app/armle/lib:/net/mmx/mnt/app/armle/lib/dll:/net/mmx/mnt/app/armle/usr/lib
unset LD_PRELOAD

SD=/net/mmx/fs/sda0
OUT=$SD/mib1_app
LOG=$OUT/log.txt

echo "mib1-carplay: copia de SOLO LECTURA del sistema MMX (v3)"
echo "NO pulses BACK ni saques la SD hasta ver FIN."
echo ""
# La MMI monta la SD en solo lectura: la pasamos a escritura (solo la SD).
mount -uw $SD 2>/dev/null
mkdir -p $OUT/app $OUT/proc_boot $OUT/raiz/lib $OUT/raiz/usr_lib $OUT/raiz/bin $OUT/raiz/sbin \
    || { echo "ERROR: no puedo escribir en la SD"; exit 0; }
echo "mib1 copiar_app v3 $(date 2>/dev/null)" > $LOG
df -k $SD >> $LOG 2>&1

paso() {  # paso <texto> <origen> <destino>
    echo "$1 ..."
    echo "### $1: $2 -> $3" >> $LOG
    on -f mmx cp -cr $2 $3 >> $LOG 2>&1
    c=$?
    echo "codigo $c" >> $LOG
    echo "    hecho (codigo $c)"
}

echo "1/5 Listado de /mnt/app ..."
ls -lR /net/mmx/mnt/app > $OUT/lista_mnt_app.txt 2>&1
echo "    hecho"

paso "2/5 Copiando /mnt/app (~400 MB, 5-15 min, sin mensajes)" "/net/mmx/mnt/app/*" "$OUT/app/"
paso "3/5 Copiando /proc/boot" "/net/mmx/proc/boot/*" "$OUT/proc_boot/"
paso "4/5 Copiando /lib y /usr/lib" "/net/mmx/lib/*" "$OUT/raiz/lib/"
on -f mmx cp -cr /net/mmx/usr/lib/* $OUT/raiz/usr_lib/ >> $LOG 2>&1
paso "5/5 Copiando /bin y /sbin" "/net/mmx/bin/*" "$OUT/raiz/bin/"
on -f mmx cp -cr /net/mmx/sbin/* $OUT/raiz/sbin/ >> $LOG 2>&1

du -sk $OUT/* > $OUT/99_resultado.txt 2>&1
sync
mount -ur $SD 2>/dev/null
echo ""
echo "FIN. Ya puedes volver atras (BACK)."
trap 2
exit 0
