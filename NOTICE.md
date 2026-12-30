Required Notice: Copyright (c) 2026 W4t3n (https://github.com/W4t3n)

# License notices

> [Versión en español](NOTICE.es.md)

## 1. Our own separate parts: PolyForm Noncommercial 1.0.0
Full text in [LICENSE.md](LICENSE.md). Free to use, study, modify and share for noncommercial purposes. Selling it, selling
devices or installation services that include it, or any other commercial use requires written permission from W4t3n.

It applies to:

- The knob filter: `src/menu_audi/` and its tests, `tests/menu_audi/` (except `consola.sh`).
- Its installer: `sd/interno/` (except `arranca.sh`), `tareas/tarea_ensayo.sh`, `tareas/tarea_instala_interno.sh` and
  `tareas/tarea_quita_interno.sh`.
- The documentation: `README.md`, `README.es.md`, `sd/README.md` and `docs/`.

## 2. CarPlay and the rest of the code: GPL-3.0
Full text in [LICENSES/GPL-3.0.txt](LICENSES/GPL-3.0.txt). It covers everything not listed in sections 1 and 3, including the
build files. The PolyForm license does **not** apply to this part and adds no restriction to it.

The `carplay_vivo` program contains code from **nbt-android-auto**, Copyright (C) 2026 Valentin Radu, GPL-3.0-only
(<https://github.com/JayJay3071/nbt-android-auto>), adapted in December 2026. The complete program is therefore distributed
under GPL-3.0-only. These are the files:

- `src/carplay/airplay.c`, `airplay.h`, `ap_cripto.c`, `ap_cripto.h`, `cp_annexb.h`, `cp_bplist.c`, `cp_bplist.h`
- `src/mib1/carplay_vivo.c`
- `tests/airplay/banco.c`, `tests/airplay/iphone_airplay.py`

The rest of the code is GPL-3.0-or-later, as each header states. `iap2*`, `usbmux*`, `lockdown*`, `ncm*` and the network part
of `carplay_usb_qnx.c` are our own code, following the protocol described in that same project.

`sd/stuff.sh` and `sd/menu_verde/Launcher-MHIG-sda0.esd.CRLF` are files from M.I.B. (Mr-MIBonk and MIB-Wiki, GPL) with our
changes.

The filter and `carplay_vivo` are separate programs: they communicate only through a signal file.

## 3. Third-party components

| Component | License | How it is used |
|---|---|---|
| micro-ecc 1.1, Kenneth MacKay | BSD-2-Clause | Included in `third_party/micro-ecc/`, unmodified |
| Monocypher 4.0.2, Loup Vaillant and others | CC0-1.0 or BSD-2-Clause | Included in `third_party/monocypher/` |
| Mbed TLS 3.6.5 | Apache-2.0 or GPL-2.0-or-later | Downloaded separately to build |
| lwIP 2.2.0 | BSD-3-Clause | Downloaded separately to build |
| FFmpeg 7.1.1 | LGPL-2.1-or-later | Downloaded separately to build |

Anyone distributing the compiled program must include the texts of these licenses and the source code, as the GPL requires.

## 4. Not included and not covered
Software from Audi, Harman or Nvidia, maps, certificates and keys from Apple or Google, or any MFi certificate. Each user has
to use their own.
