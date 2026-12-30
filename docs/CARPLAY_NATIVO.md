# CarPlay nativo por USB (sin Carlinkit)

El iPhone se conecta **con cable al USB de la MMI** y
la propia MMI hace de accesorio CarPlay. No hay adaptador intermedio. La parte de
autenticación la hace el programa con **el certificado MFi que ponga cada uno**
(`certificate.p7b`) y su clave privada EC P-256 (`identity.pk8`). El repositorio no
incluye ninguno.

> Estado (29-12-2026): **funciona en vivo en el coche**, de punta a punta. Este documento es el diseño previo: donde
> difiera, manda el código. Dos cambios importantes: el vídeo lo descomprime el procesador con FFmpeg, no el chip, y el
> sonido va por el Bluetooth del coche. Estado al día en el [README](../README.md).

## Idea general

```
iPhone 3G/4G/5G (Lightning/USB-C)
   │  USB 2.0 (modo accesorio CarPlay + CDC NCM + iAP2)
   ▼
MMI MIB1 High (QNX 6.5, Tegra 2, ARMv7)
   ├─ USB host (io-usb / libusbdi)     petición de proveedor 0x52, bulk, NCM
   ├─ usbmux + lockdown + TLS          confianza del iPhone, pairing, servicio CarPlay
   ├─ iAP2 + identidad MFi (software)  certificado + firma ECDSA P-256
   ├─ NCM + lwIP (en proceso)          IPv6 link-local fe80::/64
   ├─ AirPlay (puerto 7000)            pair-setup, pair-verify, auth-setup, streams
   ├─ vídeo H.264 → OMX (Tegra)        ya probado en la MMI (800x480, 28 fps)
   ├─ audio → nvaudio                  PCM
   └─ entrada ← ruleta/botones MMI     HID de CarPlay
```

Referencias principales usadas para el diseño:

