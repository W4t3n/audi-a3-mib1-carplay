#!/bin/ksh
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# mib1-carplay - ENSAYO del filtro en el coche. NO ESCRIBE en la memoria interna: solo la lee; trabaja en la SD.
# Comprueba con el shell de la MMI que lo que se instalaria es correcto y busca otras vias de recuperacion.
SD=${SD:-/net/mmx/fs/sda0}; APP=${APP:-/mnt/app}; ETC=${ETC:-/etc}; SHM=${SHM:-/bin/sh}
P=$USB/mib1/interno; T=$SD/mib1_ensayo; M=$T/mib1; E=$T/ols; RES=$USB/mib1/resultados/ensayo
mount -uw $SD 2>/dev/null; mount -uw $USB 2>/dev/null
mkdir -p $M $E $RES || { echo "ERROR: no puedo escribir en la SD"; exit 0; }
INF=$RES/ensayo.txt; : > $INF; mal=0
di() { echo "$1"; echo "$1" >> $INF; }
ok() { if [ "$2" = 0 ]; then di "SI  $1"; else di "NO  $1"; mal=$((mal+1)); fi; }
igual() { [ -f "$1" ] && [ -f "$2" ] && [ "$(cat "$1")" = "$(cat "$2")" ]; }
for f in lsd_audi.sh lsd_nuevo.sh gancho.sh arranca.sh filtro.jar; do cp $P/$f $T/$f || { di "FALTA $f"; exit 0; }; done

igual $APP/eso/hmi/lsd/lsd.sh $T/lsd_audi.sh; ok "el arranque del coche es el de siempre" $?
for f in lsd_nuevo.sh gancho.sh arranca.sh; do $SHM -n $T/$f 2>> $INF; ok "$f: escrito correctamente" $?; done

# encendidos simulados, en la SD
export MIB1_DIR=$M MIB1_EST=$E
vacia() { for f in activo probando fallo apagado; do rm -f "${E:?}/${f:?}"; done; for f in filtro.jar gancho.sh; do rm -f "${M:?}/${f:?}"; done; }
enciende() { CP=$(RUN_MODE=${1:-normal} BOOTCLASSPATH=audi.jar $SHM -c ". $T/gancho.sh; echo \"\$BOOTCLASSPATH\"" 2>> $INF); }
instala() { vacia; cp $T/filtro.jar $M/filtro.jar; : > $E/activo; }
vacia; enciende; [ "$CP" = audi.jar ]; ok "sin instalar: arranque de fabrica" $?
instala; enciende; [ "$CP" = "$M/filtro.jar:audi.jar" ]; ok "instalado: carga el filtro" $?
enciende; [ "$CP" = audi.jar ]; ok "si el menu no arranca, el siguiente es de fabrica" $?
enciende; enciende; [ "$CP" = audi.jar ] && [ ! -f $E/activo ]; ok "al segundo fallo se apaga solo" $?
instala; enciende swdl; [ "$CP" = audi.jar ]; ok "en modo actualizacion no se mete" $?

# el arranque de verdad, pero enseñando el resultado en vez de lanzar el menu
hazlo() { sed 's|^on -p 12 /ifs/jre/bin/j9 .*|echo "CP=$BOOTCLASSPATH"|; s|/mnt/app/mib1/|'$M'/|g' $T/$1 > $T/prueba.sh; RUN_MODE=normal BOOTCLASSPATH= $SHM -c ". $T/prueba.sh" 2>> $INF | grep '^CP='; }
vacia; A=$(hazlo lsd_audi.sh); B=$(hazlo lsd_nuevo.sh); [ -n "$A" ] && [ "$A" = "$B" ]; ok "arranque nuevo sin instalar = al de Audi" $?
instala; cp $T/gancho.sh $M/gancho.sh; B=$(hazlo lsd_nuevo.sh); [ "$B" = "CP=$M/filtro.jar:${A#CP=}" ]; ok "arranque nuevo instalado: solo anade el filtro" $?

# solo lectura: otras formas de entrar si el menu no arrancara, y sitio libre
mkdir -p $RES/leido
cp $ETC/inetd.conf $ETC/pf.conf $ETC/fstab $RES/leido/ 2>/dev/null
{ df -k $APP; mount | grep "$APP "; ls -ld $APP $APP/eso/hmi/lsd; ls -l $APP/eso/hmi/lsd/lsd.sh; for c in cmp diff cksum sync mv sed telnetd sshd ftpd; do echo "$c: $(whence $c)"; done; } >> $INF 2>&1
if [ $mal = 0 ]; then di "ENSAYO: TODO BIEN"; else di "ENSAYO: $mal FALLOS. No instalar."; fi
vacia
sync; mount -ur $USB 2>/dev/null
echo ""; echo "No se ha cambiado nada en la memoria interna."
exit 0
