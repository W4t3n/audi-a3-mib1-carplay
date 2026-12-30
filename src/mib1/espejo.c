/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - espejo: LA PANTALLA DEL iPHONE EN LA DEL COCHE, por cable y sin adaptador.
 *   espejo <carpeta> <seg> [an=800] [al=800] [espera=60] [capa=16] [ruleta=ip:puerto|no] [demo=1] [sps=igual] [graba=no]
 *          [pareja=<fichero>] [semilla=<fichero>] [nuevo=1]   con pareja: pide "Confiar" al iPhone y guarda ahi las claves (ver pareja.h)
 *          [chip=1]  con el chip de video en vez del procesador (estropea los bloques de mucha calidad)   [ritmo=30]
 *   espejo <carpeta> <seg> video=<fichero.h264> [giro=0|90|180|270] ...     ensayo sin movil: el video sale de un fichero, a 30 por segundo
 *
 * No es CarPlay: es una copia de lo que se ve en el movil (la misma funcion que usa QuickTime en un Mac),
 * y se maneja desde el movil. No necesita el chip de Apple. El sonido se queda en el movil.
 * Con la ruleta: girar = acercar o alejar; pulsar = girar la imagen 90 grados; BACK = como al principio;
 * BACK mantenido = ir a Audi y volver.
 *
 * Cuatro hilos: usb (iPhone y protocolo), blando (descodifica el video), principal (ventana, 8 MB de pila) y ruleta.
 * No se pierde ninguna imagen: si el chip no da abasto se retrasa el permiso y el movil manda menos.
 * <seg> cuenta desde la primera imagen; antes se esperan <espera> segundos a que lo enchufen.
 * Deja en la carpeta: espejo.txt (informe), espejo.h264 (el principio del video tal como llega: es lo que
 * habia en la pantalla del movil, privado) y espejo_tramas.txt (la conversacion, sin imagenes). */
#define VER_SIN_MAIN
#include "../mmi_ver_video/ver_video.c"
#include "chip.h"
#include "mando.h"
#include "blando.h"
#include "../espejo/qt_proto.h"
#include "../transport/iphone_qnx.h"
#include "../pareja/pareja.h"
#include "carteles.h"

static volatile int g_oculto, g_visible, g_movil;    /* a peticion del usuario; ventana puesta; hay sesion con video */
static const char *volatile g_fallo;
static const char *volatile g_fase = "esperando a que lo enchufen";
static unsigned g_pide_an = 800, g_pide_al = 800;
static int g_giro_fich = -1, g_demo, g_sps_igual, g_graba = 1, g_espera = 60;
static const char *g_dir, *g_fichero, *g_pareja, *g_semilla;

/* ---- lo que se guarda para mirarlo despues en casa ---- */
#define MAX_VIDEO (6u * 1024 * 1024)
#define MAX_TRAMAS (96u * 1024)
static u8 *g_vid; static u32 g_nvid;
static char *g_tra; static u32 g_ntra;
static int g_blando = 1, g_ritmo = 30;               /* descodificar con el procesador; imagenes por segundo que se piden */
static void apunta(const char *que, const u8 *t, u32 n)
{
    static const char hx[] = "0123456789abcdef";
    u32 i, m = n > 160 ? 160 : n;
    if (!g_tra || g_ntra + 48 + m * 2 > MAX_TRAMAS) return;
    g_ntra += (u32)snprintf(g_tra + g_ntra, 40, "%7u %s ", ya(), que);
    for (i = 0; i < m; i++) { g_tra[g_ntra++] = hx[t[i] >> 4]; g_tra[g_ntra++] = hx[t[i] & 15]; }
    g_tra[g_ntra++] = '\n';
}
static void guarda(const char *nom, const void *d, u32 n)
{
    char r[256];
    FILE *f;
    if (!n) return;
    snprintf(r, sizeof r, "%s/%s", g_dir, nom);
    f = fopen(r, "w");
    if (f) { fwrite(d, 1, n, f); fclose(f); }
}

/* ---- hilo del USB ---- */
#define NFMT 32
static qt_formato g_fmt[NFMT];                       /* formatos que han ido llegando; las imagenes llevan el numero */
static volatile int g_nfmt;
static volatile int g_debe;                          /* permisos que faltan por dar */
static volatile u32 g_t_llega;                       /* cuando llego la primera imagen */
static u32 g_perdidas, g_sesiones, g_saludos, g_saltos;
static int g_diario, g_carteles;                      /* seg=0: uso normal, sin limite de tiempo; mensajes en pantalla */
static int g_confia, g_otro_movil;                    /* nuevo=1: no usar el que ya estaba enchufado */
static int en_chip(void) { return (g_mi - g_mo + 256) % 256; }
static int en_vuelo(void) { return g_blando ? bl_pendientes() : en_chip(); }

static int qt_envia(void *u, const u8 *d, unsigned n) { (void)u; apunta(">", d, n); return iph_escribe(d, n); }
static uint64_t qt_reloj(void *u) { struct timespec t; (void)u; clock_gettime(0, &t); return (uint64_t)(u32)t.tv_sec * 1000000000u + (u32)t.tv_nsec; }
static void qt_nota(void *u, const char *q, const u8 *t, unsigned n) { (void)u; if (q[0] != 'A' && q[0] != 'S' && q[0] != 'P' && q[0] != 'R') LOG("%7u ms  %s\n", ya(), q); apunta("<", t, n); }
/* mensajes en la pantalla del coche mientras no hay imagen del movil; ms = 0: hasta que se cambie */
static volatile int g_cartel; static volatile u32 g_cartel_fin;
static void cartel(int c, u32 ms) { g_cartel_fin = ms ? (ya() + ms) | 1 : 0; BARRERA(); g_cartel = c; }
static int cartel_ya(void) { int c = g_cartel; u32 f = g_cartel_fin; return !g_carteles || (f && (int)(ya() - f) >= 0) ? C_NADA : c; }

