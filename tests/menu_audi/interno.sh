#!/bin/sh
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# Ensayo en el PC de las tareas de la memoria interna, con carpetas de mentira. Uso: interno.sh <filtro.jar> [lsd.sh real]
R=$(cd "$(dirname "$0")/../.." && pwd); J=$1; T=$(mktemp -d); mal=0
ok() { if eval "$2"; then echo "ok   $1"; else echo "MAL  $1"; mal=1; fi; }
if [ -n "$2" ]; then cp "$2" $T/orig; else printf '#!/bin/sh\nBOOTCLASSPATH="$BOOTCLASSPATH:/ifs/lsd.jxe"\non -p 12 /ifs/jre/bin/j9 $VMOPTIONS -Xbootclasspath:$BOOTCLASSPATH &\n' > $T/orig; fi
export USB=$T/usb SD=$T/sd APP=$T/app OLS=$T/ols ETC=$T/etc SHM=mksh; L=$APP/eso/hmi/lsd
mkdir -p $T/bin $USB/mib1 $SD/mib1/bin $L $ETC $OLS; cp $R/sd/menu_verde/mib1/carplay.sh $USB/mib1/; echo x > $SD/mib1/bin/carplay_vivo; printf '#!/bin/sh\nexit 0\n' > $T/bin/mount; chmod +x $T/bin/mount; PATH=$T/bin:$PATH
cp $T/orig $L/lsd.sh; sh $R/sd/interno/prepara.sh $T/orig $J $USB/mib1/interno > /dev/null
foto() { (cd $T && find app ols -type f -exec md5sum {} + | sort); }
A=$(foto)
mksh $R/tareas/tarea_ensayo.sh > $T/s; ok "ensayo: todo bien" "grep -q 'TODO BIEN' $T/s"; [ $mal = 0 ] || cat $T/s
ok "el ensayo no toca la memoria interna" '[ "$A" = "$(foto)" ]'
cp $USB/mib1/carplay.sh $T/cs; echo "# viejo" > $USB/mib1/carplay.sh; mksh $R/tareas/tarea_instala_interno.sh > $T/s
ok "con un carplay.sh antiguo no instala" 'grep -q "NO INSTALADO" $T/s && [ "$A" = "$(foto)" ]'; cp $T/cs $USB/mib1/carplay.sh
mksh $R/tareas/tarea_instala_interno.sh > $T/s; ok "instala" "grep -q '^INSTALADO' $T/s"
ok "activado, con las marcas aparte" "[ -f $OLS/mib1/activo ] && [ ! -f $APP/mib1/activo ]"
ok "solo una linea de mas en el arranque" '[ "$(diff $T/orig $L/lsd.sh | grep -c "^[<>]")" = 1 ]'; ok "copia en la SD" "cmp -s $SD/mib1_copia/lsd.sh $T/orig"
mksh $R/tareas/tarea_instala_interno.sh > $T/s; ok "instalar otra vez no rompe nada" "grep -q '^INSTALADO' $T/s && cmp -s $APP/mib1/lsd_audi.sh $T/orig"
mksh $R/tareas/tarea_quita_interno.sh > $T/s; ok "quitar lo deja identico, sin carpetas nuestras" '[ "$A" = "$(foto)" ] && [ ! -d $APP/mib1 ] && [ ! -d $OLS/mib1 ]'
chmod a-w $OLS; printf '#!/bin/sh\ncase "$*" in *ols/mib1*) exit 1;; *) exec /bin/mkdir "$@";; esac\n' > $T/bin/mkdir; chmod +x $T/bin/mkdir
mksh $R/tareas/tarea_instala_interno.sh > $T/s; ok "si no se pueden guardar las marcas, no instala" 'grep -q "NO INSTALADO" $T/s && [ "$A" = "$(foto)" ]'; chmod u+w $OLS; mv $T/bin/mkdir $T/nada
printf '#!/bin/sh\ncase "$*" in *app/mib1*) exit 1;; *) exec /bin/mkdir "$@";; esac\n' > $T/bin/mkdir; chmod +x $T/bin/mkdir
mksh $R/tareas/tarea_instala_interno.sh > $T/s; ok "si la memoria interna no se abre, no instala" 'grep -q "NO INSTALADO" $T/s && [ "$A" = "$(foto)" ]'; mv $T/bin/mkdir $T/nada
echo "# otra version" >> $L/lsd.sh; B=$(foto); mksh $R/tareas/tarea_instala_interno.sh > $T/s; ok "si el arranque no es el esperado, no instala" 'grep -q "NO INSTALADO" $T/s && [ "$B" = "$(foto)" ]'
cp $T/orig $L/lsd.sh; printf '#!/bin/sh\ncase "$2" in *lsd.sh.mib1) echo roto > "$2";; *) exec /bin/cp "$@";; esac\n' > $T/bin/cp; chmod +x $T/bin/cp
mksh $R/tareas/tarea_instala_interno.sh > $T/s; ok "si la copia sale mal, queda como estaba" 'grep -q "NO INSTALADO" $T/s && [ "$A" = "$(foto)" ]'
[ $mal = 0 ] && echo "TODO OK" || echo "HAY FALLOS"; echo "(carpeta de trabajo: $T)"; exit $mal
