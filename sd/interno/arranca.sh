# SPDX-License-Identifier: GPL-3.0-or-later
# mib1-carplay - arranca.sh: lo lanza gancho.sh en segundo plano y pone CarPlay en marcha, sin menu verde.
# Espera a la SD y a que el menu de Audi confirme que funciona (Enganche.java borra la marca "probando"). Si no lo confirma
# en 5 minutos, o no hay SD, no hace nada: sacando la SD, el coche arranca sin CarPlay.
S=${MIB1_SD:-/net/mmx/fs/sda0}/mib1/carplay.sh
O=${MIB1_SD:-/net/mmx/fs/sda0}/mib1_carplay
E=${MIB1_EST:-/mnt/ols/mib1}
i=0
while [ -f $E/probando ] && [ $i -lt 150 ]; do sleep 2; i=$((i+1)); done
r="menu listo tras $((i*2)) s"
[ -f $E/probando ] && r="el menu no ha confirmado: CarPlay no arranca"
j=0
while [ ! -f $S ] && [ $j -lt 60 ]; do sleep 2; j=$((j+1)); done
[ -f $S ] || exit 0
mount -uw ${MIB1_SD:-/net/mmx/fs/sda0} 2> /dev/null
mkdir -p $O
echo "arranque solo: $r, SD tras $((j*2)) s mas" >> $O/arranque_solo.txt
[ -f $E/probando ] && exit 0
sleep ${MIB1_ESPERA:-5}
ksh $S