static int g_fmt_ya; static u32 g_cambios;           /* el de ahora; veces que ha cambiado */
static void qt_fmt(void *u, const qt_formato *f)
{
    int i;
    (void)u;
    LOG("%7u ms  FORMATO %s %ux%u; en el H.264: visible %ux%u, codificado %ux%u, perfil %u, nivel %u, refs %u, %s, color %s matriz %u%s\n", ya(),
        f->codec, f->ancho, f->alto, f->an_vis, f->al_vis, f->an_cod, f->al_cod, f->perfil, f->nivel, f->refs, f->cabac == 2 ? "?" : f->cabac ? "CABAC" : "CAVLC",
        f->rango_completo ? "completo" : "limitado", f->matriz, f->espera_orden ? ", sin aviso de orden" : "");
    if (!f->vale) { g_fallo = "el movil manda un tipo de video que no se entiende"; g_salir = 1; return; }
    g_cambios++;
    for (i = 0; i < g_nfmt; i++) if (!memcmp(&g_fmt[i], f, sizeof *f)) { g_fmt_ya = i; return; }
    i = g_nfmt < NFMT ? g_nfmt : (g_fmt_ya + 1) % NFMT;
    memcpy(&g_fmt[i], f, sizeof *f);
    BARRERA();
    g_fmt_ya = i;
    if (g_nfmt < NFMT) g_nfmt++;
}
static void qt_img(void *u, const qt_imagen *i)
{
    static int ult_giro = -9;
    int n = (g_auh + 1) % NAU, giro = i->giro > 0 ? (i->giro == 90 ? 1 : i->giro == 180 ? 2 : 3) : 0;
    au_t *a = &g_au[g_auh];
    (void)u;
    g_debe++;
    g_rx++; g_bytes_rx += i->len;
    if (!g_t_llega) { u32 t = ya(); g_t_llega = t ? t : 1; LOG("%7u ms  LLEGA VIDEO del iPhone\n", ya()); }
    if (i->giro != ult_giro) { ult_giro = i->giro; LOG("%7u ms  el movil dice que se gire %d grados\n", ya(), i->giro); }
    if (g_vid && g_nvid + i->len <= MAX_VIDEO) { memcpy(g_vid + g_nvid, i->h264, i->len); g_nvid += i->len; }
    if (g_falta_idr && !i->clave) { g_perdidas++; return; }
    if (n == g_aut || !(a->p = (u8 *)malloc(i->len))) { g_perdidas++; g_falta_idr = 1; return; }
    g_falta_idr = 0;
    memcpy(a->p, i->h264, i->len);
    a->len = i->len; a->hecho = 0; a->idr = i->clave; a->formato = g_fmt_ya;
    a->marca = (ya() & 0x3fffffffu) | (u32)giro << 30;        /* cuando ha llegado y como hay que girarla */
    BARRERA();
    g_auh = n;
    if (!g_movil) g_cartel = C_NADA;
    g_movil = 1;
}
static void log_usb(const char *t) { static int medio; if (medio) LOG("%s", t); else LOG("%7u ms  %s", ya(), t); medio = t[0] && t[strlen(t) - 1] != '\n'; }

/* avisos para quien esta en el coche: el guion los va ensenando */
static void aviso(const char *t)
{
    static int n;
    char f[24];
    LOG("%7u ms  AVISO: %s\n", ya(), t);
    if (strstr(t, "CONFIAR")) cartel(C_CONFIA, 0);
    else if (strstr(t, "DESBLOQUEA")) cartel(C_DESBLOQUEA, 0);
    else if (strstr(t, "HECHO")) cartel(C_CONECTA, 20000);
    if (g_diario) return;
    snprintf(f, sizeof f, "aviso_%d", ++n);
    guarda(f, t, (u32)strlen(t));
}
static void nota_par(const char *t) { log_usb(t); }
static int sigue(void) { return !g_salir; }
static unsigned reloj_par(void) { return ya(); }

/* consigue que el iPhone confie en el coche. 1 = hecho; 0 = otra vez; -1 = no hay manera (g_fallo) */
static mux_t g_mux;
static int g_negado;
static int g_mux_listo;                              /* ya ha saludado en esta conexion */
static int confianza(void)
{
    static const mux_cb cb = { NULL, iph_glee, iph_gescribe, reloj_par, nota_par };
    static int mudo;
    int r;
    if (!g_mux_listo) {
        mux_prepara(&g_mux, &cb);
        r = mux_saluda(&g_mux, 3000);
        if (r < 0) return 0;
        if (!r) {
            LOG("%7u ms  el canal de gestion no contesta\n", ya());
            if (++mudo == 1) { iph_otra_vez(); iph_suelta(0); return 0; }
            if (mudo > 3) { g_fallo = "el iPhone no contesta en el canal de gestion"; return -1; }
            mux_supon(&g_mux);
        }
        g_mux_listo = 1;
    }
    g_fase = "esperando la confianza del iPhone";
    r = pareja_confia(&g_mux, 120000);
    if (r == PAR_OK) { g_confia = 1; return 1; }
    if (r == PAR_NEGADO) { g_negado = g_diario; g_fallo = "en el iPhone se ha pulsado NO CONFIAR"; return -1; }
    if (r == PAR_MAL) { g_fallo = "el iPhone no acepta el emparejamiento"; return -1; }
    return 0;
}

