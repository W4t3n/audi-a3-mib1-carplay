# Parche de SD sobre M.I.B.

`stuff.sh` es el `Launcher/stuff.sh` de M.I.B. 3.8.0 (GPL, Mr-MIBonk) con tres líneas
añadidas que lanzan `scripts/mib/inventario_rapido.sh` (copiado a `mib1/` en la SD)
durante la instalación. `stuff.sh` no está cubierto por las sumas de `metainfo2.txt`,
así que modificarlo no invalida el paquete.

## menu_verde/
- `mib1/copiar_app.sh`: copia de **solo lectura** de `/mnt/app`, `/proc/boot` y
  `/lib /usr/lib /bin /sbin` del MMX a `<SD>/mib1_app/` (tar).
- `mib1/inventario_rapido.sh`: igual que `scripts/mib/inventario_rapido.sh`.
- `pantalla_mib1.esd.txt`: bloque que se añade al final de
  `esd/Launcher-MHIG-sda0.esd` de M.I.B. (con finales de línea CRLF, como el original)
  para que aparezca la pantalla **m.i.b → mib1_carplay** en el menú verde. Se inserta **antes de `patch_unit_aio`**: GEM 3.0 en MHIG solo muestra los primeros submenús (patch_unit_aio, backup_restore, vim) y no llega a los del final del fichero.
- `mib1/carplay.sh`: **CarPlay de uso diario** (`carplay.sh parar` lo para). Lo instala `tareas/tarea_carplay.sh`.
- `mib1/iphone.sh`: espejo de la pantalla del iPhone.
- `mib1/ronda_sonda.sh`, `mib1/bateria.sh`: diagnóstico. No hace falta lanzarlas.
