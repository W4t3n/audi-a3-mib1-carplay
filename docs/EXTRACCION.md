# Qué sacar de la MMI y cómo

Objetivo: conseguir el software de **tu propia** MMI (MIB1 High, `MHIG_EU_AU_P1048`)
para hacer la ingeniería inversa, sin estropear nada.

> ⚠️ Lee todo antes de empezar. Un MIB1 que se queda a medias en un flasheo es una
> avería cara. Las fases A y B no tocan la unidad. La fase C sí escribe en ella.

## Reglas de seguridad (siempre)
- **Batería**: mejor con cargador o mantenedor conectado. M.I.B. avisa de que un corte de
  corriente durante un flasheo deja la unidad inservible. Con una batería nueva se puede
  hacer sin cargador si: llegas de un trayecto de 30–40 min, apagas luces, clima,
  asientos calefactables y luneta, cierras puertas y maletero, y no empiezas si el coche
  avisa de batería baja o ahorro de energía.
- **Motor apagado**, contacto puesto, nadie abriendo puertas ni tocando nada.
- En los menús ocultos **nunca** pulses nada llamado *Bootloader*.
- No actualices el firmware (p. ej. a K1555) "por si acaso". Trabajamos sobre P1048.
- No uses funciones de M.I.B. de *patch*, *flash* o *FEC*: en MHIG están en fase alfa.
  Solo **backup**.

## Fase A — Datos sin tocar nada (5 minutos)
Haz fotos de estas pantallas y anota:
1. **Versión de software** (Ajustes → Información de versión): `MHIG_EU_AU_P1048` y el
   número **MU** si aparece.
2. **Número de pieza** de la unidad (etiqueta de la MMI en la guantera o en la pantalla
   de versiones): empieza por `8V0 035 ...` o similar.
3. ¿Tienes **Audi connect** / punto de acceso **WLAN** en el menú?
4. **Puerto USB**: dónde está (guantera, reposabrazos) y qué conector tiene (USB-A,
   cable AMI con micro-USB, Lightning…). Foto del conector.
5. Si el coche tiene **cámara trasera** u otros extras (para saber qué entradas de vídeo
   existen).

## Fase B-rápida — Probar el autoarranque de M.I.B. (sin herramienta OBD)
La guía de M.I.B. describe una **instalación automática**: si en la raíz de la SD hay un
fichero `Swdlautorun.txt`, la unidad entra sola en modo actualización ~60 s después de
meter la tarjeta. **Está documentado para MIB2 (MHI2); en MHIG no está confirmado.**
Probarlo no cuesta nada: si no arranca en 2–3 minutos, se saca la SD y se sigue con la
fase B normal.

1. SD de tamaño completo (no microSD), ≥ 4 GB, **recién formateada en FAT32**.
2. Descarga M.I.B. de su página oficial de GitHub (sección *Releases*) y descomprime.
3. Copia **todo** a la raíz de la SD (`metainfo2.txt` tiene que quedar en la raíz).
4. Renombra `_Swdlautorun.txt` → **`Swdlautorun.txt`**. No hace falta copiar *patches*.
5. En el coche (reglas de seguridad de arriba): MMI encendida y arrancada del todo.
6. Mete la SD en **SD1** (la izquierda) y espera.
   - **Si se reinicia en modo actualización**: no toques nada. Tarda 5–10 min y se
     reinicia unas 3 veces. Al final, en la pantalla *Start diagnostic tester…* pulsa
     **CANCEL**. M.I.B. crea solo un **backup básico** en `backup/` de la SD.
   - **Si no pasa nada en 2–3 min**: saca la SD. MHIG no admite el autoarranque → fase B.
7. Después: menú verde → **m.i.b** → *Backup* (completo) y *SVM fix* (borra el aviso de
   versión de software que puede aparecer en el módulo 5F tras instalar).

## Fase B — Activar el modo desarrollador (no flashea nada)

### B0. Menú rojo SIN herramienta (probar primero)
Según los boletines técnicos de Audi (NHTSA, TSB A3 2015–2019), en el **A3 MIB1** el
**menú rojo** (Red Engineering Menu) se abre así, sin codificar nada:
1. MMI encendida y arrancada del todo (espera 1–2 min).
2. Pulsa y **mantén BACK**.
3. Sin soltar BACK, pulsa y mantén el **botón de arriba a la izquierda** ("noroeste")
   de los cuatro que rodean la ruleta.
