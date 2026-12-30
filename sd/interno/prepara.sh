#!/bin/sh
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# En el PC: prepara.sh <lsd.sh original del coche> <filtro.jar> <carpeta de salida>
# Deja la carpeta "interno" del pendrive. El lsd.sh es de Audi: privado, nunca al repositorio.
set -e
R=$(cd "$(dirname "$0")" && pwd); O=$3; mkdir -p "$O"
LINEA='[ -f /mnt/app/mib1/gancho.sh ] \&\& /bin/sh -n /mnt/app/mib1/gancho.sh \&\& . /mnt/app/mib1/gancho.sh'
[ "$(grep -c '^on -p 12 /ifs/jre/bin/j9 ' "$1")" = 1 ] || { echo "este lsd.sh no es el esperado"; exit 1; }
cp "$1" "$O/lsd_audi.sh"
sed "s|^on -p 12 /ifs/jre/bin/j9 |$LINEA\n&|" "$1" > "$O/lsd_nuevo.sh"
cp "$2" "$O/filtro.jar"; cp "$R/gancho.sh" "$R/arranca.sh" "$O/"; cp "$R/../../tareas/tarea_quita_interno.sh" "$O/quita.sh"
diff "$O/lsd_audi.sh" "$O/lsd_nuevo.sh" || true
