# mib1-carplay

**Real wired CarPlay, with no adapter, on an Audi with the MIB1 High MMI** (Harman `MHIG_*`), added purely in software.
Plug the iPhone into the MMI's USB port and CarPlay shows on the car's screen, controlled with the MMI knob.

> [Versión en español](README.es.md)

Running live since **29 December 2026** on a 2014 Audi A3 8V (firmware `MHIG_EU_AU_P1048`, 800x480 screen) with an
iPhone on iOS 26.7.1. That is the only unit it has been tested on.

> 🚧 **Experimental.** Only operate CarPlay while parked, or let your passenger do it. Without the knob filter installed, the
> knob also moves the Audi menu underneath. Modifying the MMI can break it: you do so at your own risk.

> 🔑 **Wired CarPlay needs your own MFi certificate and its private key.** None is included here, none is shared, and there is
> no help with getting one. This route does not work without it. **Please do not ask for certificates or keys:** those
> issues and messages are closed without a reply.

The code comments, the scripts, the on-screen messages and most of `docs/` are in Spanish.

## Status

| Part | Status |
|---|---|
| Live wired CarPlay (`carplay_vivo`) | ✅ In the car: live picture and knob |
| Accessory authentication (`src/mfi`) | ✅ Done. You must supply your own certificate |
| Sound | ✅ In the car, over Bluetooth. The daily-use version does not request it over the cable |
| Performance | ✅ 14 ms to decode a frame, 28 ms average delay, no errors (first live test) |
| Daily use: plug in the iPhone and go, no green menu | ✅ In the car (29 December 2026) |
| 60 frames per second, falling back to 30 if it cannot keep up | 🧪 Being tested |
| Keeping the knob from moving the Audi menu (`src/menu_audi`) | ✅ In the car. **Installs to internal memory** |
| Starting by itself when the MMI powers on | ✅ In the car. Comes with the previous one |
| Microphone and Siri | ⏳ To do |
| Stepping aside in reverse gear | ✅ In the car |
| Wired mirroring of the iPhone screen (`espejo`) | ✅ In the car: 27 frames per second, 54 ms delay |
| Carlinkit adapter route (`carplay`) | 🧪 In the car, with a simulated adapter only |
| Wireless CarPlay | 🔎 Research only. [Help wanted](docs/WIRELESS.md) |
| Android Auto | ⏳ Not done on the native route |

Tested units: [docs/UNIDADES_PROBADAS.md](docs/UNIDADES_PROBADAS.md) (Spanish).

## How it works

```
iPhone ──USB──> CarPlay mode (vendor request 0x52, configuration 6)
                  ├─ Apple multiplexer → trust and TLS → carkit → iAP2 + MFi authentication
                  └─ network over USB (NCM) → lwIP, IPv6 → AirPlay ──> H.264 ──> own window over the Audi menu
knob and BACK ──> MMI key service ──> AirPlay (HID) ──> iPhone
```

- **The programs run from the SD card.** You need **M.I.B.** installed, which adds its green menu to the MMI.
- **Optional, in internal memory:** the knob filter and the automatic start (see below).
- **Video:** decoded on the CPU with FFmpeg. The MMI's video chip corrupts high-quality blocks.
- **Network:** lwIP runs inside the program and does not touch the car's network.
- **No FairPlay:** the iPhone has not asked for it in any test.

Design: [docs/CARPLAY_NATIVO.md](docs/CARPLAY_NATIVO.md) (Spanish).

### Two other routes
- **Mirror (`espejo`)**: a copy of the iPhone's screen, the same feature QuickTime uses on a Mac. It is not CarPlay and needs
  no certificate; you control it from the phone.
- **Carlinkit CPC200-CCPA adapter (`carplay`)**: the adapter handles Apple's part and sends the video. On hold since the
  native route works. Details in [docs/ARQUITECTURA.md](docs/ARQUITECTURA.md) (Spanish).

## Using it in the car
You need M.I.B. with the `mib1_carplay` screen in the green menu ([sd/README.md](sd/README.md)), an AMI to USB cable that
carries data (tested with Audi 4F0 051 510 Q) and your own MFi certificate. Do it **while parked**.