static void *hilo_usb(void *nada)
{
    static const qt_cb cb = { NULL, qt_envia, qt_reloj, qt_fmt, qt_img, qt_nota };
    static u8 b[16384];
    static qt_sesion s;
    int r, n = 0, toques, mudas = 0, sin_nada = 0, se_fue, habia = 0, nueva_hecha = 0;
    u32 saltos, t_fuera = 0;
    u32 t0, t1, t_oido = 0, crudas = 0, t_pide = 0;
    unsigned nl, nv;
    (void)nada;
    if (g_pareja) {
        par_cb pc = { g_pareja, g_semilla, nota_par, aviso, sigue, espera_ms, reloj_par };
        if (!pareja_claves(&pc)) { g_fallo = "no puedo crear las claves"; g_salir = 1; return NULL; }
    }
    if (g_otro_movil) iph_espera_otro(1);
    if (!iph_inicia(log_usb)) { g_fallo = "el USB de la MMI"; g_salir = 1; return NULL; }
    while (!g_salir) {
        if (iph_hay() != habia) {
            habia = !habia;
            t_fuera = ya();
            if (habia && g_cartel != C_CONFIA && g_cartel != C_DESBLOQUEA) cartel(C_CONECTA, 20000);
        }
        if (!habia && t_fuera && ya() - t_fuera > 2000) {      /* al cambiar de modo sale y vuelve a entrar en menos de 1 s */
            t_fuera = 0;
            g_oculto = 0;                            /* la proxima vez, que se vea */
            if (g_cartel == C_CONECTA || g_cartel == C_CONFIA || g_cartel == C_DESBLOQUEA) cartel(C_NADA, 0);
        }
        r = iph_gestion();
        if (r < 0) { g_fallo = iph_fallo(); g_salir = 1; break; }
        if (!r) { g_mux_listo = 0; espera_ms(30); continue; }
        if (g_pareja) {
            r = g_confia ? 1 : confianza();
            if (r < 0 && g_negado) {                 /* ha dicho que no: esperar a que lo vuelva a enchufar */
                g_negado = 0; g_fallo = NULL;
                cartel(C_NEGADO, 20000);
                iph_suelta(1); iph_espera_otro(0); g_mux_listo = 0;
                continue;
            }
            if (r < 0) { g_salir = 1; break; }
            if (r && pareja_nueva() && !nueva_hecha) {   /* recien emparejado, el saludo de antes no vale: empezar de nuevo (ronda 20) */
                nueva_hecha = 1;
                LOG("%7u ms  recien emparejado: se empieza otra vez\n", ya());
                iph_suelta(0); iph_otra_vez(); g_confia = g_mux_listo = 0;
                continue;
            }
            if (!r) {
                if (!iph_sigue() || g_mux.roto) { iph_suelta(0); g_mux_listo = 0; }
                espera_ms(200);
                continue;
            }
        }
        r = iph_pantalla();
        if (r < 0) { g_fallo = iph_fallo(); g_salir = 1; break; }
        if (!r) { if (!iph_sigue()) { iph_suelta(0); g_confia = g_mux_listo = 0; } espera_ms(30); continue; }
        g_sesiones++;
        g_fase = "abierto, esperando su saludo";
        qt_inicia(&s, &cb, g_pide_an, g_pide_al, g_demo);
        s.sps_tal_cual = g_sps_igual;
        g_debe = 0; g_falta_idr = 1; toques = 0; saltos = 0;
        t0 = t_oido = ya();
        while (!g_salir) {
            n = iph_lee(b, sizeof b, 10);
            if (g_pareja && n >= 0 && !g_mux.roto) mux_atiende(&g_mux);
            if (n < 0) { LOG("%7u ms  el iPhone se ha ido o no responde\n", ya()); break; }
            if (n > 0) { t_oido = ya(); if (crudas < 60) { crudas++; apunta("crudo", b, (u32)n); } }
            if (n > 0 && qt_recibe(&s, b, (unsigned)n)) { LOG("%7u ms  sesion rota: %s\n", ya(), s.error); break; }
            if (s.saltos != saltos) { saltos = s.saltos; g_saltos++; g_debe++; LOG("%7u ms  se ha perdido un trozo; se sigue\n", ya()); }
            if (s.estado != QT_ESPERA_PING && !mudas) { mudas = -1; g_saludos++; g_fase = "ha saludado, negociando"; LOG("%7u ms  EL iPHONE SALUDA\n", ya()); }
            if (s.estado == QT_ESPERA_PING) {
                t1 = ya() - t0;
                /* si no lee lo que le mandamos no se corta: puede que salude mas tarde */
                if ((toques == 0 && t1 > 500) || (toques == 1 && t1 > 2500)) { toques++; iph_empujon(); if (qt_ping(&s)) { LOG("%7u ms  no nos hace caso todavia\n", ya()); s.estado = QT_ESPERA_PING; } }
                if (t1 > (g_pareja ? 4000u : 20000u)) { LOG("%7u ms  no saluda\n", ya()); if (mudas >= 0) mudas++; break; }
            } else if (!s.imagenes && ya() - t_oido > 4000 && toques < 6) {
                /* ha saludado y se ha callado: insistir de dos maneras, sin cortar la sesion */
                toques++; t_oido = ya();
                iph_cuentas(&nl, &nv);
                LOG("%7u ms  callado (%s): %u lecturas con datos, %u sin nada\n", ya(), qt_nombre_estado(s.estado), nl, nv);
                if (toques == 1 && g_pareja) pareja_servicio("com.apple.coremedia.valeria.allow");
                if (toques & 1) iph_empujon(); else qt_ping(&s);
                if (s.estado == QT_MAL) s.estado = QT_ESPERA_RELOJ;
            } else if (g_pareja && !s.imagenes && toques >= 6 && ya() - t_oido > 4000) {
                LOG("%7u ms  sigue callado\n", ya());
                break;
            }
            /* como mucho tres imagenes entre la cola y el chip: el resto espera en el movil */
            while (g_debe > 0 && cola() + en_vuelo() < 3 && (!g_blando || (int)(ya() - t_pide) >= 0)) {
                g_debe--;
                if (g_blando) { t_pide += 1000u / (u32)g_ritmo; if ((int)(ya() - t_pide) > 100) t_pide = ya(); }     /* sin pasarse del ritmo */
                if (qt_pide(&s)) break;
            }
        }
        g_movil = 0;
        qt_para(&s);
        for (t1 = ya(); s.estado == QT_PARANDO && ya() - t1 < 700;) { n = iph_lee(b, sizeof b, 20); if (n < 0 || (n > 0 && qt_recibe(&s, b, (unsigned)n))) break; }
        LOG("%7u ms  sesion cerrada (%s): %u tramas, %u imagenes, %u completas, %u permisos, %u raras\n", ya(), qt_nombre_estado(s.estado), s.tramas, s.imagenes, s.claves, s.pedidas, s.raras);
        t1 = s.imagenes;
        qt_libera(&s);
        iph_cierra();
        se_fue = !iph_sigue();
        if (!iph_sigue() || g_mux.roto || n < 0) { iph_suelta(0); g_confia = g_mux_listo = 0; }
        if (t1) sin_nada = 0;
        else if (g_pareja && !g_salir) {
            /* no saluda, o saluda y se calla: probar a devolverlo a la vida sin tocarlo, de menos a mas */
            sin_nada++;
            g_confia = g_mux_listo = 0; mudas = 0;
            LOG("%7u ms  sin imagen, intento %d\n", ya(), sin_nada);
            if (sin_nada % 3 == 1) { iph_suelta(0); iph_otra_vez(); }                       /* elegir otra vez la configuracion */
            else if (sin_nada % 3 == 2) { if (!iph_reinicia()) { iph_suelta(0); iph_otra_vez(); } }
            else {
                iph_suelta(1);
                if (!se_fue) iph_espera_otro(0);
                aviso(sin_nada == 3 ? "SIN IMAGEN. Desenchufa el iPhone y enchufalo otra vez." : "SIN IMAGEN. REINICIA el iPhone y enchufalo otra vez.");
                cartel(sin_nada == 3 ? C_ENCHUFA : C_REINICIA, 30000);
            }
        }
        if (mudas >= 2) { g_fallo = "el iPhone abre el modo pantalla pero no saluda"; g_salir = 1; }
        for (r = 0; r < 20 && !g_salir; r++) espera_ms(50);
    }
    iph_suelta(1);
    return NULL;
}

