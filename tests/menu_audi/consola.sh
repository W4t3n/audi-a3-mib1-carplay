#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# carplay.sh tiene que soltar la consola del menu verde aunque CarPlay siga en marcha. Necesita mksh.
R=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); mkdir -p $T/sd/mib1/bin $T/bin; mkfifo $T/fifo; : > $T/sd/mib1/bin/carplay_vivo
printf '#!/bin/sh\nexit 0\n' > $T/bin/mount; printf '#!/bin/sh\necho listo > %s/sd/mib1_carplay/espejo.txt\nsleep 20\n' $T > $T/bin/on; chmod +x $T/bin/*
sed "s|^export PATH=.*|export PATH=$T/bin:/bin:/usr/bin|; s|^SD=.*|SD=$T/sd|; s|/dev/shmem/mib1_carplay|$T/marca|g; s|/tmp/mib1_carplay|$T/marca|g" $R/sd/menu_verde/mib1/carplay.sh > $T/c.sh
(mksh -c "mksh $T/c.sh > $T/fifo" &); timeout 8 cat $T/fifo > $T/sal; r=$?
grep -q 'EN MARCHA' $T/sal || { echo "MAL: no arranca"; cat $T/sal; r=1; }
kill -0 $(cat $T/marca) 2>/dev/null || { echo "MAL: no sigue en marcha"; r=1; }
kill $(cat $T/marca) 2>/dev/null; echo parado > $T/marca
[ $r = 0 ] && echo "TODO OK: consola libre y CarPlay en marcha" || echo "FALLA ($r)"; exit $r