1. Prepare a USB stick with this layout:

   ```
   mib1/tarea.sh              ← tareas/tarea_carplay.sh
   mib1/carplay.sh            ← sd/menu_verde/mib1/carplay.sh
   mib1/bin/carplay_vivo      ← compiled (see below)
   mib1/certs/                ← certificate.p7b and identity.pk8
   mib1/resultados/           ← empty; the reports are copied here
   ```

2. In the car: **green menu → m.i.b → mib1_carplay → EJECUTAR TAREA DEL PENDRIVE** ("run the USB stick's task"), once. It
   copies the program and the certificate to the SD card and starts it.
3. Remove the stick and plug in the unlocked iPhone.
4. From then on, without the stick: **PRUEBA: programa propio** ("test: own program").

Knob: move and select. Short BACK: go back. Hold BACK for 1 second and release: switch between CarPlay and Audi. Without the
filter, stay on the green screen and use CarPlay's own back arrow instead of BACK.

### Without the green menu: knob filter and automatic start
⚠️ **This writes to internal memory.** It adds one line to the Audi menu's start script (`lsd.sh`), a folder in
`/mnt/app/mib1` and another in `/mnt/ols/mib1`. Tested on a single unit.

- While CarPlay is showing, the knob and BACK do not reach the Audi menu. If CarPlay closes, the menu gets them back after 3
  seconds.
- CarPlay starts when the MMI powers on, but not without the SD card inserted.
- **It undoes itself:** if the Audi menu does not come up, the next start is as from the factory, and after a second failure
  it switches itself off completely. Turning the car off right after turning it on counts as a failure.

Steps: `tests/menu_audi/prueba.sh` builds `filtro.jar`; `sd/interno/prepara.sh <your car's lsd.sh> <filtro.jar> <stick>/mib1/interno`
prepares the files. Then, as the stick's `mib1/tarea.sh` and in this order: `tareas/tarea_ensayo.sh` (a rehearsal, installs
nothing) and, only if everything passes, `tareas/tarea_instala_interno.sh`. To remove it, `tareas/tarea_quita_interno.sh`
(tested on a PC only).

**If something goes wrong**
- *"Thread is already started"* in the green menu: restart the MMI with MENU + knob pressed + top right button.
- Reports stay on the SD card (`mib1_carplay/`) and are copied automatically when you plug the stick back in.

## MFi certificate (native route)
Everyone has to use their own. It is two **private** files that are not in this repository:

- `certificate.p7b`: MFi accessory certificate (EC P-256).
- `identity.pk8`: PKCS#8 private key (EC P-256).

**Never commit them** (they are in `.gitignore`: `*.p7b`, `*.pk8`, `certs/`). Keep them outside the working tree. Installing
the daily-use version **copies them to the car's SD card**: whoever has the card has your key. Do not upload the SD card's
`mib1/pareja/` folder either; it holds the pairing with your iPhone. If the key leaks, anyone can impersonate your accessory,
and a revoked certificate stops working. To check on a PC that your files match and that ECDSA signing works:

```sh
./build/linux-debug/mfi_selftest /path/certificate.p7b /path/identity.pk8
```

It should end in OK without printing the private key. More in [docs/CARPLAY_NATIVO.md](docs/CARPLAY_NATIVO.md) (Spanish).

## Want to help?
- Architecture and native route: [docs/ARQUITECTURA.md](docs/ARQUITECTURA.md), [docs/CARPLAY_NATIVO.md](docs/CARPLAY_NATIVO.md) (Spanish)
- What to copy from your MMI, and how: [docs/EXTRACCION.md](docs/EXTRACCION.md) (Spanish)

## Building (PC)
You need CMake ≥ 3.16 and a C compiler. To talk to the adapter over USB, also `libusb-1.0`
(`sudo apt install libusb-1.0-0-dev`).

```sh
cmake --preset linux-debug
cmake --build --preset linux-debug
ctest --preset linux-debug
```

