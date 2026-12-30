# Protocolo USB de los adaptadores Carlinkit (CPC200)

Resumen en nuestras palabras de lo que implementa `src/carlink`. La referencia de
contraste es el código abierto de node-carplay (MIT) y pycarplay.

## Transporte
Interfaz 0, dos endpoints *bulk* (IN y OUT). Configuración USB 1.

## Mensaje
| Offset | Tipo | Campo |
|---|---|---|
| 0 | u32 LE | magic `0x55AA55AA` |
| 4 | u32 LE | longitud del payload |
| 8 | u32 LE | tipo de mensaje |
| 12 | u32 LE | `~tipo` (comprobación) |
| 16 | … | payload |

## Arranque (host → adaptador)
1. `SEND_FILE /tmp/screen_dpi` = dpi
2. `OPEN` = ancho, alto, fps, formato(5), packetMax(49152), iBox(2), modo(2)
3. `SEND_FILE` night_mode, hand_drive_mode, charge_mode, `/etc/box_name`
4. `BOX_SETTINGS` (JSON: mediaDelay, syncTime, androidAutoSizeW/H)
5. `COMMAND` wifiEnable(1000), wifi5g(25)/wifi24g(24), mic(7)/boxMic(15), audioTransferOff(23)
6. Tras ~1 s: `COMMAND` wifiConnect(1002)
7. Siempre: `HEARTBEAT` cada 2 s. Con CarPlay: `COMMAND` frame(12) cada 5 s.

## Del adaptador al host
| Tipo | Payload |
|---|---|
| `PLUGGED` 0x02 | u32 tipo teléfono (3 CarPlay, 5 Android Auto), u32 wifi (opcional) |
| `UNPLUGGED` 0x04 | — |
| `VIDEO` 0x06 | u32 ancho, alto, flags, longitud, ? + **H.264 Annex-B** |
| `AUDIO` 0x07 | u32 decodeType, f32 volumen, u32 tipo audio + PCM s16le, o 1 byte de comando, o f32 duración de volumen |
| `COMMAND` 0x08 | u32 |
| `PHASE` 0x03 | u32 |

`decodeType` → formato PCM: 1,2 = 44,1 kHz estéreo · 3 = 8 kHz mono · 4 = 48 kHz
estéreo · 5 = 16 kHz mono · 6 = 24 kHz mono · 7 = 16 kHz estéreo.

## Entrada (host → adaptador)
- `TOUCH` 0x05: acción (14 abajo, 15 mover, 16 arriba), x e y en 0..10000, flags 0.
- `COMMAND` con las teclas de la tabla de `ckl_proto.h` (100 izquierda, 101 derecha…).
