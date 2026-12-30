# mib1-carplay

> [English version](README.md)

**CarPlay de verdad, por cable y sin adaptador, en un Audi con MMI MIB1 High** (Harman `MHIG_*`), añadido solo
por software. El iPhone se enchufa al USB de la MMI y CarPlay sale en la pantalla del coche, manejado con la ruleta.

Funciona en vivo desde el **29-12-2026** en un Audi A3 8V de 2014 (firmware `MHIG_EU_AU_P1048`, pantalla 800x480) con
un iPhone con iOS 26.7.1. Es la única unidad en la que se ha probado.

> 🚧 **Experimental.** Maneja CarPlay solo con el coche parado o deja que lo haga el acompañante. Sin el filtro instalado,
> la ruleta también mueve el menú de Audi que queda debajo. Modificar la MMI puede estropearla: lo haces bajo tu
> responsabilidad.

> 🔑 **CarPlay por cable necesita tu propio certificado MFi y su clave.** Aquí no hay ninguno, no se reparten y no se ayuda a
> conseguirlos. Sin él, esta ruta no funciona. **No pidas certificados ni claves:** esos mensajes se cierran sin respuesta.

## Estado

| Parte | Estado |
|---|---|
| CarPlay por cable en vivo (`carplay_vivo`) | ✅ En el coche: imagen en directo y ruleta |
| Autenticación del accesorio (`src/mfi`) | ✅ Hecha. Tienes que poner tu propio certificado |
| Sonido | ✅ En el coche, por el Bluetooth. La versión diaria no lo pide por el cable |
| Rendimiento | ✅ Descomprimir 14 ms por imagen, 28 ms de retraso medio, sin fallos (primera prueba en vivo) |
| Uso diario: enchufar el iPhone y listo, sin menú verde | ✅ En el coche (29-12-2026) |
| 60 imágenes por segundo, con vuelta a 30 si no da abasto | 🧪 En pruebas |
| Que la ruleta no mueva el menú de Audi (`src/menu_audi`) | ✅ En el coche. **Se instala en la memoria interna** |
| Arrancar solo al encender la MMI | ✅ En el coche. Va con lo anterior |
| Micrófono y Siri | ⏳ Pendiente |
| Quitarse al meter marcha atrás | ✅ En el coche |
| Espejo de la pantalla del iPhone por cable (`espejo`) | ✅ En el coche: 27 imágenes por segundo, 54 ms de retraso |
| Ruta con adaptador Carlinkit (`carplay`) | 🧪 En el coche, solo con un adaptador simulado |
| CarPlay inalámbrico | 🔎 Solo en estudio. [Se busca ayuda](docs/WIRELESS.md) (en inglés) |
| Android Auto | ⏳ Sin hacer por la ruta nativa |

Unidades probadas: [docs/UNIDADES_PROBADAS.md](docs/UNIDADES_PROBADAS.md).

## Cómo funciona

```
iPhone ──USB──> modo CarPlay (petición 0x52, configuración 6)
                  ├─ multiplexor de Apple → confianza y TLS → carkit → iAP2 + autenticación MFi
                  └─ red por USB (NCM) → lwIP, IPv6 → AirPlay ──> H.264 ──> ventana propia sobre el menú de Audi
ruleta y BACK ──> servicio de teclas de la MMI ──> AirPlay (HID) ──> iPhone
```

- **Los programas corren desde la tarjeta SD.** Requiere tener instalado **M.I.B.**, que añade su menú verde a la MMI.
- **Opcional, en la memoria interna:** el filtro de la ruleta y el arranque solo (ver más abajo).
- **Vídeo:** lo descomprime el procesador con FFmpeg. El chip de vídeo de la MMI estropea los bloques de mucha calidad.
- **Red:** lwIP va dentro del programa, sin tocar la red del coche.
- **Sin FairPlay:** el iPhone no lo ha pedido en ninguna de las pruebas.

Diseño en [docs/CARPLAY_NATIVO.md](docs/CARPLAY_NATIVO.md).

### Otras dos rutas
- **Espejo (`espejo`)**: copia de la pantalla del iPhone, la misma función que usa QuickTime en un Mac. No es CarPlay ni
  necesita certificado: se maneja desde el móvil.
- **Adaptador Carlinkit CPC200-CCPA (`carplay`)**: el adaptador resuelve la parte de Apple y manda el vídeo. Aparcada
  desde que funciona la nativa. Detalles en [docs/ARQUITECTURA.md](docs/ARQUITECTURA.md).

