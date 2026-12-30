# Unidades probadas

Datos de las MMI con las que se está desarrollando y probando el proyecto. Si pruebas
`mib1-carplay` en tu coche, añade aquí tu unidad.

| Campo | Unidad 1 (desarrollo) |
|---|---|
| Coche | Audi A3 8V, 2014 |
| Plataforma | MIB1 High (Harman MHIG) |
| Versión de software | `MHIG_EU_AU_P1048` (MU 0281, producción). Última oficial: `K1555` (MU 0415); **no actualizar** |
| Nombre comercial | Audi MMI Navigation plus (Harman) |
| Base de datos de navegación | `V03959800PR 0078 ECE 2014` (lleva navegación) |
| Driver del teléfono | 3.73.0 |
| Número de pieza de la MMI | *pendiente (se verá al conectar Car Scanner al módulo 5F)* |
| Conector USB / AMI | Toma **AMI** (Audi music interface) en la consola central, con cable AMI → **USB-A hembra** (aquí se enchufará el Carlinkit). Al lado, una USB-C marcada *CHARGE ONLY* (solo carga, sin datos) |
| WLAN / Audi connect | Ranura **SIM** en la unidad → lleva módulo de teléfono/Audi connect (WLAN probable, por confirmar en menús) |
| Ranuras en la guantera | CD, **SD1**, SIM, **SD2** |
| Modo desarrollador (5F) | Desactivado de fábrica (comprobado 28-11-2026) |
| Menú rojo | **Accesible sin codificar**: BACK + botón de arriba a la izquierda (BACK primero), mantener. En los primeros intentos no abrió; a la siguiente sí (28-11-2026) |
| Menú verde (GEM 3.0) | BACK + botón de abajo a la izquierda. Activo tras instalar M.I.B. |
| Reinicio de la MMI | MENU + pulsar la ruleta + botón de arriba a la derecha |
| M.I.B. | 3.8.0 instalado por menú rojo → Actualizar → SD1 → Estándar (Launcher OK, 28-11-2026). Backup completo hecho |
| Setup MMI → Actualización del sistema → SD1 (con M.I.B. 3.8.0) | "No se han encontrado datos de actualización válidos" (28-11-2026): la vía de usuario no acepta M.I.B. |
| Autoarranque `Swdlautorun.txt` | Sin probar con el parche (primer intento sin el fichero) |
| Menú "Setup MMI" | Restablecer drivers (Media), Codificación de datos, Información de la versión |

## Pruebas 29-11-2026 (tarde)
- Toma AMI en el reposabrazos (al lado de un USB "CHARGE ONLY" que solo carga).
- Cable que hay puesto: **Mercedes MI-USB A0018279104** (no es de Audi). Carga, pero la MMI marca
  AMI "sin conexión" con pendrive y con iPhone y no monta nada (`/net/mmx/fs` = sda0, tmpfs).
  → Hace falta cable **Audi AMI → USB-A hembra** (también para el Carlinkit).
- Wifi de la MMI (punto de acceso "audio WIFI", WPA2): el portátil recibe 192.168.1.242,
  sufijo DNS `mibhigh`; `ping 192.168.1.1` responde (7-38 ms, TTL 255). Camino wifi portátil↔MMI OK.
- Lanzador `tarea_usb.sh` (menú verde) funciona; falla solo porque no hay pendrive montado.

## Pruebas 22-12-2026 (ronda 4, programas propios desde la SD)
- Cable Audi 4F0 051 510 Q (AMI → USB-A hembra): deja pasar pendrive, teclado e iPhone.
- `ver_video`: vídeo H.264 de 800x480 decodificado por la MMI y pintado en nuestra ventana (capa 16),
  300 de 300 imágenes a 28 por segundo, 31 % de CPU, colores correctos, cierre limpio y sin reinicio.
- `usb_abre ptp`: orden enviada al iPhone y respuesta completa (337 bytes, "Apple Inc.").
  El primer intento falló: el iPhone se desconecta y vuelve a entrar justo al enchufarlo. Hay que
  esperar a que se estabilice y dar por terminada la transferencia si el aparato sale.
- No usar `tcpdump` en la MMI: corta la red interna entre los dos procesadores.

## 29-12-2026: CarPlay de uso diario (Audi A3 8V 2014, MHIG_EU_AU_P1048, iOS 26.7.1)
- Filtro de la ruleta y arranque solo instalados en la memoria interna: funciona.
- Al meter marcha atrás, CarPlay se quita. El sonido sale por el Bluetooth del coche.
- `/mnt/app` arranca en solo lectura (`fstab`); `/mnt/ols`, con escritura.
