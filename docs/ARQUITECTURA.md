# Arquitectura

El proyecto tiene dos caminos para llevar CarPlay a la MMI MIB1 High: la **ruta nativa
por USB sin adaptador** (funciona en el coche) y la **ruta del adaptador Carlinkit** (ya
implementada en parte). Aparte, el espejo del iPhone por cable ya funciona en el coche.

## Modo nativo: iPhone por USB, sin Carlinkit

```
 iPhone (Lightning/USB-C)
    │  USB: modo accesorio CarPlay + CDC NCM + iAP2
    ▼
 MMI MIB1 High (QNX 6.5, Tegra 2, ARMv7)
    ├─ USB host (io-usb / libusbdi)     petición 0x52, bulk, NCM
    ├─ usbmux + lockdown + TLS          confianza, pairing, carkit
    ├─ iAP2 + identidad MFi (software)  cert + firma ECDSA P-256
    ├─ NCM + lwIP                       IPv6 link-local
    ├─ AirPlay (puerto 7000)            pair-setup/verify, auth-setup
    ├─ vídeo H.264                       FFmpeg, con el procesador
    ├─ pantalla                         capa propia sobre la HMI
    ├─ entrada                          ruleta / botones → HID
    └─ audio                            por el Bluetooth del coche
```

Detalle completo en [CARPLAY_NATIVO.md](CARPLAY_NATIVO.md).

### Por qué se puede sin adaptador
CarPlay exige que el accesorio se autentique con un certificado MFi y una clave EC
P-256. El adaptador Carlinkit lleva su propio chip. En la ruta nativa **cada uno pone
su propio certificado**: `certificate.p7b` + `identity.pk8`, que se cargan al arrancar
y **no están en el repositorio**.

## Modo adaptador (alternativa)

```
 iPhone ──WiFi/BT──> adaptador Carlinkit ──USB──> MMI MIB1 High (QNX)
                     (chip MFi de Apple)          │
                                                  ├─ libcarlink   protocolo del adaptador   [HECHO]
                                                  ├─ transporte   io-usb de QNX             [probado bulk]
                                                  ├─ vídeo        H.264 → decodificador HW  [probado aislado]
                                                  ├─ pantalla     capa propia sobre la HMI  [probado aislado]
                                                  ├─ entrada      ruleta / MMI touch → teclas CarPlay
                                                  └─ audio        PCM → altavoces del coche
```

El adaptador resuelve la parte de Apple y entrega vídeo H.264, audio PCM y acepta
toques y teclas por un protocolo USB sencillo (ver [PROTOCOLO.md](PROTOCOLO.md)). Así no
necesitamos certificados de Apple ni de Google, y el mismo adaptador vale para Android
Auto; a cambio depende de comprar y conectar un Carlinkit.

## Capas del código
| Carpeta | Qué es | Depende de |
|---|---|---|
| `src/mfi` | Identidad MFi en software: parseo PKCS#8/PKCS#7, carga, firma ECDSA P-256 (r‖s) | micro-ecc |
| `third_party/micro-ecc` | micro-ecc 1.1 (BSD-2-Clause) para ECDSA P-256 | nada |
| `tests/test_mfi.c` | Pruebas unitarias de SHA-256, DER, firma y verificación | `mfi` |
| `tools/mfi_selftest` | Comprueba tu `certificate.p7b` + `identity.pk8` en el PC o la MMI | `mfi` |
| `src/carlink` | Protocolo + sesión del adaptador (C99 puro) | nada |
| `src/transport` | Cómo llegan los bytes: libusb (PC), fichero (pruebas), io-usb (QNX: adaptador e iPhone) | SO |
| `src/entrada` | Ruleta y botones: cliente del servicio `DSIKeyPanel` del RCC y traducción a órdenes de CarPlay (C99 puro) | nada |
| `tools/ckl_dump` | Herramienta de PC: graba vídeo/audio del adaptador | libusb (opcional) |
| `scripts/mib` | Scripts que se ejecutan en la MMI | ksh de QNX |
| `docs/MHIG_INTERNOS.md` | Cómo es la MMI por dentro (nodos, rutas, SD, actualizaciones) | — |
| `src/espejo` | Protocolo con el que un iPhone manda su pantalla por el cable (C99 puro) | nada |
| `src/pareja` | "Confiar en este ordenador": canal de gestión del iPhone, claves propias y sesión segura | Mbed TLS 3.6.5 (aparte: `tools/compila_espejo.sh`) |
| `src/mib1/blando.h` | Descodificar H.264 con el procesador, sin el chip | FFmpeg 7.1.1, solo ese descodificador (aparte: `tools/qnx65/ffmpeg.sh`) |
| `src/mib1` | Programas de la MMI: `carplay` (con el adaptador) y `espejo` (pantalla del iPhone por cable); `chip.h` y `mando.h` son lo común | librerías de la MMI |

## Mapeo previsto de la ruleta (MMI touch)
| Mando | Comando CarPlay |
|---|---|
| Girar izquierda / derecha | `LEFT` / `RIGHT` (100 / 101) |
| Pulsar | `SELECT_DOWN` + `SELECT_UP` (104 / 105) |
| Atrás | `BACK` (106) |
| Joystick arriba/abajo *(sin hacer)* | `UP` / `DOWN` (113 / 114) |
| Botón MENU largo | `HOME` (200) |
| Pulsación larga voz *(sin hacer)* | `SIRI` (5) |

En el modo adaptador estos mandos van como teclas de CarPlay; en el modo nativo se
traducirán a eventos HID de CarPlay (la referencia `nbt-android-auto` mapea la ruleta
como `primaryInputDevice`). El menú de Audi recibe los mismos giros y pulsaciones a la
vez: somos un oyente más. El filtro (`src/menu_audi`) evita que se mueva por debajo mientras
se ve CarPlay.
