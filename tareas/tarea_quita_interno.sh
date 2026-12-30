#!/bin/ksh
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# mib1-carplay - QUITA el filtro de la memoria interna y deja el arranque de Audi como estaba.
SD=${SD:-/net/mmx/fs/sda0}; APP=${APP:-/mnt/app}; OLS=${OLS:-/mnt/ols}; P=$USB/mib1/interno; L=$APP/eso/hmi/lsd; M=$APP/mib1; E=$OLS/mib1
cierra() { sync; mount -ur $APP 2>/dev/null; echo "$1"; exit 0; }
igual() { [ -f "$1" ] && [ -f "$2" ] && [ "$(cat "$1")" = "$(cat "$2")" ]; }
rm -f "${E:?}/activo"; sync                                    # desde aqui ya arranca como de fabrica, pase lo que pase
mount -uw $APP 2>/dev/null
O=""
for x in $M/lsd_audi.sh $SD/mib1_copia/lsd.sh $P/lsd_audi.sh; do
    [ -z "$O" ] && [ -s $x ] && grep '^on -p 12 /ifs/jre/bin/j9 ' $x > /dev/null && O=$x
done
[ -n "$O" ] || cierra "No encuentro la copia. El filtro queda APAGADO (arranque como de fabrica)."
if ! igual $L/lsd.sh $O; then
    cp $O $L/lsd.sh.mib1; chmod 777 $L/lsd.sh.mib1; sync
    igual $L/lsd.sh.mib1 $O || { rm -f "${L:?}/lsd.sh.mib1"; cierra "No se copio bien. El filtro queda APAGADO."; }
    mv $L/lsd.sh.mib1 $L/lsd.sh; sync
fi
grep mib1 $L/lsd.sh > /dev/null && cierra "El arranque sigue con nuestra linea, pero el filtro queda APAGADO: arranca como de fabrica."
for f in probando fallo apagado; do rm -f "${E:?}/${f:?}"; done
for f in lsd_audi.sh gancho.sh arranca.sh filtro.jar; do rm -f "${M:?}/${f:?}"; done
rmdir "${M:?}" "${E:?}" 2>/dev/null
cierra "QUITADO. Todo como lo dejo Audi."