4. Mantén los dos **5–10 segundos**. Para salir, la misma combinación.

Si se abre el menú rojo → instala M.I.B. desde ahí: **UPDATE → SD1 → "M.I.B. Launcher"
→ marcar → START** (ver fase C). M.I.B. activa el menú verde durante la instalación, así
que **no hace falta Vgate ni Car Scanner**.

Si no se abre → insiste (MMI arrancada del todo, BACK primero, mantener) y, si sigue sin abrir, B1.
(En la unidad de desarrollo FUNCIONÓ sin codificar, aunque no a la primera.)

Menú verde (tras instalar M.I.B.): **BACK + botón de abajo a la izquierda**.

(Pulsar brevemente ruleta + arriba a la derecha + MENU reinicia la MMI; no pasa nada.)

### B1. Activarlo con Vgate iCar Pro 2S + Car Scanner
1. Instala **Car Scanner ELM OBD2** de *Stanislav Svistunov*
   (https://apps.apple.com/app/id1259933623). Ojo con las imitaciones.
2. Enchufa el Vgate en la toma OBD (bajo el volante, lado izquierdo), contacto puesto,
   motor apagado. En la app: Ajustes → Adaptador → Bluetooth LE → elige el Vgate → Conectar.
3. Entra en **Codificación / Servicio** (Coding & Service). Elige la plataforma **MQB**
   si te la pide.
4. **Primero la copia**: *Backup copy of unit 5F*. Guárdala; es tu vuelta atrás.
5. Busca **Multimedia developer mode activation** → **activar**.
   Si para eso pide la versión Pro, compra **"Car Scanner Pro (forever)"** (pago único).
6. Si la app lo pide, usa *Restart multimedia system*; si no, reinicia la MMI.
7. Desenchufa el Vgate al terminar.

Alternativa: que lo haga alguien con VCDS u OBDeleven → módulo **5F**, Adaptación,
*Developer mode* → activado.

### B2. Comprobar
Entra en el **menú verde** y en el **menú rojo** con las combinaciones de B0.
📸 Haz foto de cada pantalla de los dos menús (no cambies nada).

## Fase C — Instalar M.I.B. (edición MHIG) y hacer el backup
M.I.B. es una herramienta abierta (GPL) para Harman MHIG y MHI2. En MHIG funcionan la
activación de GEM y el **backup estándar**; el resto está en pruebas.

1. Tarjeta **SD vacía**, formateada **FAT32**, sin protección de escritura.
2. Descarga M.I.B. **solo** de su repositorio oficial:
   https://github.com/Mr-MIBonk/M.I.B._More-Incredible-Bash (la versión con soporte MHIG).
   Copia su contenido a la raíz de la SD.
3. Mete la SD en la ranura **SD1**.
4. Menú rojo → **UPDATE** → SD → *M.I.B. Launcher* → **START**.
   La unidad se reinicia varias veces. No toques nada hasta que termine.
5. Entra en el menú verde → **M.I.B.** → opción de **Backup**.
6. Cuando termine, saca la SD y **copia todo su contenido al ordenador** (y guarda una
   segunda copia en otro sitio).

**Esto es lo que necesito**: la carpeta de backup completa. Súbela al proyecto o
conecta la carpeta del ordenador desde la app de Claude.

## Fase D — Inventario del sistema (cuando tengamos shell)
`scripts/mib/inventario.sh` saca listados de procesos, librerías, dispositivos, USB,
red y configuración a la SD. **Solo lee**: no copia el firmware ni contraseñas.

Para ejecutarlo hace falta una consola en la MMI. Hay dos caminos y elegiremos uno
cuando veamos qué ofrece M.I.B. en tu unidad:
- desde el propio menú de M.I.B., si permite lanzar un script de la SD;
- por **telnet** con un adaptador USB-Ethernet **D-Link DUB-E100** (el método
  "D-Link" de MIB High) o por **UART**.

```
ksh /fs/sda0/inventario.sh        # la ruta de la SD puede variar; el script la busca solo
```

## Qué me mandas al final
| Qué | De dónde | Para qué |
|---|---|---|
| Fotos de la fase A | Pantalla y etiquetas | Identificar hardware exacto |
| Fotos de los menús verde/rojo | Fase B | Ver opciones y versión de GEM |
| Carpeta de backup de M.I.B. | Fase C | **Ingeniería inversa** de la HMI, vídeo y USB |
| Carpeta `mib1_inventario_*` | Fase D | Mapa del sistema en marcha |
