#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Prueba en el PC los programas de la MMI contra librerias de mentira.
# Uso: tests/sim/prueba.sh [video.h264]
# MBEDTLS=<carpeta mbedtls-3.6.5> FFMPEG=<carpeta FFmpeg-n7.1.1> (las fuentes no van en el repositorio): sin ellas no se
# prueba el programa espejo
set -e
D=$(cd "$(dirname "$0")" && pwd); R=$D/../..; T=$(mktemp -d); V=$1; F=0
CC="gcc -g -O1 -w -fsanitize=address,undefined -fno-sanitize=alignment"
gcc -g -w -shared -fPIC -o $T/libnvomx.so $D/falso_omx.c -lpthread
gcc -g -w -shared -fPIC -o $T/libusbdi.so.2 $D/falso_usbdi.c -lpthread
$CC -I$D -o $T/omx $R/src/mmi_omx_prueba/omx_prueba.c -ldl
$CC -I$D -o $T/usb $R/src/mmi_usb_abre/usb_abre.c -ldl
gcc -g -w -shared -fPIC -Wl,-soname,libsim.so -o $T/libsim.so $D/falso_egl.c
for l in EGL KD GLESv2; do ln -s libsim.so $T/lib$l.so; done
$CC -I$D -o $T/gfx $R/src/mmi_gfx_sondeo/gfx_sondeo.c -ldl
export LD_LIBRARY_PATH=$T ASAN_OPTIONS=detect_leaks=0
mira() { if grep -q "$2" $T/s; then echo "ok    $1"; else echo "FALLO $1"; cat $T/s; F=1; fi; }
if [ -n "$V" ]; then
  o() { SIM_OMX=$1 timeout 60 $T/omx $T 30 decodifica $V $T/f.yuv $2 > $T/s 2>&1 || true; }
  o "" normal;      mira "video normal"                 "VIDEO OK: enviadas=\([0-9]*\) imagenes, recibidas=\1,.*EOS"; mira "  cierre" "estado final: Loaded"
  o "" csd;         mira "video con csd"                "VIDEO OK: enviadas=\([0-9]*\) imagenes, recibidas=\1,.*EOS"
  o cambio normal;  mira "cambio de puerto"             "VIDEO OK: enviadas=\([0-9]*\) imagenes, recibidas=\1,.*EOS"; mira "  cierre" "estado final: Loaded"
  o solo_csd normal; mira "decodificador que exige csd: normal no da imagen" "SIN IMAGENES"
  o solo_csd csd;   mira "decodificador que exige csd: con csd si" "VIDEO OK"
  o mudo normal;    mira "decodificador mudo"           "SIN IMAGENES"; mira "  cierre" "estado final: Loaded"
  o error normal;   mira "error del componente"         "EVENTO DE ERROR.*80001011"; mira "  cierre" "estado final: Loaded"
fi
u() { SIM_USB=$1 timeout 60 $T/usb $T 5 ptp > $T/s 2>&1 || true; }
u "";    mira "movil PTP" "RESULTADO: BULK OK"; mira "  datos" 'fabricante="Falso Inc." modelo="Movil" version="18.1"'; mira "  datos no vacios" "primeros bytes"
u carrera; mira "movil PTP con la MMI cambiando la configuracion a la vez" "RESULTADO: BULK OK"
SIM_USB=pen timeout 60 $T/usb $T 5 bulk > $T/s 2>&1 || true; mira "pendrive INQUIRY" "RESULTADO: BULK OK"
u largo; mira "movil PTP, respuesta de mas de 2048 bytes" "RESULTADO: BULK OK"; mira "  datos" 'modelo="Movil"'
u mudo;  mira "movil que no contesta" "SIN RESPUESTA VALIDA"
$T/gfx $T 20 egl > $T/s 2>&1; mira "EGL" "RESULTADO: EGL OK"
$T/gfx $T 20 ventana 9999 > $T/s 2>&1; mira "ventana" "RESULTADO: VENTANA OK"
# ruleta: el programa contra un RCC de mentira que solo admite los mensajes permitidos
$CC -I$D -o $T/teclas $R/src/mmi_teclas/teclas.c $R/src/entrada/dsi_teclas.c $R/src/entrada/dsi_red.c -ldl -lpthread
P=21400
k() { P=$((P+1)); python3 $D/falso_mibroot.py $P $1 > $T/srv 2>&1 & h=$!; sleep 0.4
      timeout 60 $T/teclas $T $2 $3 $4 127.0.0.1 $P > $T/s 2>&1 || true; wait $h || true; cat $T/srv >> $T/s; }
