#!/bin/ksh
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# mib1-carplay - INSTALA el filtro en la MEMORIA INTERNA. Solo con permiso expreso del dueño y con el ensayo bien.
# Cambia un fichero de Audi (lsd.sh, una linea mas) y anade /mnt/app/mib1 (piezas) y /mnt/ols/mib1 (marcas). /mnt/app esta en
# solo lectura: se abre para escribir y se vuelve a cerrar al acabar. Lo deshace tarea_quita_interno.sh.
SD=${SD:-/net/mmx/fs/sda0}; APP=${APP:-/mnt/app}; OLS=${OLS:-/mnt/ols}; SHM=${SHM:-/bin/sh}
P=$USB/mib1/interno; L=$APP/eso/hmi/lsd; M=$APP/mib1; E=$OLS/mib1; C=$SD/mib1_copia; RES=$USB/mib1/resultados/instala
mount -uw $SD 2>/dev/null; mount -uw $USB 2>/dev/null; mkdir -p $C $RES
INF=$RES/instala.txt; : > $INF
di() { echo "$1"; echo "$1" >> $INF; }
fin() { di "$1"; sync; mount -ur $APP 2>/dev/null; mount -ur $USB 2>/dev/null; exit 0; }
igual() { [ -f "$1" ] && [ -f "$2" ] && [ "$(cat "$1")" = "$(cat "$2")" ]; }
tam() { set -- $(ls -l "$1" 2>/dev/null); echo $5; }
# solo ficheros nuestros, por su nombre
marcas() { for f in activo probando fallo apagado prueba; do rm -f "${E:?}/${f:?}"; done; }
limpia() { marcas; for f in lsd_audi.sh gancho.sh arranca.sh filtro.jar; do rm -f "${M:?}/${f:?}"; done; rmdir "${M:?}" "${E:?}" 2>/dev/null; sync; }
for f in lsd_audi.sh lsd_nuevo.sh gancho.sh arranca.sh filtro.jar quita.sh; do [ -s $P/$f ] || fin "NO INSTALADO: falta $f en el pendrive"; done
for f in lsd_nuevo.sh gancho.sh arranca.sh; do $SHM -n $P/$f || fin "NO INSTALADO: $f no esta bien"; done
if igual $L/lsd.sh $P/lsd_nuevo.sh; then ya=1; elif igual $L/lsd.sh $P/lsd_audi.sh; then ya=0; else fin "NO INSTALADO: el arranque del coche no es el esperado"; fi

# antes de nada, el CarPlay de la SD tiene que ser el que suelta la consola: con el antiguo, el menu verde se quedaria sin
# poder lanzar nada (tampoco el desinstalador) mientras CarPlay este en marcha
grep 'exec < /dev/null' $USB/mib1/carplay.sh > /dev/null || fin "NO INSTALADO: el carplay.sh del pendrive es antiguo"
[ -s $SD/mib1/bin/carplay_vivo ] || fin "NO INSTALADO: falta CarPlay en la SD"
cp $USB/mib1/carplay.sh $SD/mib1/carplay.sh; igual $SD/mib1/carplay.sh $USB/mib1/carplay.sh || fin "NO INSTALADO: carplay.sh no se copio bien a la SD"
# el desinstalador, tambien en la SD, por si faltara el pendrive
cp $USB/mib1/interno/quita.sh $SD/mib1/quita.sh && igual $SD/mib1/quita.sh $USB/mib1/interno/quita.sh || fin "NO INSTALADO: el desinstalador no se copio bien"
di "1. Copia de seguridad (SD y pendrive)..."
cp $P/lsd_audi.sh $C/lsd.sh && cp $P/lsd_audi.sh $RES/lsd_audi.sh && igual $C/lsd.sh $P/lsd_audi.sh || fin "NO INSTALADO: no sale la copia"
di "2. Piezas nuevas..."
mkdir -p $E && echo hola > $E/prueba && [ "$(cat $E/prueba)" = hola ] || { rmdir "${E:?}" 2>/dev/null; fin "NO INSTALADO: no se puede escribir en $OLS"; }
marcas; sync                                                     # apagado hasta el final
mount -uw $APP 2>> $INF
mkdir -p $M && echo hola > $M/prueba && [ "$(cat $M/prueba)" = hola ] || { rmdir "${M:?}" "${E:?}" 2>/dev/null; fin "NO INSTALADO: la memoria interna no se deja escribir"; }
rm -f "${M:?}/prueba"
for f in lsd_audi.sh gancho.sh arranca.sh filtro.jar; do cp $P/$f $M/$f; done
bien=1
for f in lsd_audi.sh gancho.sh arranca.sh; do igual $M/$f $P/$f || bien=0; done
[ "$(tam $M/filtro.jar)" = "$(tam $P/filtro.jar)" ] || bien=0
sync
if [ $bien = 0 ]; then [ $ya = 0 ] && limpia; fin "NO INSTALADO: las piezas no se copiaron bien. Queda apagado."; fi
if [ $ya = 0 ]; then
    di "3. Una linea en el arranque..."
    cp $P/lsd_nuevo.sh $L/lsd.sh.mib1; chmod 777 $L/lsd.sh.mib1; sync
    igual $L/lsd.sh.mib1 $P/lsd_nuevo.sh || { rm -f "${L:?}/lsd.sh.mib1"; limpia; fin "NO INSTALADO: no se copio bien. Todo como estaba."; }
    mv $L/lsd.sh.mib1 $L/lsd.sh; sync                            # cambio de golpe: o esta el viejo o el nuevo, nunca a medias
    if ! igual $L/lsd.sh $P/lsd_nuevo.sh; then
        cp $P/lsd_audi.sh $L/lsd.sh; chmod 777 $L/lsd.sh; sync
        igual $L/lsd.sh $P/lsd_audi.sh && { limpia; fin "NO INSTALADO. Vuelto a poner el de Audi."; }
        fin "ATENCION: NO APAGUES LA MMI. Haz una foto y avisa."
    fi
fi
{ : > $E/activo; } && [ -f $E/activo ] || fin "NO INSTALADO: no se pudo activar. El arranque sigue como el de fabrica."
sync
ls -l $M $E $L/lsd.sh >> $INF 2>&1
fin "INSTALADO. Funcionara al reiniciar la MMI."
