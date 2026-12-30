Required Notice: Copyright (c) 2026 W4t3n (https://github.com/W4t3n)

# Avisos de licencia

> [English version](NOTICE.md)

## 1. Lo propio y separado: PolyForm Noncommercial 1.0.0
Texto completo en [LICENSE.md](LICENSE.md). Se puede usar, estudiar, modificar y compartir para fines no comerciales. Para
venderlo, para vender aparatos o instalaciones que lo lleven o para cualquier otro uso comercial hace falta permiso escrito
de W4t3n.

Se aplica a:

- El filtro de la ruleta: `src/menu_audi/` y sus pruebas, `tests/menu_audi/` (menos `consola.sh`).
- Su instalador: `sd/interno/` (menos `arranca.sh`), `tareas/tarea_ensayo.sh`, `tareas/tarea_instala_interno.sh` y
  `tareas/tarea_quita_interno.sh`.
- La documentación: `README.md`, `README.es.md`, `sd/README.md` y `docs/`.

## 2. CarPlay y el resto del código: GPL-3.0
Texto completo en [LICENSES/GPL-3.0.txt](LICENSES/GPL-3.0.txt). Es todo lo que no está en el punto 1 ni en el 3, incluidos los
ficheros de compilación. La licencia PolyForm **no** se aplica a esta parte ni le añade ninguna restricción.

El programa `carplay_vivo` lleva código de **nbt-android-auto**, Copyright (C) 2026 Valentin Radu, GPL-3.0-only
(<https://github.com/JayJay3071/nbt-android-auto>), adaptado en diciembre de 2026. Por eso el programa completo se
distribuye bajo GPL-3.0-only. Son estos ficheros:

- `src/carplay/airplay.c`, `airplay.h`, `ap_cripto.c`, `ap_cripto.h`, `cp_annexb.h`, `cp_bplist.c`, `cp_bplist.h`
- `src/mib1/carplay_vivo.c`
- `tests/airplay/banco.c`, `tests/airplay/iphone_airplay.py`

El resto del código es GPL-3.0-or-later, como indica cada cabecera. `iap2*`, `usbmux*`, `lockdown*`, `ncm*` y la parte de red
de `carplay_usb_qnx.c` son código propio que sigue el protocolo descrito en ese mismo proyecto.

`sd/stuff.sh` y `sd/menu_verde/Launcher-MHIG-sda0.esd.CRLF` son ficheros de M.I.B. (Mr-MIBonk y MIB-Wiki, GPL) con cambios
nuestros.

El filtro y `carplay_vivo` son programas separados: solo se comunican por un fichero de aviso.

## 3. Componentes de terceros

| Componente | Licencia | Cómo se usa |
|---|---|---|
| micro-ecc 1.1, Kenneth MacKay | BSD-2-Clause | Incluido en `third_party/micro-ecc/`, sin cambios |
| Monocypher 4.0.2, Loup Vaillant y otros | CC0-1.0 o BSD-2-Clause | Incluido en `third_party/monocypher/` |
| Mbed TLS 3.6.5 | Apache-2.0 o GPL-2.0-or-later | Se descarga aparte para compilar |
| lwIP 2.2.0 | BSD-3-Clause | Se descarga aparte para compilar |
| FFmpeg 7.1.1 | LGPL-2.1-or-later | Se descarga aparte para compilar |

Quien reparta el programa ya compilado tiene que incluir los textos de estas licencias y el código fuente, como pide la GPL.

## 4. Lo que no está incluido ni cubierto
Software de Audi, Harman o Nvidia, mapas, certificados y claves de Apple o Google, ni ningún certificado MFi. Cada usuario tiene que usar el suyo.