k normal 1 saludo sin;    mira "ruleta: saludo" "RESULTADO: SALUDO OK"; mira "  servidor" "CLIENTE BIEN, solo saludo"
k normal 1 servicio sin;  mira "ruleta: servicio" "RESULTADO: SERVICIO OK"; mira "  servidor" "CLIENTE BIEN, solo servicio"
C="CUENTA: derecha 5, izquierda 5, pulsaciones 3, otros .*primer giro: DERECHA"
k normal 3 escucha 9999;  mira "ruleta: escucha, con ventana" "RESULTADO: RULETA OK"; mira "  cuenta" "$C"; mira "  servidor" "CLIENTE BIEN, todo servido"
                          mira "  ventana" "ventana: [1-9][0-9]* imagenes, 0 fallos"; mira "  BACK" "BACK.*CarPlay: ATRAS x1"; mira "  MENU largo" "MENU.*valor=3.*CarPlay: INICIO x1"
k trozos 3 escucha sin;   mira "ruleta: bytes de uno en uno" "RESULTADO: RULETA OK"; mira "  cuenta" "$C"
k ruido 3 escucha sin;    mira "ruleta: mensajes desconocidos y ping" "RESULTADO: RULETA OK"; mira "  cuenta" "$C"; mira "  servidor" "CLIENTE BIEN, todo servido"
k solo_lista 3 escucha sin; mira "ruleta: RCC que no hace caso" "RESULTADO: SIN EVENTOS"; mira "  sin avisos" "AVISOS recibidos: 0"
k solo_lista 3 escucha_lista sin; mira "ruleta: segundo intento con lista" "RESULTADO: RULETA OK"
k corta 5 escucha 9999;   mira "ruleta: el RCC corta a mitad" "ESCUCHA CORTADO: el RCC ha cerrado"; mira "  lo contado no se pierde" "derecha 5"
k mudo 1 saludo sin;      mira "ruleta: RCC mudo" "SALUDO NO: el RCC no contesta"
k cierra 1 saludo sin;    mira "ruleta: RCC que cierra" "SALUDO NO: el RCC ha cerrado"
k rechaza 1 servicio sin; mira "ruleta: RCC que rechaza" "SERVICIO NO:.*REJECT"
k sin_servicio 1 servicio sin; mira "ruleta: sin servicio" "SERVICIO NO:.*STUB_FAILED"
k enorme 1 saludo sin;    mira "ruleta: longitud absurda" "SALUDO NO: trama demasiado larga"
timeout 60 $T/teclas $T 1 saludo sin 127.0.0.1 21499 > $T/s 2>&1 || true; mira "ruleta: nadie escucha" "SALUDO NO: no conecta"
# programa principal, con el adaptador de mentira por dentro y como si fuera un Carlinkit por USB
if python3 -c 'import PIL' 2>/dev/null && command -v ffmpeg >/dev/null; then
  python3 $R/tools/media/gen_sim.py $T/menu.sim base >/dev/null
  $CC -I$D -o $T/carplay $R/src/mib1/carplay.c $R/src/mib1/adaptador_sim.c $R/src/transport/ckl_transport_qnx.c $R/src/carlink/ckl_proto.c \
      $R/src/carlink/ckl_session.c $R/src/entrada/dsi_teclas.c $R/src/entrada/dsi_red.c -ldl -lpthread
  mkdir $T/u; gcc -g -w -I$D -shared -fPIC -o $T/u/libusbdi.so.2 $D/falso_usb_carlink.c $R/src/mib1/adaptador_sim.c $R/src/carlink/ckl_proto.c -lpthread
  c() { P=$((P+1)); s=$1; shift; python3 $D/falso_mibroot.py $P $1 > $T/srv 2>&1 & h=$!; sleep 0.4; shift
        LD_LIBRARY_PATH=$T/u:$T timeout 60 $T/carplay $T $s "$@" ruleta=127.0.0.1:$P > $T/s 2>&1 || true; wait $h || true; cat $T/srv >> $T/s; }
  c 15 carplay sim:$T/menu.sim;  mira "carplay: paseo completo" "RESULTADO: TODO OK"; mira "  ordenes" "avisos 20, ordenes 14"; mira "  todas se ven" "RESPUESTA: 11 giros"
                                 mira "  va a Audi y vuelve" "ventanas 2, fallos 0"; mira "  lo de Audi no llega a CarPlay" "giro RULETA 1 (para Audi)"; mira "  servidor" "CLIENTE BIEN, paseo terminado"
  export SIM_USB_MENU=$T/menu.sim
  c 15 carplay usb;              mira "carplay por USB: paseo completo" "RESULTADO: TODO OK"; mira "  ordenes" "avisos 20, ordenes 14"; mira "  suelta el adaptador" "USB: adaptador cerrado"
  SIM_USB_QUITA=2500 c 8 mudo usb; mira "carplay por USB: se desenchufa y vuelve" "ventanas 2, fallos 0"; mira "  dos sesiones" "sesion terminada"
  SIM_USB=otro c 3 mudo usb;     mira "carplay por USB: solo hay un pendrive" "RESULTADO: SIN VIDEO"
  SIM_USB=mudo c 4 mudo usb;     mira "carplay por USB: adaptador mudo" "RESULTADO: SIN VIDEO"; mira "  lo suelta bien" "USB: adaptador cerrado"
  SIM_OMX=error c 4 mudo sim:$T/menu.sim; mira "carplay: el chip falla" "RESULTADO: FALLO en el chip de video"; mira "  quita la ventana" "ventana cerrada -> 0"
  SIM_OMX=cambio c 4 mudo sim:$T/menu.sim; mira "carplay: cambio de puerto en marcha" "RITMO: [23][0-9]"
  c 3 cierra sim:$T/menu.sim;    mira "carplay: sin ruleta sigue el video" "RESULTADO: VIDEO OK, SIN RULETA"
  c 3 mudo sim:/no/existe;       mira "carplay: falta el fichero" "RESULTADO: FALLO en el adaptador"
