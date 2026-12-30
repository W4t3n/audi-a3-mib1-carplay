#!/bin/sh
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# prueba en el PC del filtro del menu de Audi (clases de pega). Hace falta: ecj (saca clases 1.4, como las de la MMI) y java
set -e
R=$(cd "$(dirname "$0")/../.." && pwd); O=${1:-/tmp/menu_audi}; rm -rf "$O"; mkdir -p "$O/pega" "$O/mib1" "$O/prueba"
ecj -nowarn -source 1.4 -target 1.4 -d "$O/pega" "$R/tests/menu_audi/pega"
ecj -nowarn -source 1.4 -target 1.4 -cp "$O/pega" -d "$O/mib1" "$R/src/menu_audi"
ecj -nowarn -source 1.4 -target 1.4 -cp "$O/pega:$O/mib1" -d "$O/prueba" "$R/tests/menu_audi/es"
java -cp "$O/pega:$O/mib1:$O/prueba" es.mib1.Prueba
( cd "$O/mib1" && jar cf "$O/filtro.jar" $(find . -name '*.class') )