/* ---- ensayo: el video sale de un fichero Annex-B (una rebanada por imagen) y se repite ---- */
static void *hilo_fichero(void *nada)
{
    static u8 b[4 * 1024 * 1024];
    qt_formato f;
    qt_imagen im;
    u32 n, i, ini = 0, t0, k = 0;
    int j, con_sps = 0;
    FILE *a = fopen(g_fichero, "r");
    (void)nada;
    if (!a) { g_fallo = "no puedo abrir el video"; g_salir = 1; return NULL; }
    n = (u32)fread(b, 1, sizeof b, a);
    fclose(a);
    g_fase = "leyendo el fichero";
    t0 = ya();
    while (!g_salir) {
        for (i = ini; i + 4 < n && !g_salir; i++) {
            if (b[i] || b[i + 1] || b[i + 2] != 1) continue;
            j = b[i + 3] & 31;
            if (j == 7) {
                u32 l = i + 6;
                while (l + 3 < n && (b[l] || b[l + 1] || b[l + 2] > 1)) l++;
                memset(&f, 0, sizeof f);
                f.codec[0] = 'f';
                f.vale = qt_lee_sps(b + i + 3, l - i - 3, &f);
                f.cabac = 2;                         /* no se mira */
                if (!g_nfmt || memcmp(&f, &g_fmt[g_fmt_ya], sizeof f)) qt_fmt(NULL, &f);
                con_sps = 1;
            }
            if (j == 1 || j == 5) {                  /* imagen: hasta el siguiente inicio de NAL */
                u32 l = i + 6;
                while (l + 3 < n && (b[l] || b[l + 1] || b[l + 2] > 1)) l++;
                if (l + 3 >= n) l = n;
                im.h264 = b + ini; im.len = l - ini; im.clave = con_sps && j == 5; im.giro = g_giro_fich;
                while (!g_salir && (ya() - t0 < k * 33u || cola() + en_vuelo() >= 3)) espera_ms(2);
                if (g_salir) break;
                qt_img(NULL, &im);
                k++; ini = l; i = l - 1; con_sps = 0;
            }
        }
        if (!k) { g_fallo = "el fichero no tiene video"; g_salir = 1; }
        ini = 0;
    }
    g_movil = 0;
    return NULL;
}

/* ---- ruleta ---- */
/* girar: ampliar; con la imagen ampliada, pulsar cambia entre ampliar, mover a los lados y mover arriba y abajo.
 * BACK corto: como al principio. g_mx, g_my: desplazamiento, en milesimas de media pantalla */
enum { AMPLIA, LADOS, ALTO };
static volatile int g_zoom = 100, g_modo, g_mx, g_my, g_repinta;
static volatile u32 g_icono;                         /* hasta cuando se ensena el dibujo del modo */
#define PASO_MUEVE 120
#ifdef CARPLAY_VIVO                                   /* carplay_vivo.c: la ruleta y los botones van al iPhone */
static int cpv_tecla(const dsit_evento *e);
static int cpv_arg(const char *a);
static void *hilo_carplay(void *nada);
static void cpv_senal(int visible);
#endif
static void al_tecla(void *u, const dsit_evento *e)
{
    int z = g_zoom;
    (void)u;
    if (e->inicial) return;
#ifdef CARPLAY_VIVO
    if (cpv_tecla(e)) return;
#endif
    if (++g_teclas < 400) LOG("%7u ms  %s %s %d%s\n", ya(), e->giro ? "giro" : "tecla", dsit_nombre_tecla(e->tecla), e->valor, g_visible ? "" : " (para Audi)");
    if (!e->giro && e->tecla == DSIT_T_BACK && !back_tecla(e)) return;     /* solo el toque corto, al soltar */
    if (!g_visible || !g_movil) return;
    if (e->giro && e->tecla == DSIT_T_RULETA) {
        if (g_modo == LADOS) g_mx -= e->valor * PASO_MUEVE;          /* a la derecha: ver lo que hay a la derecha */
        else if (g_modo == ALTO) g_my += e->valor * PASO_MUEVE;      /* a la derecha: ver lo de mas abajo */
        else { z += e->valor * 10; g_zoom = z < 100 ? 100 : z > 300 ? 300 : z; }
    } else if (!e->giro && e->tecla == DSIT_T_RULETA && e->valor == DSIT_PULSADA) g_modo = g_zoom > 100 ? (g_modo + 1) % 3 : AMPLIA;
    else if (!e->giro && e->tecla == DSIT_T_BACK) { g_modo = AMPLIA; g_zoom = 100; g_mx = g_my = 0; }
    else return;
    if (g_zoom == 100) { g_modo = AMPLIA; g_mx = g_my = 0; }
    g_icono = (ya() + 1200) | 1;
    g_repinta = 1;
}

/* ---- imagen de cualquier tamano, girada y ampliada ---- */
static const qt_formato *g_f;                        /* formato de lo que hay en el chip */
static u32 g_linea, g_alto, g_len_foto;              /* como estan colocados los pixeles en memoria */
static u32 g_tex_an, g_tex_al;
static int g_giro, g_prog_listo, g_prog_color = -1;

/* el chip no dice como coloca las imagenes que no son 800x480: se deduce de cuanto ocupan */
static int coloca(u32 len)
{
    const u32 px = len / 3 * 2, ca = g_f->an_cod, cl = g_f->al_cod, va = g_f->an_vis, vl = g_f->al_vis;
    u32 a, l;
    g_len_foto = len;
    g_linea = 0;
    if (g_salida.nStride > 0 && (u32)g_salida.nStride >= va && g_salida.nSliceHeight >= vl && (u32)g_salida.nStride * g_salida.nSliceHeight == px) { g_linea = (u32)g_salida.nStride; g_alto = g_salida.nSliceHeight; }
    else if (ca * cl == px) { g_linea = ca; g_alto = cl; }
    else if (va * vl == px) { g_linea = va; g_alto = vl; }
    else for (l = vl; l <= cl + 32 && !g_linea; l += 2) for (a = va; a <= ca + 64 && !g_linea; a += 2) if (a * l == px && !(a & 15)) { g_linea = a; g_alto = l; }
    LOG("COLOCACION: %u bytes por imagen -> linea %u, alto %u%s\n", len, g_linea, g_alto, g_linea ? "" : " NO SE ENTIENDE");
    if (!g_linea && len >= ca * cl * 3 / 2) { g_linea = ca; g_alto = cl; }
    return g_linea != 0;
}