fi
# el iPhone por cable: programa entero contra un iPhone enchufado de mentira
if command -v ffmpeg >/dev/null && [ -n "$MBEDTLS" ] && [ -n "$FFMPEG" ]; then
  sh $R/tools/qnx65/mbedtls.sh pc $MBEDTLS $T/libmbed.a >/dev/null
  sh $R/tools/qnx65/ffmpeg.sh pc $FFMPEG $T/ff >/dev/null
  echo 'void ff_aom_uninit_film_grain_params(void *s) { (void)s; }' > $T/ff_falta.c
  MB="-DMBEDTLS_CONFIG_FILE=<mbedtls_mmi.h> -I$R/tools/qnx65 -I$MBEDTLS/include -I$FFMPEG -I$T/ff"
  for x in "800 368x800" "1440 662x1440" "2000 1206x2622"; do set -- $x
    ffmpeg -loglevel error -y -f lavfi -i testsrc2=size=$2:rate=30 -frames:v 40 -c:v libx264 -profile:v high -bf 0 -refs 1 -g 20 -threads 1 $T/m$1.h264; done
  ffmpeg -loglevel error -y -f lavfi -i testsrc2=size=800x368:rate=30 -frames:v 40 -c:v libx264 -profile:v high -bf 0 -refs 1 -g 20 -threads 1 $T/h.h264
  cat $T/m800.h264 $T/h.h264 > $T/cambia.h264
  $CC $MB -I$D -o $T/espejo $R/src/mib1/espejo.c $R/src/espejo/qt_proto.c $R/src/transport/iphone_qnx.c $R/src/pareja/pareja.c $R/src/pareja/mux_apple.c $R/src/entrada/dsi_teclas.c $R/src/entrada/dsi_red.c $T/libmbed.a $T/ff_falta.c $T/ff/libavcodec/libavcodec.a $T/ff/libavutil/libavutil.a -lm -ldl -lpthread
  mkdir $T/i; gcc -g -w -I$D -shared -fPIC -o $T/i/libusbdi.so.2 $D/falso_usb_iphone.c $D/iphone_sim.c -lpthread
  # con el decodificador de verdad si estan las cabeceras de ffmpeg
  gcc -g -w -shared -fPIC -DCON_AVCODEC -o $T/i/libnvomx.so $D/falso_omx.c -lavcodec -lavutil -lpthread 2>/dev/null || cp $T/libnvomx.so $T/i/
  export SIM_IPHONE_H264=$T/m%u.h264
  i() { s=$1; shift; LD_LIBRARY_PATH=$T/i:$T timeout 90 $T/espejo $T $s ruleta=no "$@" > $T/s 2>&1 || true; }
  i 2;                           mira "espejo: iPhone enchufado" "RESULTADO: ESPEJO OK"; mira "  tamano" "pedido 800x800, manda 368x800"; mira "  lo devuelve a su modo" "orden 0x52 indice 0x0 -> 0"; mira "  sesion bien cerrada" "sesion cerrada (parado)"
  i 2 an=1440 al=1440;           mira "espejo: 662x1440" "manda 662x1440"; mira "  sale" "RESULTADO: ESPEJO OK"; mira "  sin fallos" "con fallos 0"
  i 2 chip=1;                    mira "espejo: con el chip" "RESULTADO: ESPEJO OK"
  SIM_COLOCA=cod i 2 chip=1 an=1440 al=1440; mira "espejo: con el chip, 662x1440 con relleno" "manda 662x1440"; mira "  sale" "RESULTADO: ESPEJO OK"
  i 2 chip=1 an=2000 al=2000;           mira "espejo: imagen demasiado grande" "RESULTADO: FALLO: la imagen que manda el movil es demasiado grande"
  SIM_IPHONE_H264=$T/cambia.h264 i 3; mira "espejo: gira el movil a mitad" "RESULTADO: ESPEJO OK"; mira "  varios formatos" "formatos [3-9]"; mira "  sin fallos" "con fallos 0"
  SIM_IPHONE_H264=$T/cambia.h264 i 3 chip=1; mira "espejo: gira a mitad, con el chip" "RESULTADO: ESPEJO OK"
  SIM_USB=nada i 2 espera=2;     mira "espejo: sin iPhone" "RESULTADO: NO HE VISTO NINGUN IPHONE"
  SIM_USB=sordo i 2 espera=25;   mira "espejo: no activa el modo" "RESULTADO: FALLO: el iPhone no activa el modo pantalla"
  SIM_IPHONE=mudo i 2 espera=60; mira "espejo: no saluda" "RESULTADO: FALLO: .* no saluda"
  SIM_IPHONE=espera i 2;         mira "espejo: espera a que saludemos" "RESULTADO: ESPEJO OK"
  SIM_IPHONE=callado i 2 espera=30; mira "espejo: saluda y se calla" "RESULTADO: ESPEJO OK"; mira "  insiste" "callado (.*): 1 lecturas con datos"
  SIM_IPHONE=raro i 2;           mira "espejo: mensajes desconocidos" "RESULTADO: ESPEJO OK"
  SIM_IPHONE=hevc i 2;           mira "espejo: otro tipo de video" "RESULTADO: FALLO: el movil manda un tipo de video"
  SIM_USB_ORDEN=nada i 2;         mira "espejo: la otra bandera" "RESULTADO: ESPEJO OK"
  SIM_USB_ATT=1 i 2;             mira "espejo: la interfaz hay que verla anunciada" "RESULTADO: ESPEJO OK"; mira "  reconectandose" "attach por la interfaz 1 -> 22"
  SIM_USB_OCUPADO=5 i 2;         mira "espejo: configuracion ocupada" "RESULTADO: ESPEJO OK"
  SIM_USB_QUITA=4000 i 7;        mira "espejo: se desenchufa y vuelve" "sesiones 2"; mira "  dos ventanas" "ventanas 2, fallos 0"
  SIM_OMX=error i 2 chip=1;             mira "espejo: el chip falla" "RESULTADO: FALLO: el chip de video"; mira "  quita la ventana" "ventana cerrada -> 0"
  SIM_OMX=cambio i 2 chip=1;            mira "espejo: cambio de puerto" "RESULTADO: ESPEJO OK"
  i 2 video=$T/m1440.h264;       mira "espejo: ensayo con fichero" "RESULTADO: ESPEJO OK"
  # "Confiar en este ordenador": l <modo del movil> <1: sin pareja guardada> <argumentos de i>
  head -c 64 /dev/urandom > $T/semilla; Q=24000
  l() { Q=$((Q+3)); q=$1; [ $2 = 1 ] && rm -rf $T/pareja.txt $T/ld; shift 2; python3 $D/falso_lockdown.py $Q $T/ld $q > $T/srv 2>&1 & h=$!; sleep 0.8
        SIM_LOCKDOWN=$Q i "$@" semilla=$T/semilla; kill $h 2>/dev/null || true; cat $T/srv >> $T/s; }
  l normal 1 2 pareja=$T/pareja.txt; mira "confianza: la primera vez" "RESULTADO: ESPEJO OK"; mira "  avisa al usuario" "AVISO: MIRA EL iPHONE"; mira "  sesion segura" "SESION SEGURA TLS"
  l normal 0 2 pareja=$T/pareja.txt; mira "confianza: ya emparejado" "RESULTADO: ESPEJO OK"; mira "  sin preguntar" "hay una pareja guardada"
  l olvida 0 2 pareja=$T/pareja.txt; mira "confianza: el movil lo ha olvidado" "RESULTADO: ESPEJO OK"; mira "  vuelve a pedirla" "InvalidHostID"
  l niega 1 2 pareja=$T/pareja.txt; mira "confianza: dice que no" "RESULTADO: FALLO: .* NO CONFIAR"
  l bloqueado 1 2 pareja=$T/pareja.txt; mira "confianza: movil bloqueado" "RESULTADO: ESPEJO OK"; mira "  avisa" "AVISO: DESBLOQUEA"
  l sordo 1 2 pareja=$T/pareja.txt; mira "confianza: no contesta a la primera" "RESULTADO: ESPEJO OK"
  l corta 1 2 pareja=$T/pareja.txt; mira "confianza: se corta a mitad" "RESULTADO: ESPEJO OK"
  l trozos 1 2 pareja=$T/pareja.txt; mira "confianza: paquetes troceados" "RESULTADO: ESPEJO OK"
  SIM_USB_QUITA=4500 l normal 1 2 pareja=$T/pareja.txt; mira "confianza: se va mientras pregunta" "RESULTADO: ESPEJO OK"
  SIM_QUEMADO=1 SIM_REINICIA=18000 l normal 0 2 pareja=$T/pareja.txt; mira "confianza: iPhone callado de antes, se reinicia" "RESULTADO: ESPEJO OK"; mira "  lo pide" "AVISO: SIN IMAGEN"
  SIM_QUEMADO=1 SIM_ARREGLA=config l normal 0 2 pareja=$T/pareja.txt; mira "confianza: callado, se arregla solo (configuracion)" "RESULTADO: ESPEJO OK"; mira "  sin tocarlo" "sin imagen, intento 1"
  SIM_QUEMADO=1 SIM_ARREGLA=reinicio l normal 0 2 pareja=$T/pareja.txt; mira "confianza: callado, se arregla solo (reiniciar USB)" "RESULTADO: ESPEJO OK"; mira "  sin tocarlo" "reiniciar la conexion -> 0"
  l normal 1 2 espera=20;            mira "confianza: sin pedirla, como en el coche" "RESULTADO: SIN IMAGEN"; mira "  saluda y se va" "el iPhone se ha ido"; ! grep -q "^MAL" $T/s || { echo "FALLO algo que un iPhone no aceptaria"; cat $T/s; F=1; }
  SIM_USB_RARO=60 i 3;           mira "espejo: lectura con estado raro" "estado 0xfffc19"; mira "  sigue sin cortes" "sesiones 1, saludos 1, cortes 0"
  SIM_USB_PIERDE=60 i 3;         mira "espejo: lectura con basura" "RESULTADO: ESPEJO OK"; mira "  no corta la sesion" "sesiones 1"
  # uso diario: sin limite de tiempo, con mensajes, y la marcha atras a los 6 s; se para con SIGTERM
  Q=$((Q+3)); rm -rf $T/pareja.txt $T/ld; python3 $D/falso_lockdown.py $Q $T/ld normal > $T/srv 2>&1 & h=$!
  P=$((P+3)); python3 $D/falso_rcc.py $P 14 3 > $T/srv2 2>&1 & h2=$!; sleep 0.8
  SIM_LOCKDOWN=$Q LD_LIBRARY_PATH=$T/i:$T $T/espejo $T 0 carteles=1 aparca=1 pareja=$T/pareja.txt semilla=$T/semilla ruleta=127.0.0.1:$P > $T/s 2>&1 & e=$!
  sleep 22; kill -15 $e; wait $e && echo "salida 0" >> $T/s; kill $h $h2 2>/dev/null; cat $T/srv $T/srv2 >> $T/s
  mira "espejo: uso diario" "RESULTADO: ESPEJO OK"; mira "  se despide al pararlo" "salida 0"; mira "  recien emparejado, empieza otra vez" "recien emparejado"
  mira "  marcha atras: pantalla para Audi, y vuelve" "ventanas 2, fallos 0"; mira "  cliente bien portado" "coche: CLIENTE BIEN"; ! grep -q "CLIENTE MAL\|^MAL" $T/s || { echo "FALLO se porta mal"; cat $T/s; F=1; }
  P=$((P+3)); python3 $D/falso_mibroot.py $P carplay > $T/srv 2>&1 & h=$!; sleep 0.4
  LD_LIBRARY_PATH=$T/i:$T timeout 60 $T/espejo $T 15 ruleta=127.0.0.1:$P > $T/s 2>&1 || true; wait $h || true
  mira "espejo: con la ruleta, va a Audi y vuelve" "ventanas 2, fallos 0"; mira "  avisos" "RULETA: OK, avisos 20"
fi
if [ -n "$V" ] && ldconfig -p | grep -q libGLESv2.so.2; then   # ver_video con OpenGL ES de verdad (Mesa)
  mkdir $T/m; gcc -w -shared -fPIC -o $T/m/libsim.so $D/mesa_egl.c -ldl; for l in EGL KD; do ln -s libsim.so $T/m/lib$l.so; done
  ln -s "$(ldconfig -p | awk '/libGLESv2.so.2/{print $NF;exit}')" $T/m/libGLESv2.so; cp $T/libnvomx.so $T/m/
  $CC -I$D -o $T/ver $R/src/mmi_ver_video/ver_video.c -ldl -lpthread
  LD_LIBRARY_PATH=$T/m LIBGL_ALWAYS_SOFTWARE=1 $T/ver $T 20 $V 16 > $T/s 2>&1 || true; mira "ver_video" "RESULTADO: FRANJAS Y VIDEO OK"
fi
rm -rf $T; exit $F
