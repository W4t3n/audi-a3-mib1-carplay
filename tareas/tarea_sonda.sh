#!/bin/ksh
# SPDX-License-Identifier: GPL-3.0-or-later
# mib1-carplay - tarea_sonda.sh (vive en el PENDRIVE como mib1/tarea.sh).
# La lanza "EJECUTAR TAREA DEL PENDRIVE". Prueba la via nativa de CarPlay de principio a fin
# (USB mux config 6 -> Confiar+TLS -> carkit -> iAP2 identificacion+autenticacion MFi).
# Copia a la SD la sonda y los certificados (la clave privada se usa en marcha; borrala luego
# si no la quieres en la SD). Reutiliza el emparejamiento del espejo si ya existe.
# No toca la memoria interna.
SD=/net/mmx/fs/sda0

mount -uw $SD 2>/dev/null
mkdir -p $SD/mib1/bin $SD/mib1/certs $SD/mib1/pareja || { echo "ERROR: no puedo escribir en la SD"; exit 0; }
cp $USB/mib1/bin/sonda_nativa $SD/mib1/bin/sonda_nativa || { echo "ERROR: falta mib1/bin/sonda_nativa"; exit 0; }
chmod 755 $SD/mib1/bin/sonda_nativa 2>/dev/null
# el programa espejo, con otro nombre para no tocar el de uso diario: aqui solo ensena el video de CarPlay
cp $USB/mib1/bin/espejo $SD/mib1/bin/espejo_cp && chmod 755 $SD/mib1/bin/espejo_cp 2>/dev/null
for f in certificate.p7b identity.pk8; do
    cp $USB/mib1/certs/$f $SD/mib1/certs/$f || { echo "ERROR: falta mib1/certs/$f"; exit 0; }
done
[ -f $SD/mib1/pareja/semilla ] || cp $USB/mib1/pareja/semilla $SD/mib1/pareja/semilla 2>/dev/null
cp $USB/mib1/ronda_sonda.sh $SD/mib1/ronda_sonda.sh || { echo "ERROR: falta mib1/ronda_sonda.sh"; exit 0; }
sync
mount -ur $USB 2>/dev/null
exec ksh $SD/mib1/ronda_sonda.sh