## Usarlo en el coche
Necesitas M.I.B. con la pantalla `mib1_carplay` en el menú verde ([sd/README.md](sd/README.md)), un cable AMI a USB que
deje pasar datos (probado con el Audi 4F0 051 510 Q) y tu propio certificado MFi. Hazlo **con el coche parado**.

1. Prepara un pendrive con esta estructura:

   ```
   mib1/tarea.sh              ← tareas/tarea_carplay.sh
   mib1/carplay.sh            ← sd/menu_verde/mib1/carplay.sh
   mib1/bin/carplay_vivo      ← compilado (ver más abajo)
   mib1/certs/                ← certificate.p7b e identity.pk8
   mib1/resultados/           ← vacía; aquí se copian los informes
   ```

2. En el coche: **menú verde → m.i.b → mib1_carplay → EJECUTAR TAREA DEL PENDRIVE**, una sola vez. Copia el programa y
   el certificado a la SD y lo pone en marcha.
3. Quita el pendrive y enchufa el iPhone desbloqueado.
4. Las siguientes veces, sin pendrive: **PRUEBA: programa propio**.

Ruleta: mover y elegir. BACK corto: atrás. BACK 1 segundo y soltar: cambia entre CarPlay y Audi. Sin el filtro, no salgas de la pantalla verde y usa la flecha
de CarPlay en vez de BACK.

### Sin menú verde: filtro de la ruleta y arranque solo
⚠️ **Esto escribe en la memoria interna.** Añade una línea al arranque del menú de Audi (`lsd.sh`), una carpeta en
`/mnt/app/mib1` y otra en `/mnt/ols/mib1`. Probado en una sola unidad.

- Mientras se ve CarPlay, la ruleta y BACK no llegan al menú de Audi. Si CarPlay se cierra, los recupera a los 3 segundos.
- CarPlay se pone en marcha al encender la MMI. Sin la SD puesta, no.
- **Se deshace solo:** si el menú de Audi no llega a funcionar, el siguiente encendido es como de fábrica, y al segundo
  fallo se apaga del todo. Apagar el coche nada más encenderlo cuenta como fallo.

Pasos: `tests/menu_audi/prueba.sh` genera `filtro.jar`; `sd/interno/prepara.sh <lsd.sh de tu coche> <filtro.jar> <pendrive>/mib1/interno`
prepara las piezas. Después, como `mib1/tarea.sh` del pendrive y en este orden: `tareas/tarea_ensayo.sh` (no instala nada) y, solo
si sale todo bien, `tareas/tarea_instala_interno.sh`. Para quitarlo, `tareas/tarea_quita_interno.sh` (probado solo en el PC).

**Si algo falla**
- *«Thread is already started»* en el menú verde: reinicia la MMI con MENU + ruleta pulsada + botón de arriba a la derecha.
- Los informes quedan en la SD (`mib1_carplay/`) y se copian solos al volver a poner el pendrive.

## Certificado MFi (ruta nativa)
Cada uno tiene que usar el suyo. Son dos ficheros **privados** que no están en este repositorio:

- `certificate.p7b`: certificado de accesorio MFi (EC P-256).
- `identity.pk8`: clave privada PKCS#8 (EC P-256).

**Nunca los subas al repositorio** (están en `.gitignore`: `*.p7b`, `*.pk8`, `certs/`).
Guárdalos fuera del árbol de trabajo. Al instalar el uso diario **se copian a la SD del coche**: quien tenga la
tarjeta tiene tu clave. Tampoco subas la carpeta `mib1/pareja/` de la SD, que guarda el emparejamiento con tu iPhone. Si la
clave se filtra, cualquiera puede suplantar tu accesorio, y un certificado revocado deja de
funcionar. Para comprobar que tus ficheros casan y que la firma ECDSA
funciona en el PC:

```sh
./build/linux-debug/mfi_selftest /ruta/certificate.p7b /ruta/identity.pk8
```

Debe terminar en OK sin imprimir la clave privada. Más detalles en
[docs/CARPLAY_NATIVO.md](docs/CARPLAY_NATIVO.md).

## ¿Quieres ayudar?
- Arquitectura y ruta nativa: [docs/ARQUITECTURA.md](docs/ARQUITECTURA.md), [docs/CARPLAY_NATIVO.md](docs/CARPLAY_NATIVO.md)
- Qué sacar de tu MMI y cómo: [docs/EXTRACCION.md](docs/EXTRACCION.md)

## Compilar (PC)
Necesitas CMake ≥ 3.16 y un compilador de C. Para hablar con el adaptador por USB,
además, `libusb-1.0` (`sudo apt install libusb-1.0-0-dev`).

```sh
cmake --preset linux-debug
cmake --build --preset linux-debug
ctest --preset linux-debug
```