/* programa de la GPU con los colores que diga el video */
static int programa(void)
{
    static const char *const col[4] = {
        "vec3(1.1644*(y-0.0627)+1.5960*w, 1.1644*(y-0.0627)-0.3918*u-0.8130*w, 1.1644*(y-0.0627)+2.0172*u)",   /* 601 limitado */
        "vec3(y+1.4020*w, y-0.3441*u-0.7141*w, y+1.7720*u)",                                                   /* 601 completo */
        "vec3(1.1644*(y-0.0627)+1.7927*w, 1.1644*(y-0.0627)-0.2132*u-0.5329*w, 1.1644*(y-0.0627)+2.1124*u)",   /* 709 limitado */
        "vec3(y+1.5748*w, y-0.1873*u-0.4681*w, y+1.8556*u)" };                                                 /* 709 completo */
    static const char *vs = "attribute vec2 p; attribute vec2 t; varying vec2 v;\nvoid main() { v = t; gl_Position = vec4(p, 0.0, 1.0); }\n";
    char fs[600];
    u32 v, f, pr;
    int ok = 0, c = (g_f->matriz == 5 || g_f->matriz == 6 ? 0 : 2) + (g_f->rango_completo ? 1 : 0);
    if (g_prog_color == c) return 1;
    snprintf(fs, sizeof fs, "precision mediump float; varying vec2 v; uniform sampler2D ty, tu, tv;\n"
        "void main() { float y = texture2D(ty, v).r; float u = texture2D(tu, v).r - 0.502; float w = texture2D(tv, v).r - 0.502;\n"
        " gl_FragColor = vec4(%s, 1.0); }\n", col[c]);
    v = shader(0x8B31, vs); f = shader(0x8B30, fs);
    if (!v || !f) return 0;
    pr = G.CreateProgram();
    G.AttachShader(pr, v); G.AttachShader(pr, f);
    G.BindAttribLocation(pr, 0, "p"); G.BindAttribLocation(pr, 1, "t");
    G.LinkProgram(pr);
    G.GetProgramiv(pr, 0x8B82, &ok);
    if (!ok) { LOG("ERROR al enlazar el programa de color\n"); return 0; }
    G.UseProgram(pr);
    G.Uniform1i(G.GetUniformLocation(pr, "ty"), 0); G.Uniform1i(G.GetUniformLocation(pr, "tu"), 1); G.Uniform1i(G.GetUniformLocation(pr, "tv"), 2);
    g_prog_color = c;
    LOG("colores: BT.%s, rango %s\n", c > 1 ? "709" : "601", c & 1 ? "completo" : "limitado");
    return 1;
}

static void caja(int x, int y, int an, int al, float gris) { G.Scissor(x, y, an, al); G.ClearColor(gris, gris, gris, 1); G.Clear(0x4000); }
/* que hace la ruleta ahora: una lupa (+), una flecha a los lados o una de arriba abajo; solo con cajas */
static void dibuja_icono(void)
{
    int i;
    G.Enable(0x0C11);
    caja(360, 16, 80, 64, 0.0f);
    if (g_modo != ALTO) caja(376, 45, 48, 6, 1.0f);
    if (g_modo != LADOS) caja(397, 24, 6, 48, 1.0f);
    for (i = 1; i < 4; i++) {
        if (g_modo == LADOS) { caja(376 + i * 4, 45 - i * 4, 4, 6 + i * 8, 1.0f); caja(420 - i * 4, 45 - i * 4, 4, 6 + i * 8, 1.0f); }
        if (g_modo == ALTO) { caja(397 - i * 4, 24 + i * 4, 6 + i * 8, 4, 1.0f); caja(397 - i * 4, 68 - i * 4, 6 + i * 8, 4, 1.0f); }
    }
    G.Disable(0x0C11);
}
/* lo que se puede mover sin que aparezca un borde negro: v en milesimas, medio = medio tamano (1 = pantalla justa) */
static float encaja(volatile int *v, float medio)
{
    int tope = medio > 1.0f ? (int)((medio - 1.0f) * 1000.0f) : 0;
    if (*v > tope) *v = tope;
    if (*v < -tope) *v = -tope;
    return (float)*v / 1000.0f;
}

static void dibuja(void)
{
    static float pos[8], tc[8];
    static const int esq[4] = { 3, 2, 0, 1 };        /* orden de la tira: abajo izq., abajo dcha., arriba izq., arriba dcha. */
    int k = g_giro & 3, i;
    float dx, dy, an = (float)g_f->an_vis, al = (float)g_f->al_vis, e, x, y, u0, u1, v0, v1;
    if (k & 1) { float t = an; an = al; al = t; }
    e = (float)AN / an; if (e > (float)AL / al) e = (float)AL / al;
    e = e * (float)g_zoom / 100.0f;
    x = an * e / (float)AN; y = al * e / (float)AL;
    dx = encaja(&g_mx, x); dy = encaja(&g_my, y);
    /* si el chip entrega la imagen entera, hay que saltarse el relleno */
    u0 = v0 = 0;
    if (g_linea >= g_f->an_cod) u0 = (float)g_f->rec_izq;
    if (g_alto >= g_f->al_cod) v0 = (float)g_f->rec_arr;
    u1 = (u0 + (float)g_f->an_vis - 0.5f) / (float)g_linea; v1 = (v0 + (float)g_f->al_vis - 0.5f) / (float)g_alto;
    u0 = (u0 + 0.5f) / (float)g_linea; v0 = (v0 + 0.5f) / (float)g_alto;
    for (i = 0; i < 4; i++) {
        int s = esq[i], o = (s - k) & 3;             /* esquina de la pantalla y esquina de la imagen (0 arriba izq., en sentido horario) */
        pos[i * 2] = dx + (s == 1 || s == 2 ? x : -x); pos[i * 2 + 1] = dy + (s < 2 ? y : -y);
        tc[i * 2] = o == 1 || o == 2 ? u1 : u0; tc[i * 2 + 1] = o < 2 ? v0 : v1;
    }
    G.VertexAttribPointer(0, 2, 0x1406, 0, 0, pos); G.EnableVertexAttribArray(0);
    G.VertexAttribPointer(1, 2, 0x1406, 0, 0, tc);  G.EnableVertexAttribArray(1);
    G.ClearColor(0, 0, 0, 1); G.Clear(0x4000);
    G.DrawArrays(5, 0, 4);
    if (g_icono && (int)(ya() - g_icono) < 0) dibuja_icono();
    entrega();
}

/* sube la imagen a la GPU; si el tamano ha cambiado, rehace las texturas */
static int sube(const u8 *yuv)
{
    const u8 *pl[3];
    int i;
    if (!g_prog_listo) { g_prog_color = -1; g_tex_an = 0; g_prog_listo = 1; }
    if (!programa()) return 0;
    pl[0] = yuv; pl[1] = yuv + g_linea * g_alto; pl[2] = pl[1] + g_linea * g_alto / 4;
    for (i = 0; i < 3; i++) {
        u32 a = i ? g_linea / 2 : g_linea, l = i ? g_alto / 2 : g_alto;
        G.ActiveTexture(0x84C0 + i);
        if (g_tex_an != g_linea || g_tex_al != g_alto) G.TexImage2D(0x0DE1, 0, 0x1909, a, l, 0, 0x1909, 0x1401, pl[i]);
        else G.TexSubImage2D(0x0DE1, 0, 0, 0, a, l, 0x1909, 0x1401, pl[i]);
    }
    if (g_tex_an != g_linea || g_tex_al != g_alto) {
        u32 e = G.GetError();
        g_tex_an = g_linea; g_tex_al = g_alto;
        LOG("texturas de %ux%u (glGetError=0x%x)\n", g_linea, g_alto, e);
        if (e) return 0;
    }
    return 1;
}

