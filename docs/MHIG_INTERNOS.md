# MIB1 High (MHIG) por dentro

Lo que sabemos de la MMI sin haberla abierto todavía. Fuente principal: el código
abierto (GPL) de **M.I.B. – More Incredible Bash** v3.8.0
(https://github.com/Mr-MIBonk/M.I.B._More-Incredible-Bash), que soporta MHIG como
"modelo 3". Aquí solo describimos lo aprendido; no copiamos su código.

> Estado: **deducido de M.I.B.**, pendiente de confirmar en la unidad real con el
> backup y `scripts/mib/inventario.sh`.

## Dos procesadores unidos por QNET
La MMI tiene dos "nodos" QNX que se ven entre sí como carpetas de red:

| Nodo | Ruta | Qué hace (por lo que se ve) |
|---|---|---|
| **MMX** | `/net/mmx` | Procesador principal: HMI (Java), pantalla, multimedia, SD, USB |
| **RCC** | `/net/rcc` | Procesador de "comunicación con el coche": radio, EEPROM, persistencia |

Para ejecutar algo en un nodo concreto se usa `on -f mmx <comando>` u `on -f rcc …`.
Los scripts lanzados desde el menú verde no tienen por qué ejecutarse en el MMX, por eso
M.I.B. usa rutas absolutas `/net/mmx/...` para todo.

## Rutas importantes (en el MMX)
| Ruta | Contenido |
|---|---|
| `/net/mmx/fs/sda0` | **Tarjeta SD1** (la que usaremos) |
| `/net/mmx/mnt/app/armle/{bin,usr/bin,lib,usr/lib,lib/dll}` | Programas y librerías del sistema (ARM little-endian → nuestro compilador: ARMv7 LE) |
| `/net/mmx/mnt/app/eso/bin`, `/net/mmx/mnt/app/eso/bin/apps` | Programas de Harman/Audi ("eso") |
| `/net/mmx/mnt/app/eso/lib`, `/net/mmx/mnt/app/root/lib-target` | Más librerías propias |
| `/net/mmx/mnt/app/eso/hmi/lsd/jars/` | Módulos Java de la HMI (p. ej. `GEM.jar`, menú verde) |
| `/net/mmx/ifs/lsd.jxe` | La **HMI de Audi** (Java, formato JXE de IBM J9) |
| `/net/mmx/mnt/app/eso/hmi/engdefs/` | Definiciones de pantallas del menú verde (`.esd`) |
| `/net/mmx/mnt/app/eso/hmi/splashscreen/` | Imágenes de arranque |
| `/net/mmx/dev/fs0` | Flash completa del MMX (imagen bruta) |
| `/net/rcc/dev/fs0` | Flash completa del RCC |
| `/net/rcc/mnt/efs-persist/`, `/net/rcc/mnt/efs-system/` | Datos persistentes, FEC (licencias), copias |
| `/net/rcc/usr/apps/modifyE2P` | Lectura de la EEPROM (versión, MU, nº de serie) |
| `/HBpersistence/SWDL/Log/` | Registros de las actualizaciones por SD |

## Qué guarda el backup de M.I.B.
Entre otras cosas (todo a la SD, nada se modifica salvo una copia en la propia unidad):
- **`MMX_fs0.bin`** y **`RCC_fs0.bin`**: volcado completo de las dos flash. Es lo que
  necesitamos para la ingeniería inversa (decodificador de vídeo, pantalla, USB, HMI).
- `lsd.jxe` (HMI), `GEM.jar`, carpeta `engdefs/` (menú verde).
- `EEProm.bin`, `storage1.raw`, `storage2.raw`, carpeta `FEC/`.
- Listados de carpetas y versiones (`folders.txt`, `allversions.txt`, `version.txt`).

## Cómo se ejecuta código desde la SD
1. **Actualización por SD (menú rojo → UPDATE)**: la MMI lee `metainfo2.txt` en la raíz
   de la SD. Ese fichero describe qué copiar y puede indicar un **`FinalScript`** (un
   script `ksh`) que la MMI ejecuta al final con dos argumentos: el hardware y la ruta
   del medio. Al terminar, el script debe crear `/tmp/SWDLScript.Result`.
   El fichero lleva sumas SHA-1 y un bloque de firma; M.I.B. consigue que MHIG lo acepte.
   → Así funcionará **nuestro paquete de SD** (inventario primero, instalador después).
2. **Menú verde (GEM)**: las pantallas `.esd` pueden tener botones `script` que lanzan un
   script de la SD (`/net/mmx/fs/sda0/...`). M.I.B. instala así su propio menú.

Ninguna de las dos funciona sin el **modo desarrollador** activado.

## Implicaciones para el proyecto
- Compilador: **QNX ARMv7 little-endian** (`armle`), coherente con `cmake/qnx-armv7.cmake`.
- Nuestro programa correrá en el **MMX** (ahí están USB, pantalla y SD).
- La HMI es **Java (J9, lsd.jxe)**: el botón de "CarPlay" en el menú de Audi irá por ahí
  o por una pantalla propia; se decidirá tras analizar `lsd.jxe`.
- Hay que confirmar qué versión de QNX lleva (se verá con `uname -a` en el inventario).

## Otras referencias revisadas
- **MMI3G-Toolkit** (dspl1236, MIT): kit para MMI 3G/3G+/RNS-850 (procesador SH4,
  autoarranque `copie_scr.sh`). Su propia documentación dice que **no es aplicable a
  MHIG**: el MHIG es ARM, usa IFS comprimido de Harman y **no tiene** el autoarranque
  `copie_scr.sh`. Analizaron un firmware de A3 2014 (`MHIG_US_AU_K2019`) y lo describen
  como "QNX + Linux" con una partición de aplicaciones grande — **por confirmar** en
  nuestra unidad. Útil como referencia para la fase de análisis: herramientas de
  extracción de IFS de QNX, especificación de `metainfo2.txt` y extracción de la JVM J9.

## Confirmado con el backup de la unidad de desarrollo (28-11-2026)
- MMX: **NVIDIA Tegra 2** (`devg-nvrm`, `display-init-nvidia-tegra2-mmx`, `devf-tegra2-mmx`).
- Variante `FMU-H-TNL-EU-AU`, MU 0281, RCC U4521.
- Pantalla 800×480. `displaymanager` (`/eso/bin/apps/displaymanager`, con `/eso/libMIB_High.so`)
  gestiona capas y la cámara trasera (`-rvc*`), `devg-nvcapture` para captura de vídeo.
- Multimedia: `io-media-nvidia` + `mme-generic`, plugins en `/mnt/app/armle/lib/dll/mmedia`,
  salida de vídeo `gf_writer` (QNX Graphics Framework), decodificador `ipp_video_decoder`.
- USB: dos controladores EHCI (`io-usb` e `io-usb1`), host.
- WiFi: Marvell 88W8688 por SDIO, punto de acceso `uap0` 192.168.1.1.
- `/mnt/app` (mnand0t177, ~400 MB usados) **no** está en el backup de M.I.B. →
  se copia con `sd/menu_verde/mib1/copiar_app.sh`.

## Análisis de /mnt/app (copia del 29-11-2026, 388 MB, copiar_app v3)

Versión: SOP3_AU_EU_060PROD, HMI_AU_MIB_High_EU_SOP3_13331, Nvidia 12.0176.0003,
MME 20.28.69. **Toolchain del fabricante: `RL_QNX_OS_650SP1_MMX` → QNX 6.5.0 SP1, GCC 4.4.2, ARMv7 LE.**

Cadena completa disponible en la propia MMI (todo `VERSION=qnx650`):

| Función | Pieza encontrada |
|---|---|
| USB host (hablar con el Carlinkit) | `root/bin-target/io-usb`, `usb`, `enum-usb`, `root/lib-target/libusbdi.so.2` (API `usbd_attach/usbd_open_pipe/usbd_io/...`) |
| Decodificación H.264 por hardware | `root/lib-target/libnvomx.so` → componente **`OMX.Nvidia.h264.decode`** (+ `h264ext.decode`), `libnvmm_video.so`, `libnvvideodecoder.so`, firmware AVP `avp/nvmm_h264dec.axf` |
| Pintar vídeo en pantalla | `OMX.Nvidia.std.iv_renderer.overlay.yuv420`, `OMX.Nvidia.render.overlay.argb8888`, `OMX.Nvidia.video.render`; además `libWFD.so.1` (OpenWF Display), `libgf.so.1`, `libEGL`, `libGLESv2` |
| Audio | `root/bin-target/deva-nvaudio`, `libnvaudio.so`, `libnvmm_audio.so`, `nvaudio_play` |
| iPod/Apple (driver propio, no CarPlay) | `iofs-usb-ipod.so`, `libipod.so.1`, `ipod_detect_monitor` |

Conclusión: no hace falta decodificar por software; el plan es
`libusbdi` (bulk) → protocolo CPC200 → `OMX.Nvidia.h264.decode` → `iv_renderer.overlay`.
Aviso de copia: `/net/mmx/bin/link` no se pudo copiar (código 1, irrelevante); `du` no existe en el MMX.
`mib1_inventario` llegó vacío: el inventario rápido se cuelga en algún comando (pendiente).