In **Visual Studio 2022** or **VS Code** (CMake Tools extension), open the folder and pick a preset. The `windows` preset
builds the libraries (including `mfi`), `mfi_selftest` and the tests; `ckl_dump` uses POSIX APIs, so on Windows build it
inside **WSL** or MSYS2.

### Testing the adapter on a PC (alternative route)
```sh
# Linux: permission for the adapter
echo 'SUBSYSTEM=="usb", ATTR{idVendor}=="1314", ATTR{idProduct}=="152*", MODE="0660", GROUP="plugdev"' \
  | sudo tee /etc/udev/rules.d/50-carlinkit.rules
./build/linux-debug/ckl_dump -o prueba -t 60   # pair the iPhone with the adapter over Bluetooth
ffplay prueba/video.h264
```

### Testing the CarPlay receiver on a PC
```sh
sh tests/airplay/prueba.sh <mbedtls-3.6.5> <lwip-2.2.0>   # a simulated iPhone against our AirPlay receiver
sh tests/menu_audi/prueba.sh                              # the Audi menu filter (needs ecj and java)
```

## Building for the MMI (QNX)
The MMI runs QNX 6.5 on ARMv7. **The QNX SDK is not needed**: `tools/qnx65/` builds with clang 18, `ld.lld` and
`gcc-arm-linux-gnueabi` (only its `libgcc` is used). Download the mbedTLS, FFmpeg and lwIP sources separately:

```sh
sh tools/compila_vivo.sh <mbedtls-3.6.5> <FFmpeg-n7.1.1> <lwip-2.2.0> bin/carplay_vivo   # CarPlay
sh tools/compila_sonda.sh <mbedtls-3.6.5> bin/sonda_nativa <lwip-2.2.0>                  # step-by-step diagnosis
```

What we know about the MMI's internals: [docs/MHIG_INTERNOS.md](docs/MHIG_INTERNOS.md) (Spanish).

## Layout
| Folder | Contents |
|---|---|
| `src/mib1` | Main programs: `carplay_vivo`, `espejo`, `carplay` and `sonda_nativa` |
| `src/carplay` | iAP2, NCM network with lwIP, and the AirPlay receiver |
| `src/mfi`, `src/pareja` | MFi certificate; trust and TLS with the iPhone |
| `src/transport` | USB on QNX |
| `src/entrada` | Knob and buttons |
| `src/menu_audi`, `sd/interno` | Audi menu filter and automatic start |
| `src/carlink` | Carlinkit adapter protocol |
| `sd/`, `tareas/` | Scripts for the SD card and the USB stick |
| `tests/`, `tools/` | PC tests and build tools |

## Branches
`main` is always what has been tested in the car. Each change goes in its own branch and is merged once it works there.

| Branch | Purpose |
|---|---|
| `feature/…` | Something new |
| `fix/…` | Fixing a bug |
| `perf/…` | Making it faster or smoother |

## Credits
- [josemalm32](https://github.com/josemalm32), for AAPlugin
  ([bmw-cic-androidauto](https://github.com/josemalm32/bmw-cic-androidauto)): the idea of integrating the phone as a native
  part of the head unit comes from there.

Third-party code and its authors are listed in [NOTICE.md](NOTICE.md).

## License
> **This project is free. If someone charged you for it, you can get it here at no cost.**

- **The knob filter, the installer and the documentation:** [PolyForm Noncommercial 1.0.0](LICENSE.md). Free to use, study,
  modify and share for any **noncommercial** purpose. Selling it, selling it pre-installed, or including it in a paid product
  or service requires written permission from [W4t3n](https://github.com/W4t3n).
- **CarPlay (`carplay_vivo`) and the rest of the code:** [GPL-3.0](LICENSES/GPL-3.0.txt), because it includes code from another
  project under that license. Anyone who distributes it must provide the source code and let others share it for free.

Which file has which license: [NOTICE.md](NOTICE.md).

## Disclaimer
Experimental project, not affiliated with or endorsed by Audi, Harman or Apple. Names are trademarks of their owners. It
modifies the MMI's software and uses undocumented internal functions. Use it at your own risk and do not operate the screen
while driving.