static u32 g_giradas;
static void pinta_ya(const u8 *yuv, u32 len, u32 marca)
{
    u32 t, l;
    int giro = (int)(marca >> 30);
    if (len != g_len_foto) {
        if (!coloca(len)) { g_fallo = "no se como coloca el chip la imagen"; guarda("espejo_primera.yuv", yuv, len); }
        if (!g_linea) return;
    }
    if (giro != g_giro) { g_giro = giro; g_giradas++; }
    if (!g_win) return;                              /* escondido: se decodifica, pero no se pinta */
    if (!sube(yuv)) { g_fallo = "la GPU"; g_salir = 1; return; }
    dibuja();
    t = ya();
    if (!g_pintadas++) { g_t_foto1 = t; LOG("%7u ms  PRIMERA IMAGEN en pantalla\n", t); }
    g_t_foto = t;
    l = (t - (marca & 0x3fffffffu)) & 0x3fffffffu;   /* desde que llega por el cable hasta que se pinta */
    g_lat_n++; g_lat_s += l;
    if (l > g_lat_max) g_lat_max = l;
    if (l < g_lat_min) g_lat_min = l;
}

/* un mensaje a toda la pantalla, por el mismo camino que el video */
static void pinta_cartel(int c)
{
    static qt_formato f;
    static u8 *b;
    u32 i, k = 0, n;
    int v = 16, z = g_zoom, giro = g_giro;
    if (!b && !(b = (u8 *)malloc(AN * AL * 3 / 2))) return;
    for (i = 0; i < CARTEL[c].n; i++) {
        for (n = CARTEL[c].d[i]; n && k < AN * AL; n--) b[k++] = (u8)v;
        if (CARTEL[c].d[i] != 255) v = v == 16 ? 235 : 16;
    }
    memset(b + AN * AL, 128, AN * AL / 2);
    f.an_vis = f.an_cod = AN; f.al_vis = f.al_cod = AL; f.matriz = 1;
    g_f = &f; g_linea = AN; g_alto = AL; g_len_foto = 0;
    g_zoom = 100; g_giro = 0; g_mx = g_my = 0; g_icono = 0;
    if (sube(b)) dibuja();
    g_zoom = z; g_giro = giro;
}

/* ---- ayuda de aparcamiento: con ella encendida la pantalla es de Audi ---- */
static volatile int g_aparca, g_con_aparca; static volatile u32 g_aparca_ok, g_aparca_n; static int g_sd2;
static int envia2(void *u, const uint8_t *b, unsigned n) { (void)u; return write(g_sd2, b, n) == (int)n ? 0 : -1; }
static void nada_tecla(void *u, const dsit_evento *e) { (void)u; (void)e; }
static void al_aparca(void *u, unsigned met, const uint8_t *a, unsigned n)
{
    int si, val;
    (void)u;
    if (met != DSIT_COCHE_APARCA || n < 5) { LOG("%7u ms  COCHE: aviso %u, %u bytes\n", ya(), met, n); return; }
    val = a[n - 1];                                  /* la validez va al final, en big-endian; 0x80 = valor inicial */
    si = a[0] && (val & 0x7f) == 1;
    if (g_aparca_n++ < 100) LOG("%7u ms  COCHE: ayuda de aparcamiento %d (validez 0x%x)\n", ya(), a[0], val);
    g_aparca = si;
}
static void *hilo_aparca(void *nada)
{
    static const dsit_cb cb = { NULL, envia2, nada_tecla, NULL, al_aparca };
    static dsit d;
    static u8 b[1024];
    const char *por = "";
    int n, i, k;
    (void)nada;
    for (i = 0; !g_salir; i++) {
        g_sd2 = dsir_conecta(g_ip, g_puerto, &por);
        if (g_sd2 >= 0) {
            dsit_inicia(&d, &cb, DSIT_AGENTE2, DSIT_HASTA_AVISOS, 0);
            d.serv = &DSIT_COCHE;
            if (!dsit_empieza(&d))
                while ((n = read(g_sd2, b, sizeof b)) > 0 && !dsit_recibe(&d, b, (unsigned)n)) if (d.estado == DSIT_ESCUCHANDO) g_aparca_ok = 1;
            por = d.error ? d.error : "el RCC ha cerrado la conexion";
            close(g_sd2);
        }
        g_aparca = 0;
        if (i < 5) LOG("%7u ms  COCHE: %s\n", ya(), por);
        for (k = 0; k < (i < 5 ? 20 : 300) && !g_salir; k++) espera_ms(100);
    }
    return NULL;
}

/* ---- hilo principal ---- */
static volatile u32 g_latido, g_t_vis;               /* late mientras el hilo de la ventana va bien; desde cuando se ve */
static u32 g_ventanas, g_t_visible, g_empujes, g_empujes_ok;
static unsigned int g_cpu;
static u32 g_pinta_ms;

/* el movil solo manda imagenes cuando algo cambia. Si el chip se guarda la ultima, darle un separador
 * (NAL 9) para que vea que ya ha terminado */
static void empuja_chip(void)
{
    static const u8 aud[6] = { 0, 0, 0, 1, 9, 0xf0 };
    bh_t *b;
    if (g_int == g_inh) return;
    BARRERA();
    b = g_inq[g_int]; g_int = (g_int + 1) % NQ;
    memcpy(b->pBuffer, aud, 6);
    b->nOffset = 0; b->nFilledLen = 6; b->nInputPortIndex = g_pin; b->nTimeStamp = (long long)ya() * 1000LL; b->nFlags = 0x10;
    ((buf_t)C->fn[F_EMPTY])(H, b);
}

