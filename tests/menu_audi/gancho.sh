#!/bin/sh
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# Ensayo en el PC de sd/interno/gancho.sh: simula encendidos buenos y malos. Uso: gancho.sh [shell]
R=$(cd "$(dirname "$0")/../.." && pwd); SH=${1:-sh}; T=$(mktemp -d); M=$T/mib1; E=$T/ols; mal=0
export MIB1_DIR=$M MIB1_EST=$E MIB1_SD=$T/sd MIB1_ESPERA=0
ok() { if eval "$2"; then echo "ok   $1"; else echo "MAL  $1"; mal=1; fi; }
# un encendido: carga el gancho como lsd.sh (con punto) y deja en $T/cp el classpath con el que saldria el menu
enciende() { rm -f "${T:?}/cp"; RUN_MODE=${1:-normal} BOOTCLASSPATH=audi.jar $SH -c ". $R/sd/interno/gancho.sh; echo \"\$BOOTCLASSPATH\" > $T/cp"; }
arranca_bien() { rm -f "${E:?}/probando" "${E:?}/fallo"; }      # lo que hace la clase Java cuando el menu funciona
con() { [ "$(cat $T/cp)" = "$M/filtro.jar:audi.jar" ]; }; sin() { [ "$(cat $T/cp)" = audi.jar ]; }
instala() { mkdir -p $M $E; for f in probando fallo apagado; do rm -f "${E:?}/${f:?}"; done; : > $E/activo; : > $M/filtro.jar; }
enciende; ok "sin instalar: de fabrica" sin
instala; enciende; ok "instalado: carga el filtro" con; ok "deja la marca" "[ -f $E/probando ]"
arranca_bien; enciende; ok "tras un arranque bueno, sigue cargando" con
arranca_bien; for i in 1 2 3 4 5; do enciende; con || mal=1; arranca_bien; done; ok "cinco encendidos buenos" "[ $mal = 0 ]"
enciende; enciende; ok "si el menu no arranco, el siguiente es de fabrica" sin
enciende; ok "luego da otra oportunidad" con
arranca_bien; enciende; ok "si va bien, se olvida el fallo" con; arranca_bien
instala; enciende; enciende; enciende; enciende; ok "segundo fallo: de fabrica" sin; ok "...y apagado del todo" "[ ! -f $E/activo ]"
enciende; ok "ya no vuelve a cargarse" sin
instala; enciende swdl; ok "en modo actualizacion no se carga" sin; ok "ni deja marca" "[ ! -f $E/probando ]"
instala; mv $E $T/otra; enciende; ok "si no se puede dejar la marca, de fabrica" sin; mv $T/otra $E
instala; rm "${M:?}/filtro.jar"; enciende; ok "si falta el filtro, de fabrica" sin
instala; mkdir -p $T/sd/mib1; echo "echo si > $T/lanzado" > $T/sd/mib1/carplay.sh; cp $R/sd/interno/arranca.sh $M/; command -v ksh > /dev/null || { echo 'hace falta ksh'; exit 1; }
enciende; sleep 1; ok "CarPlay no arranca hasta que el menu confirma" "[ ! -f $T/lanzado ]"
arranca_bien; sleep 3; ok "arranca CarPlay solo desde la SD cuando el menu confirma" "[ -f $T/lanzado ] && grep -q 'menu listo' $T/sd/mib1_carplay/arranque_solo.txt"
rm -f "${E:?}/activo"; t0=$(date +%s); instala; x=$(RUN_MODE=normal BOOTCLASSPATH=a $SH -c ". $R/sd/interno/gancho.sh; echo sigue"); t1=$(date +%s)
ok "el arranque del menu no espera a CarPlay" "[ $x = sigue ] && [ $((t1-t0)) -lt 2 ]"; arranca_bien; sleep 3
mv $T/lanzado $T/lanzado1; mv $T/sd $T/fuera; instala; enciende; arranca_bien; sleep 3; ok "sin SD no hace nada" "[ ! -f $T/lanzado ] && [ ! -d $T/sd ]"
[ $mal = 0 ] && echo "TODO OK" || echo "HAY FALLOS"; exit $mal
