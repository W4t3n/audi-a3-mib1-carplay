# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# mib1-carplay - gancho.sh: va en la memoria interna (/mnt/app/mib1) y lo carga lsd.sh justo antes de lanzar el menu de Audi.
# Instalado y funcionando en un Audi A3 8V (MHIG_EU_AU_P1048) desde el 29-12-2026.
#
# SE DESHACE SOLO: antes de arrancar deja la marca "probando"; la borra nuestra clase Java cuando el menu ya funciona.
# Si al encender la marca sigue ahi, el menu no llego a arrancar: esa vez se arranca como de fabrica y, a la segunda, se
# apaga para siempre. Las piezas estan en /mnt/app, que arranca en SOLO LECTURA (fstab); las marcas, en /mnt/ols, que
# arranca con escritura. Si no se puede escribir la marca, no se carga nada.
# Corre dentro del shell de arranque: aqui no puede haber "exit" ni nada que espere.
mib1_gancho()
{
    M=${MIB1_DIR:-/mnt/app/mib1}
    E=${MIB1_EST:-/mnt/ols/mib1}
    [ "$RUN_MODE" = normal ] || return 0            # nunca en modo de actualizacion
    [ -f $E/activo ] || return 0
    [ -f $M/filtro.jar ] || return 0
    if [ -f $E/probando ]; then
        if [ -f $E/fallo ]; then mv $E/activo $E/apagado; else : > $E/fallo; fi
        rm -f $E/probando
        sync
        return 0
    fi
    : > $E/probando
    [ -f $E/probando ] || return 0                  # si no se puede dejar la marca, no se arriesga
    sync
    BOOTCLASSPATH="$M/filtro.jar:$BOOTCLASSPATH"
    if [ -f $M/arranca.sh ]; then sh $M/arranca.sh > /dev/null 2>&1 < /dev/null & fi
    return 0
}
mib1_gancho 2> /dev/null
