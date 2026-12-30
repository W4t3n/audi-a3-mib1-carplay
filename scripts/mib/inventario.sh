#!/bin/ksh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# inventario.sh — saca información de la MMI (MIB1 High / MHIG) a la tarjeta SD.
#
# SOLO LEE. No escribe nada en la unidad salvo en la carpeta de salida de la SD.
# No copia binarios del firmware: solo listados y salidas de comandos.
#
# La MMI MHIG tiene dos nodos QNX: MMX (/net/mmx: HMI, pantalla, USB, SD) y
# RCC (/net/rcc). Ver docs/MHIG_INTERNOS.md. Recogemos datos de los dos.
#
# Uso (desde la shell de la MMI, por telnet/UART o lanzado desde M.I.B.):
#     ksh /ruta/a/la/sd/inventario.sh [carpeta_de_salida]
#
# Si no se indica carpeta, busca la SD y crea en ella "mib1_inventario_<fecha>".

PATH=/bin:/usr/bin:/sbin:/usr/sbin:/proc/boot:$PATH

# --- localizar la SD ---------------------------------------------------------
OUT="$1"
if [ -z "$OUT" ]; then
    for d in /net/mmx/fs/sda0 /net/mmx/fs/sdb0 /fs/sda0 /fs/sdb0 /fs/sd0 /fs/sd1 /net/*/fs/sd*; do
        if [ -d "$d" ] && touch "$d/.mib1_test" 2>/dev/null; then
            rm -f "$d/.mib1_test"
            SD="$d"
            break
        fi
    done
    if [ -z "$SD" ]; then
        echo "No encuentro la SD. Pasa la carpeta de salida como argumento." >&2
        exit 1
    fi
    OUT="$SD/mib1_inventario_$(date +%Y%m%d_%H%M%S 2>/dev/null || echo sinfecha)"
fi
mkdir -p "$OUT" || exit 1
LOG="$OUT/00_resumen.txt"

echo "Guardando en $OUT"
echo "mib1-carplay inventario $(date)" > "$LOG"

# run <fichero> <comando...>: ejecuta y guarda salida y errores, nunca aborta.
run() {
    f="$OUT/$1"; shift
    echo "### $*" >> "$f"
    ( "$@" ) >> "$f" 2>&1
    echo "### fin (rc=$?)" >> "$f"
    echo "" >> "$f"
}

# Nodos QNX de la MMI. "on -f NODO cmd" ejecuta en ese nodo.
NODES="mmx rcc"
onnode() { n="$1"; shift; if [ -d "/net/$n" ]; then on -f "$n" "$@"; else "$@"; fi; }

# Raíces donde buscar ficheros, por nodo. Nunca se recorre /net entero (QNET).
ROOTS_mmx="/net/mmx/mnt/app /net/mmx/mnt/eso /net/mmx/eso /net/mmx/ifs /net/mmx/proc/boot /net/mmx/bin /net/mmx/sbin /net/mmx/usr /net/mmx/lib /net/mmx/etc"
ROOTS_rcc="/net/rcc/usr /net/rcc/bin /net/rcc/sbin /net/rcc/lib /net/rcc/proc/boot /net/rcc/etc /net/rcc/mnt/efs-system"

# --- 1. sistema --------------------------------------------------------------
run 01_sistema.txt ls -la /net
for n in $NODES; do
    run 01_sistema_$n.txt onnode $n uname -a
    run 01_sistema_$n.txt onnode $n pidin info
    run 01_sistema_$n.txt onnode $n df -k
    run 01_sistema_$n.txt onnode $n mount
    run 01_sistema_$n.txt ls -la /net/$n /net/$n/proc/boot /net/$n/mnt
done
run 01_sistema.txt env

# --- 2. procesos (qué corre: HMI, display, vídeo, USB, audio) -----------------
for n in $NODES; do
    run 02_procesos_$n.txt onnode $n pidin -F "%a %b %p %J %N"
    run 02_procesos_$n.txt onnode $n pidin arg
    run 02_procesos_libs_$n.txt onnode $n pidin mem
done

# --- 3. dispositivos y recursos ----------------------------------------------
for n in $NODES; do
    run 03_dev_$n.txt ls -laR /net/$n/dev
    run 03_dev_$n.txt onnode $n pidin syspage=cpuinfo
    run 03_dev_$n.txt onnode $n pidin syspage=hwinfo
    run 03_dev_$n.txt onnode $n pidin syspage=asinfo
done

# --- 4. USB (¿host? ¿qué pila?) ----------------------------------------------
run 04_usb.txt onnode mmx usb -vvv
run 04_usb.txt ls -la /net/mmx/dev/io-usb /net/mmx/fs

# --- 5. red / WiFi -----------------------------------------------------------
for n in $NODES; do
    run 05_red_$n.txt onnode $n ifconfig -a
    run 05_red_$n.txt onnode $n netstat -rn
done

# --- 6. ficheros interesantes (solo nombres) ---------------------------------
# Librerías, ejecutables y configuración: decodificadores (OMX, nvidia, gf,
# openmax, h264), pantalla (display, layer, wfd, screen, egl, dmdt), HMI (java,
# jxe, jar), audio (io-audio, asound, deva-*), entrada (ruleta/touch: keyboard,
# devi-*, mmi).
for t in $ROOTS_mmx $ROOTS_rcc; do
    [ -d "$t" ] || continue
    run 06_ficheros_so.txt find "$t" \( -name "*.so" -o -name "*.so.*" \) -print
    run 06_ficheros_bin.txt find "$t" -type f -perm -u+x -print
    run 06_ficheros_cfg.txt find "$t" \( -name "*.cfg" -o -name "*.conf" -o -name "*.ini" -o -name "*.xml" -o -name "*.properties" -o -name "*.json" \) -print
    run 06_ficheros_java.txt find "$t" \( -name "*.jar" -o -name "*.jxe" -o -name "*.esd" \) -print
done

# Lista de palabras clave para la caza rápida
(
for k in omx OMX openmax nv tegra gf_ wfd screen egl gles dmdt layer display \
         h264 avc video decoder vdec mme audio asound io-audio deva \
         devi keyboard hid touch carplay iap airplay mirror usb wlan wifi; do
    echo "=== $k"
    cat "$OUT/06_ficheros_so.txt" "$OUT/06_ficheros_bin.txt" 2>/dev/null | grep -i -- "$k" | head -200
done
) > "$OUT/07_palabras_clave.txt" 2>&1

# --- 8. contenido de configuración pequeña de /etc (texto) -------------------
mkdir -p "$OUT/etc"
for f in /net/mmx/etc/*; do
    if [ -f "$f" ]; then
        s=$(ls -l "$f" 2>/dev/null | awk '{print $5}')
        if [ -n "$s" ] && [ "$s" -lt 65536 ] 2>/dev/null; then
            cp "$f" "$OUT/etc/" 2>/dev/null
        fi
    fi
done
# Nunca copiar ficheros de contraseñas
rm -f "$OUT/etc/shadow" "$OUT/etc/passwd" "$OUT/etc/"*.key 2>/dev/null

# --- 9. versiones -------------------------------------------------------------
for f in /net/mmx/etc/version* /net/mmx/proc/boot/*version* /net/rcc/etc/version*; do
    [ -f "$f" ] && run 09_versiones.txt cat "$f"
done

echo "Terminado: $(date)" >> "$LOG"
ls -la "$OUT" >> "$LOG" 2>&1
echo "Listo. Saca la SD y comparte la carpeta $OUT"