En **Visual Studio 2022** o **VS Code** (extensión CMake Tools): abre la carpeta y
elige un preset. Con el preset `windows` se compilan las librerías (incluida `mfi`),
`mfi_selftest` y las pruebas; `ckl_dump` usa APIs POSIX, así que en Windows compílalo
dentro de **WSL** o MSYS2.

### Probar el adaptador en el PC (ruta alternativa)
```sh
# Linux: permiso para el adaptador
echo 'SUBSYSTEM=="usb", ATTR{idVendor}=="1314", ATTR{idProduct}=="152*", MODE="0660", GROUP="plugdev"' \
  | sudo tee /etc/udev/rules.d/50-carlinkit.rules
./build/linux-debug/ckl_dump -o prueba -t 60   # empareja el iPhone por Bluetooth con el adaptador
ffplay prueba/video.h264
```

### Pruebas del receptor de CarPlay en el PC
```sh
sh tests/airplay/prueba.sh <mbedtls-3.6.5> <lwip-2.2.0>   # un iPhone simulado contra nuestro receptor AirPlay
sh tests/menu_audi/prueba.sh                              # el filtro del menú de Audi (necesita ecj y java)
```

## Compilar para la MMI (QNX)
La MMI es QNX 6.5 en ARMv7. **No hace falta el SDK de QNX**: `tools/qnx65/` compila con clang 18, `ld.lld` y
`gcc-arm-linux-gnueabi` (de este solo se usa `libgcc`). Las fuentes de mbedTLS, FFmpeg y lwIP se descargan aparte:

```sh
sh tools/compila_vivo.sh <mbedtls-3.6.5> <FFmpeg-n7.1.1> <lwip-2.2.0> bin/carplay_vivo   # CarPlay
sh tools/compila_sonda.sh <mbedtls-3.6.5> bin/sonda_nativa <lwip-2.2.0>                  # diagnóstico paso a paso
```

Lo que sabemos de la MMI por dentro está en [docs/MHIG_INTERNOS.md](docs/MHIG_INTERNOS.md).

## Estructura
| Carpeta | Contenido |
|---|---|
| `src/mib1` | Programas principales: `carplay_vivo`, `espejo`, `carplay` y `sonda_nativa` |
| `src/carplay` | iAP2, red NCM con lwIP y receptor AirPlay |
| `src/mfi`, `src/pareja` | Certificado MFi; confianza y TLS con el iPhone |
| `src/transport` | USB en QNX |
| `src/entrada` | Ruleta y botones |
| `src/menu_audi`, `sd/interno` | Filtro para el menú de Audi y arranque solo |
| `src/carlink` | Protocolo del adaptador Carlinkit |
| `sd/`, `tareas/` | Guiones de la SD y del pendrive |
| `tests/`, `tools/` | Pruebas de PC y compilación |

## Ramas
`main` es siempre lo que está probado en el coche. Cada cambio va en su rama y se une a `main` cuando funciona allí.

| Rama | Para qué |
|---|---|
| `feature/…` | Algo nuevo |
| `fix/…` | Arreglar un fallo |
| `perf/…` | Que vaya más rápido o más fluido |

## Agradecimientos
- A [josemalm32](https://github.com/josemalm32), por AAPlugin
  ([bmw-cic-androidauto](https://github.com/josemalm32/bmw-cic-androidauto)): de ahí viene la idea de integrar el móvil como
  parte nativa de la unidad.

El código de terceros y sus autores están en [NOTICE.es.md](NOTICE.es.md).

## Licencia
> **Este proyecto es gratuito. Si te han cobrado por él, aquí lo tienes gratis.**

- **El filtro de la ruleta, el instalador y la documentación:** [PolyForm Noncommercial 1.0.0](LICENSE.md). Puedes usarlo,
  estudiarlo, modificarlo y compartirlo para fines **no comerciales**. Para venderlo, venderlo ya instalado o meterlo en un
  producto o servicio de pago necesitas permiso escrito de [W4t3n](https://github.com/W4t3n).
- **CarPlay (`carplay_vivo`) y el resto del código:** [GPL-3.0](LICENSES/GPL-3.0.txt), porque lleva código de otro proyecto con
  esa licencia. Quien lo reparta tiene que entregar el código fuente y permitir que otros lo compartan gratis.

Qué fichero lleva cada una: [NOTICE.es.md](NOTICE.es.md).

## Aviso
Proyecto experimental, sin relación con Audi, Harman ni Apple, ni aprobado por ellos. Los nombres son marcas de sus dueños. Modifica el software de la MMI y usa funciones internas sin
documentar. Úsalo bajo tu responsabilidad y no manejes la pantalla mientras conduces.