- [`nbt-android-auto`](https://github.com/JayJay3071/nbt-android-auto) (`src/carplay/`):
  implementación en C de CarPlay con cable para QNX (NBT de BMW), con lwIP,
  Monocypher y pruebas de PC. Licencia GPL-3.0. Es la referencia más cercana para
  la estructura del código; el USB de MIB1 y el chip ACP de NBT se adaptan.
- [`AllPlay`](https://github.com/UnmetDecade/AllPlay): implementación C++17 con
  OpenSSL; se usa como referencia de protocolo, del formato de identidad MFi y del
  flujo `/auth-setup`. Licencia GPL-3.0. No se compila en QNX 6.5/GCC 4.4.2.
- `docs/CARPLAY.md` de `nbt-android-auto`: trampas concretas del iPhone y del USB.
- `docs/MHIG_INTERNOS.md`: lo que ya sabemos de la MMI (USB host, OMX, audio, etc.).

## 1. Identidad MFi en software (`src/mfi`) — HECHO

El chip MFi de Apple se comunica con el iPhone firmando retos con una clave
P-256 cuya clave pública va dentro de un certificado. El programa hace lo mismo
con tu certificado:

| Fichero | Contenido | Dónde va |
|---|---|---|
| `certificate.p7b` | PKCS#7 SignedData con el certificado del accesorio (EC P-256) | Se envía tal cual al iPhone en iAP2 (`0xAA01`) |
| `identity.pk8` | Clave privada PKCS#8 DER, EC P-256 (`prime256v1`) | Solo en memoria; nunca se envía ni se registra |

**Nunca se commitean** estos ficheros (están en `.gitignore`). Se cargan en
tiempo de ejecución desde una ruta fuera del repositorio (por ejemplo la SD
durante el desarrollo). Si la clave se filtra, cualquiera puede suplantar la
identidad del accesorio; un certificado revocado deja de
funcionar.

### Qué hace el módulo

- `mfi_identity_load()` / `mfi_identity_parse()`: parsea DER sin dependencias
  externas (PKCS#8 y PKCS#7), comprueba que la curva es P-256 y que la clave
  está en rango. La clave pública se extrae del certificado; no se confía en
  una copia aparte.
- `mfi_identity_sign_digest()`: ECDSA P-256 determinista (RFC 6979) con
  [micro-ecc 1.1](https://github.com/kmackay/micro-ecc) (BSD-2-Clause) y un
  SHA-256 propio. Devuelve la firma en formato **r||s, 64 bytes big-endian**:
  - iAP2 (`0xAA02` → `0xAA03`): se firma el reto de 32 bytes tal cual.
  - AirPlay `/auth-setup`: se firma
    `SHA-256(pub_efímera_nuestra || pub_efímera_iphone)`; el resultado viaja
    cifrado con AES-128-CTR.
- `mfi_identity_verify_digest()`: solo para autocomprobaciones.
- `mfi_identity_wipe()`: borra clave y certificado de la estructura.

> Nota sobre micro-ecc 1.1: su `uECC_verify` tiene un caso degenerado si la
> clave pública coincide con el generador G (clave privada `d = 1`). No afecta
> a los certificados normales; las pruebas usan una clave fija distinta. La firma se
> verificó además con una implementación independiente en Python.

### Autocomprobación

```sh
# Compilado con CMake:
./build/linux-debug/mfi_selftest /ruta/certificate.p7b /ruta/identity.pk8

# Con zig cc en Windows (sin CMake):
zig cc -std=c99 -O2 -DuECC_WORD_SIZE=4 \
  -Isrc/mfi -Ithird_party/micro-ecc \
  tools/mfi_selftest/main.c src/mfi/mfi_identity.c src/mfi/mfi_sha256.c \
  third_party/micro-ecc/uECC.c -o mfi_selftest.exe
mfi_selftest.exe C:\ruta\certificate.p7b C:\ruta\identity.pk8
```

Salida esperada: identidad cargada, firma `r||s`, firma verificada contra la
clave pública del certificado, firma determinista y pruebas negativas OK. No
imprime la clave privada. Las pruebas unitarias (`tests/test_mfi.c`, objetivo
`mfi` en CTest) usan una clave inventada y no necesitan ningún certificado.

## 2. USB: exponer el modo CarPlay

Lo que el iPhone presenta al enchufarlo depende de lo que pregunte el host.
Según `nbt-android-auto`/`AllPlay` y las pruebas con PTP ya hechas en MIB1:

1. El iPhone aparece como dispositivo USB estándar (clase/vendor Apple). El host
   debe enviar la petición de proveedor **`0x52`**: transferencia de control
   `IN`, `bRequest = 0x52`, `wValue = 0`, `wIndex = 4` (el índice 4 corresponde
   al modo CarPlay; sin ella solo se ven las configuraciones normales/PTP).
2. Tras la petición, el iPhone se reenumera y expone **dos configuraciones
   extra** con las interfaces de CarPlay. No hay que fijar números de interfaz:
   hay que recorrer los descriptores de cada configuración y localizar por
   clase/protocolo:
   - interfaz **iAP2** (vendor-specific),
   - interfaz **NCM** (CDC NCM, clase `0x0D`/`0x02`),
   - interfaz de datos NCM (`0x0A`).
3. En MIB1 ya está probado el envío/recepción bulk con el iPhone en modo PTP
   (`mmi_usb_abre ptp`). Falta portar la enumeración por configuración y el
   cambio de configuración al stack USB de QNX (`io-usb`/`libusbdi`).

Trampas conocidas de la referencia:

- En iAP2, `USBHostTransport` (`0x1D01`) debe valer exactamente el número de
  interfaz NCM de la configuración activa.
- El host debe enviar el `SYN` de iAP2 después del marcador inicial.
- La NCM del iPhone puede tardar en estabilizarse; no asumir que los primeros
  paquetes son datos válidos.
- El pairing RSA-2048 del iPhone puede tardar decenas de segundos en un SoC
  lento (en NBT ~35 s). En Tegra 2 puede ser más lento; hay que cachear el
  registro de emparejamiento entre arranques si es posible.

## 3. usbmux + lockdown + TLS

Antes de iAP2/AirPlay hay que ganarse la confianza del iPhone:

- **usbmux**: multiplexor sobre un par de endpoints bulk. Se usa para abrir el
  puerto de lockdown y, más tarde, el servicio `com.apple.carkit.service`.
- **lockdown**: `GetValue`, `StartSession` y, si el iPhone no confía aún en
  este "ordenador", aparecerá **"¿Confiar en este ordenador?"**. El host genera
  un par RSA-2048; el iPhone devuelve su certificado y el host guarda el
  `HostID`/`HostCertificate` para futuras conexiones.
- **TLS**: la sesión de lockdown va cifrada con TLS usando el certificado del
  host y la clave de sesión negociada. En QNX 6.5 hay que llevar una pila TLS
  pequeña (p. ej. mbedTLS o la que use la referencia) o adaptar la existente;
  OpenSSL 3 no es viable con GCC 4.4.2/Tegra 2.
- Al terminar, se abre el servicio **`com.apple.carkit.service`**; ahí empieza
  iAP2/CarPlay.

## 4. iAP2 + firma MFi

Según `AllPlay` (`iap2/wired_link.cpp`) y `nbt-android-auto` (`cp_iap2.c`):

1. `0xAA00` → el iPhone pide autenticación del accesorio.
2. Responder `0xAA01` con el **contenido del certificado** (`certificate.p7b`
   tal cual, sin reempaquetar).
3. El iPhone manda `0xAA02` con un reto (parámetro 0, 32 bytes).
4. Firmar y responder `0xAA03` con `mfi_identity_sign_digest()` (64 bytes
   `r||s`).
5. `0xAA05` = aceptado; `0xAA04` = fallo. Si falla, revisar formato de firma,
   certificado o revocación.

Después viene la identificación iAP2 (nombre, idioma, transportes,
`USBHostTransport`, etc.), el anuncio de `primaryInputDevice = 3` (ruleta) y
`CarPlayStartSession`. Los detalles de los mensajes están en `src/carplay/iap2_carplay.c`.

## 5. Red NCM + lwIP

El iPhone expone una tarjeta de red CDC NCM cuando CarPlay está activo. El host
debe:

- Configurar la función NCM y enlazarla con la interfaz de red de lwIP
  **dentro del mismo proceso** (sin tocar la red del coche).
- Asignarse una IPv6 link-local fija (en la referencia `fe80::2`) y descubrir
  la del iPhone (SLAAC/vecino). El tráfico de CarPlay/AirPlay va por esa red
  link-local, no hace falta IPv4 ni DHCP.
- Usar lwIP con `NO_SYS=1` o un hilo dedicado de QNX; el USB y lwIP se
  alimentan mutuamente. En `nbt-android-auto` esto está en `cp_ncm.c` y
  `cp_net_lwip.c`; sirve como punto de partida, adaptando el driver USB a
  `libusbdi` de MIB1.

## 6. AirPlay (puerto 7000)

Una vez hay red IPv6 y sesión iAP2, se abre el servidor AirPlay en el puerto
7000 del lado host (el iPhone se conecta a nosotros):

- **pair-setup** (SRP) y **pair-verify** (Curve25519 + firma), con las claves
  del pairing.
- **`/auth-setup`**: el iPhone envía su clave pública efímera X25519 (32 bytes).
  El host:
  1. genera su efímero X25519 y calcula el secreto compartido;
  2. deriva `AES-KEY` = primeros 16 bytes de `SHA1("AES-KEY" || shared)` y
     `AES-IV` = primeros 16 bytes de `SHA1("AES-IV" || shared)`;
  3. forma el digest `SHA-256(pub_host || pub_iphone)`;
  4. lo firma con `mfi_identity_sign_digest()` (chip 3.0 / P-256);
  5. cifra la firma con AES-128-CTR y responde
     `pub_host(32) || BE32(len_cert) || cert || BE32(len_firma) || firma_cifrada`.
- A partir de ahí, streams de vídeo H.264, audio y eventos HID. El detalle de
  cabeceras y cifrado de streams está en `AllPlay` (`airplay/session.cpp`) y
  `nbt-android-auto` (`cp_airplay.c`).

La implementación de cifrado que usemos en la MMI debe ser portable sin SSE
(Tegra 2 es ARMv7 con NEON, pero el clang del proyecto no asume SSE). Monocypher
o una implementación ChaCha/AES pequeña en C sirven; en PC se puede probar antes
con la misma fuente.

## 7. Integración con la MMI

Lo que ya existe y se reutiliza:

| Pieza de MIB1 | Estado | Uso en CarPlay nativo |
|---|---|---|
| USB bulk (`mmi_usb_abre`, `libusbdi`) | Probado con iPhone PTP | usbmux, iAP2, NCM, control `0x52` |
| Decodificador H.264 OMX (Tegra) | Probado 800x480 a 28 fps | frame H.264 del stream de vídeo |
| Ventana propia en pantalla (`mmi_gfx`) | Probado en el coche | dibujar el framebuffer decodificado |
| Ruleta/botones (`mmi_ruleta`) | Base hecha | traducir a HID de CarPlay |
| Audio (nvaudio) | Pendiente de integrar | PCM del stream de audio |

Mientras tanto, todo se ejecuta desde la SD; la instalación interna y el botón
en el menú de Audi son opcionales.

## 8. Riesgos y avisos

- **Certificado**: usa solo el tuyo y bajo tu responsabilidad.
- **Clave privada**: no debe subirse al repositorio ni aparecer en logs. El
  `.gitignore` cubre `*.p7b`, `*.pk8` y `certs/`, pero conviene guardarla fuera
  del árbol de trabajo.
- **Rendimiento en Tegra 2**: RSA-2048, TLS y SRP pueden ser lentos; hay que
  medir y, si hace falta, cachear el pairing.
- **Protocolo no documentado públicamente**: los mensajes exactos se validan
  contra el iPhone real; las referencias pueden tener diferencias entre
  versiones de iOS.

## 9. Atribución y licencias

- `mib1-carplay`: ver [NOTICE.md](../NOTICE.md) (el código de CarPlay, GPL-3.0; el filtro, el instalador y la documentación, PolyForm Noncommercial).
- `micro-ecc` 1.1 (Kenneth MacKay): BSD-2-Clause; se incluye `LICENSE.txt` en
  `third_party/micro-ecc/`.
- Cualquier código adaptado de `nbt-android-auto` o `AllPlay` (GPL-3.0) llevará
  en su cabecera el autor original y la licencia GPL-3.0, y se documentará aquí.
- No se incluye código propietario de Apple, Audi/Harman ni certificados de
  Apple.