static void *principal(void *nada)
{
    int formato = -1, abierto = 0, empujado = 0, sesion = 0, puesto = C_NADA;
    u32 t_vis = 0, t_ult = 0, dec_ant = 0;
    unsigned int c0 = 0;
    (void)nada;
    g_guarda = 1;
    while (!g_salir) {
        int n = 0, c = g_movil ? C_NADA : cartel_ya(), quiere = (g_movil || c) && !g_oculto && !g_aparca;
        g_latido++;
        if (quiere && !g_win) {
            if (!ventana_abre()) { g_fallo = g_hito; g_salir = 1; break; }
            g_prog_listo = 0; g_ventanas++; g_visible = 1; g_t_foto = 0;
            t_vis = g_t_vis = ya(); c0 = clock();
            HITO("en marcha");
            puesto = C_NADA;
            if (c) { }
            else if (g_blando ? g_pu_vista && g_linea && sube(g_pu_vista->yuv) : abierto && g_ult && g_linea && sube(g_ult->pBuffer + g_ult->nOffset)) dibuja();
        } else if (!quiere && g_win) {
            g_visible = 0; g_t_vis = 0; g_t_visible += ya() - t_vis; g_cpu += clock() - c0;
            ventana_cierra();
            LOG("%7u ms  pantalla para Audi\n", ya());
        }
        if (g_win && c && c != puesto) { pinta_cartel(c); formato = -1; puesto = c; }
        if (g_blando) {
            puesto_t *f;
            if (g_bl_mal) { g_fallo = "el descodificador"; g_salir = 1; break; }
            if (g_movil) sesion = 1;
            else if (sesion) { sesion = 0; g_bl_vacia = 1; }
            f = bl_ultima();
            if (f) {
                u32 t = ya();
                n = 1;
                puesto = C_NADA;
                if (f->formato != formato) { formato = f->formato; g_f = &g_fmt[formato]; g_len_foto = 0; }
                pinta_ya(f->yuv, f->len, f->marca);
                g_pinta_ms += ya() - t;
            }
            if (g_icono && (int)(ya() - g_icono) >= 0) { g_icono = 0; g_repinta = 1; }       /* quitar el dibujo */
            if (g_repinta) { g_repinta = 0; if (g_win && !puesto && g_f && g_linea && g_tex_an && !n) dibuja(); }
#ifdef CARPLAY_VIVO
            cpv_senal(g_movil && g_visible);
            {   /* pantalla quieta: repintar de vez en cuando, para que la ventana no se quede parada */
                static u32 t_quieta;
                if (n) t_quieta = ya();
                else if (g_movil && g_win && !puesto && g_f && g_linea && g_tex_an && ya() - t_quieta > 500) { t_quieta = ya(); dibuja(); }
            }
#endif
            if (!n) espera_ms(g_movil ? 2 : 20);
            continue;
        }
        if (g_movil) sesion = 1;
        else if (sesion) { sesion = 0; if (abierto) { dec_cierra(); abierto = 0; } formato = -1; while (cola()) tira(); g_mo = g_mi; }
        if (cola()) {
            au_t *a;
            BARRERA();
            a = &g_au[g_aut];
            if (a->formato != formato) {             /* tamano nuevo: sacar lo que quede y volver a abrir el chip */
                u32 t = ya();
                while (abierto && en_chip() && ya() - t < 250) { if (dec_eventos()) break; if (!dec_saca()) espera_ms(2); }
                if (abierto) dec_cierra();
                g_mo = g_mi;
                abierto = 0; formato = a->formato; g_f = &g_fmt[formato]; g_len_foto = 0;
                if (g_f->an_cod > 2048 || g_f->al_cod > 2048 || (g_f->an_cod >> 4) * (g_f->al_cod >> 4) > 8192) { g_fallo = "la imagen que manda el movil es demasiado grande para el chip"; g_salir = 1; break; }
                if (!dec_abre(g_f->an_cod, g_f->al_cod)) { g_fallo = "el chip de video no acepta este tamano"; g_salir = 1; break; }
                abierto = 1;
            }
            if (cola() && dec_mete(formato)) { g_fallo = "el chip de video"; g_salir = 1; break; }
            t_ult = ya(); empujado = 0;
        } else if (abierto && dec_mete(formato)) { g_fallo = "el chip de video"; g_salir = 1; break; }
        if (abierto) {
            n = dec_saca();
            if (en_chip() && !cola() && !empujado && ya() - t_ult > 120) { empujado = 1; dec_ant = g_dec; g_empujes++; empuja_chip(); }
            else if (empujado == 1 && g_dec != dec_ant) { empujado = 2; g_empujes_ok++; }
            else if (empujado == 1 && ya() - t_ult > 1200) { empujado = 3; g_mo = g_mi; }     /* no la suelta: que no frene al movil */
        }
        if (g_repinta) { g_repinta = 0; if (g_win && g_f && g_linea && g_tex_an && !n) dibuja(); }
        if (!n) espera_ms(2);
    }
    if (g_win) { g_t_vis = 0; g_t_visible += ya() - t_vis; g_cpu += clock() - c0; g_visible = 0; }
#ifdef CARPLAY_VIVO
    cpv_senal(0);
#endif
    dec_cierra();
    if (g_win) ventana_cierra();
    return NULL;
}

/* parar en el uso normal: despedirse del movil y cerrar la ventana; si tarda, a los 6 s se cierra a la fuerza */
static void acaba(int sen) { if (g_salir) de_emergencia(sen); g_salir = 1; alarm(6); }

/* las cuentas, en lineas cortas: en la pantalla del menu verde se cortan las largas */
static void cuentas(char *d, u32 cap)
{
    u32 t = g_t_visible + (g_win && g_t_vis ? ya() - g_t_vis : 0), f, n = 0;
#define PON(...) do { if (n < cap) n += (u32)snprintf(d + n, cap - n, __VA_ARGS__); } while (0)
    if (!t) t = 1;
    f = (u32)((float)g_pintadas * 10000.0f / (float)t);
    if (!g_fichero) PON("IPHONE: %s, sesiones %u, saludos %u, cortes %u\n", iph_visto() ? "enchufado" : "NO VISTO", g_sesiones, g_saludos, g_saltos);
    if (g_nfmt) PON("TAMANO: pedido %ux%u, manda %ux%u\n", g_pide_an, g_pide_al, g_fmt[g_fmt_ya].an_vis, g_fmt[g_fmt_ya].al_vis);
    PON("VIDEO: llegan %u (%u KB), salen %u, pintadas %d\n", g_rx, g_bytes_rx >> 10, g_dec, g_pintadas);
    PON("RITMO: %u.%u por segundo, CPU %u %%\n", f / 10, f - f / 10 * 10, (u32)((float)g_cpu / 10.0f / (float)t));
    if (g_lat_n) PON("RETRASO: %u ms de media (de %u a %u)\n", (u32)((float)g_lat_s / (float)g_lat_n), g_lat_min, g_lat_max);
    PON("OTROS: saltadas %u, perdidas %u, formatos %d, giros %u, ventanas %u, fallos %d\n", g_saltadas, g_perdidas, (int)g_cambios, g_giradas, g_ventanas, g_fallos_swap);
    if (g_blando && g_dec) PON("TIEMPOS: descomprimir %u ms (peor %u), pintar %u ms, con fallos %u\n", (u32)((float)g_bl_ms / (float)g_dec), g_bl_max, g_pintadas ? (u32)((float)g_pinta_ms / (float)g_pintadas) : 0, g_bl_errores);
    if (g_empujes) PON("RETENIDAS: %u veces, empujar sirvio %u\n", g_empujes, g_empujes_ok);
    PON("RULETA: %s, avisos %u\n", !g_con_ruleta ? "no" : g_ruleta_ok ? "OK" : "SIN CONEXION", g_teclas);
    if (g_con_aparca) PON("APARCAR: %s, avisos %u\n", g_aparca_ok ? "OK" : "SIN CONEXION", g_aparca_n);
#undef PON
}

#ifdef CARPLAY_VIVO
#define HILO_MOVIL hilo_carplay
#else
#define HILO_MOVIL hilo_usb
#endif
int main(int argc, char **argv)
{
    static const int sen[] = { 4, 6, 7, 8, 10, 11, 12, 15 };
    pthread_attr_t at, ap;
    pthread_t h[5];
    char ruta[256];
    static char txt[1100];
    int seg, i, con_movil = 0;
    u32 latido = 0, t_latido = 0, t_cuentas = 0;

    if (argc < 3) { printf("uso: espejo <carpeta> <seg> [an=800] [al=800] [espera=60] [capa=16] [ruleta=ip:puerto|no] [demo=1] [sps=igual] [graba=no]\n     seg=0: sin limite; con carteles=1 y aparca=1, uso normal\n"); return 1; }
    g_dir = argv[1];
    seg = entero(argv[2]);
    if (!seg && argv[2][0] == '0') g_diario = 1;                 /* sin limite de tiempo */
    else if (seg < 1 || seg > 3600) seg = 60;
    for (i = 3; i < argc; i++) {
        if (!strncmp(argv[i], "an=", 3)) g_pide_an = (unsigned)entero(argv[i] + 3);
        else if (!strncmp(argv[i], "al=", 3)) g_pide_al = (unsigned)entero(argv[i] + 3);
        else if (!strncmp(argv[i], "espera=", 7)) g_espera = entero(argv[i] + 7);
        else if (!strncmp(argv[i], "capa=", 5)) g_capa = argv[i] + 5;
        else if (!strncmp(argv[i], "video=", 6)) g_fichero = argv[i] + 6;
        else if (!strncmp(argv[i], "pareja=", 7)) g_pareja = argv[i] + 7;
        else if (!strcmp(argv[i], "nuevo=1")) g_otro_movil = 1;
        else if (!strncmp(argv[i], "semilla=", 8)) g_semilla = argv[i] + 8;
        else if (!strcmp(argv[i], "demo=1")) g_demo = 1;
        else if (!strcmp(argv[i], "chip=1")) g_blando = 0;
        else if (!strncmp(argv[i], "giro=", 5)) g_giro_fich = entero(argv[i] + 5);
        else if (!strncmp(argv[i], "ritmo=", 6)) { g_ritmo = entero(argv[i] + 6); if (g_ritmo < 5 || g_ritmo > 60) g_ritmo = 30; }
        else if (!strcmp(argv[i], "sps=igual")) g_sps_igual = 1;
        else if (!strcmp(argv[i], "graba=no")) g_graba = 0;
        else if (!strcmp(argv[i], "carteles=1")) g_carteles = 1;
        else if (!strcmp(argv[i], "aparca=1")) g_con_aparca = 1;
#ifdef CARPLAY_VIVO
        else if (cpv_arg(argv[i])) { }
#endif
        else arg_ruleta(argv[i]);
    }
    snprintf(ruta, sizeof ruta, "%s/espejo.txt", g_dir);
    g_out = fopen(ruta, "w");
    g_ini = ahora_ms();
    LOG("espejo (mib1-carplay): %d s, pide %ux%u%s, capa %s%s%s\n", seg, g_pide_an, g_pide_al, g_demo ? " en modo demo" : "", g_capa, g_fichero ? ", video " : "", g_fichero ? g_fichero : "");
    if (g_fichero || g_diario) g_graba = 0;
    if (g_graba) g_vid = (u8 *)malloc(MAX_VIDEO);
    if (!g_diario) g_tra = (char *)malloc(MAX_TRAMAS);
    for (i = 0; i < (int)(sizeof sen / sizeof *sen); i++) signal(sen[i], de_emergencia);
    signal(13, SIG_IGN);
    signal(SEN_ALARMA, de_emergencia);
    alarm(g_diario ? 30u : (unsigned)(seg + g_espera) + 40);
    if (g_diario) { signal(15, acaba); cartel(C_LISTO, 15000); }
    pthread_attr_init(&at); pthread_attr_setstacksize(&at, 512 * 1024);
    pthread_attr_init(&ap); pthread_attr_setstacksize(&ap, 8 * 1024 * 1024);
    if ((g_con_ruleta && pthread_create(&h[0], &at, hilo_ruleta, NULL)) || pthread_create(&h[1], &at, g_fichero ? hilo_fichero : HILO_MOVIL, NULL) ||
        (g_blando && pthread_create(&h[3], &ap, hilo_blando, NULL)) || (g_con_aparca && pthread_create(&h[4], &at, hilo_aparca, NULL)) || pthread_create(&h[2], &ap, principal, NULL)) { LOG("RESULTADO: FALLO, no puedo crear los hilos\n"); return 1; }
    while (!g_salir && (g_diario || (g_t_llega ? ya() - g_t_llega < (u32)seg * 1000u : ya() < (u32)g_espera * 1000u))) {
        espera_ms(50);
        if (g_diario) {
            /* si el hilo de la ventana se queda colgado, a los 30 s salta la alarma, se cierra todo y el guion lo relanza */
            if (g_latido != latido && ya() - t_latido > 5000) { latido = g_latido; t_latido = ya(); alarm(30); }
            if ((ya() - t_cuentas > 60000 && (g_visible || !t_cuentas)) || (con_movil && !g_movil)) { t_cuentas = ya(); cuentas(txt, sizeof txt); guarda("espejo_cuentas.txt", txt, (u32)strlen(txt)); }
            con_movil = g_movil;
        }
        if (back_mantenido()) { g_oculto = !g_oculto; LOG("%7u ms  BACK mantenido: %s\n", ya(), g_oculto ? "a Audi" : "al movil"); }
    }
    g_salir = 1;
    pthread_join(h[2], NULL);                                    /* cierra la ventana */
    pthread_join(h[1], NULL);                                    /* suelta el iPhone */
    if (g_blando) pthread_join(h[3], NULL);

    if (g_diario) { cuentas(txt, sizeof txt); guarda("espejo_cuentas.txt", txt, (u32)strlen(txt)); }
    guarda("espejo.h264", g_vid, g_nvid);
    guarda("espejo_tramas.txt", g_tra, g_ntra);
    cuentas(txt, sizeof txt);
    LOG("%s", txt);
    if (g_fallo) LOG("RESULTADO: FALLO: %s\n", g_fallo);
    else if (g_pintadas) LOG("RESULTADO: ESPEJO OK\n");
    else if (!g_fichero && !iph_visto()) LOG("RESULTADO: NO HE VISTO NINGUN IPHONE\n");
    else LOG("RESULTADO: SIN IMAGEN (%s)\n", g_fase);
    LOG("FIN espejo\n");
    fflush(NULL);                                                /* sin fclose: los hilos de la ruleta y del coche siguen */
    sync();
    _exit(0);                                                    /* sin destructores: las librerias de Nvidia fallan */
    return 0;
}
