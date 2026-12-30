/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - carplay: PROGRAMA PRINCIPAL.
 *   carplay <carpeta> <seg> sim:<pantallas.sim>|usb [capa=16] [ruleta=ip:puerto|no] [fps=30]
 *
 * Une las piezas ya probadas en el coche. Tres hilos:
 *   adaptador  habla con el Carlinkit (o con el de mentira): recibe video y manda las ordenes
 *   principal  ventana + chip H.264; pinta siempre la imagen MAS NUEVA (8 MB de pila)
 *   ruleta     oye al RCC y convierte giros y botones en ordenes
 * La ventana solo se abre cuando llega video, y se cierra si el movil o el adaptador se van: mientras
 * tanto se ve el menu de Audi, y la ruleta es suya. Mantener BACK cambia entre CarPlay y Audi.
 * El sonido solo se cuenta: todavia no se reproduce.
 * PENDIENTE antes de usarlo circulando: quitarse al meter marcha atras (la capa 16 tapa los avisos). */
#define VER_SIN_MAIN
#include "../mmi_ver_video/ver_video.c"
#include "../carlink/ckl_session.h"
#include "../transport/ckl_transport_qnx.h"
#include "adaptador_sim.h"
#include "chip.h"
#include "mando.h"

static volatile int g_movil;             /* hay telefono conectado al adaptador */
static volatile int g_oculto;            /* el usuario ha vuelto a Audi con BACK */
static volatile int g_visible;           /* nuestra ventana esta en pantalla */
static const char *volatile g_fallo;
static const char *g_fuente;
static int g_fps = 30;

/* ---- cola de ordenes: hilo de la ruleta -> hilo del adaptador ---- */
#define NORD 128
static volatile u32 g_ord[NORD];
static volatile int g_ordh, g_ordt;
static volatile u32 g_t_ord[NORD];       /* cuando se dio la orden de manejo numero n (n % NORD) */
static volatile u32 g_n_ord;

static void manda_orden(u32 o)
{
    int n = (g_ordh + 1) % NORD;
    if (n == g_ordt) return;
    g_t_ord[(g_n_ord + 1) % NORD] = ya();
    g_n_ord++;
    g_ord[g_ordh] = o;
    BARRERA();
    g_ordh = n;
}

/* ---- imagenes que llegan ---- */
static int tiene_idr(const u8 *p, size_t n)
{
    size_t i;
    for (i = 0; i + 3 < n; i++)
        if (!p[i] && !p[i + 1] && p[i + 2] == 1) { int t = p[i + 3] & 31; if (t == 5) return 1; if (t == 1) return 0; i += 3; }
    return 0;
}

static void al_video(void *u, const ckl_video *v)
{
    int n = (g_auh + 1) % NAU;
    au_t *a = &g_au[g_auh];
    (void)u;
    g_rx++; g_bytes_rx += (u32)v->h264_len;
    if (g_oculto) { g_falta_idr = 1; return; }
    a->idr = tiene_idr(v->h264, v->h264_len);
    if (g_falta_idr && !a->idr) { g_tiradas++; return; }
    if (n == g_aut || !(a->p = (u8 *)malloc(v->h264_len))) { g_tiradas++; g_falta_idr = 1; g_pide_idr = 1; return; }
    g_falta_idr = 0;
    memcpy(a->p, v->h264, v->h264_len);
    a->len = (u32)v->h264_len; a->marca = v->unknown; a->hecho = 0;
    BARRERA();
    g_auh = n;
}
/* si se acumula retraso, saltar a la ultima imagen completa; si no hay, pedir una */
static void recorta(int maximo)
{
    static u32 t_pedida;
    int i, k = -1, n = cola();
    if (n <= maximo) return;
    for (i = 1; i < n; i++) if (g_au[(g_aut + i) % NAU].idr) k = i;
    if (k > 0) { while (k--) tira(); return; }
    if (ya() - t_pedida > 500) { t_pedida = ya(); g_pide_idr = 1; }
}

/* ---- hilo del adaptador ---- */
static void al_sonido(void *u, const ckl_audio *a) { (void)u; g_sonido += (u32)a->pcm_len; }
static void al_conectar(void *u, u32 tipo, int wifi) { (void)u; LOG("%7u ms  MOVIL conectado (tipo %u, wifi %d)\n", ya(), tipo, wifi); g_movil = 1; }
static void al_irse(void *u) { (void)u; LOG("%7u ms  MOVIL desconectado\n", ya()); g_movil = 0; }
static void al_orden(void *u, u32 o)
{
    (void)u;
    LOG("%7u ms  el adaptador dice: %u\n", ya(), o);
    if (o == CKL_CMD_REQUEST_HOST_UI) g_oculto = 1;            /* icono "volver al coche" */
}
static void al_otro(void *u, const ckl_hdr *h, const u8 *p) { (void)u; (void)p; LOG("%7u ms  mensaje %s, %u bytes\n", ya(), ckl_msg_name(h->type), h->len); }
static void al_log(void *u, const char *t) { (void)u; LOG("%7u ms  %s\n", ya(), t); }
static void al_log_usb(const char *t) { LOG("%7u ms  %s", ya(), t); }

static void *hilo_adaptador(void *nada)
{
    static const ckl_callbacks cb = { al_video, al_sonido, al_conectar, al_irse, al_orden, NULL, al_otro, al_log };
    int sim = !strncmp(g_fuente, "sim:", 4), r;
    sim_adaptador *s = NULL;
    ckl_qnx *q = NULL;
    const char *err = NULL;
    ckl_transport t;
    ckl_session se;
    ckl_config cfg;
    (void)nada;
    if (sim) s = sim_abre(g_fuente + 4, &err); else q = ckl_qnx_inicia(al_log_usb);
    if (!s && !q) { LOG("ERROR adaptador: %s\n", err ? err : "sin USB"); g_fallo = "el adaptador"; g_salir = 1; return NULL; }
    while (!g_salir) {
        if (sim) sim_transporte(s, &t);
        else if (!ckl_qnx_abre(q, &t)) { espera_ms(100); continue; }
        ckl_config_defaults(&cfg);
        cfg.fps = (u32)g_fps;
        if (ckl_session_init(&se, &t, &cfg, &cb, NULL)) { g_fallo = "la memoria"; g_salir = 1; break; }
        g_ordt = g_ordh; g_falta_idr = 1; g_pide_idr = 0;
        r = ckl_session_start(&se, ya());
        while (!r && !g_salir) {
            while (g_ordt != g_ordh) {
                BARRERA();
                ckl_session_send_command(&se, g_ord[g_ordt]);
                g_ordt = (g_ordt + 1) % NORD;
            }
            if (g_pide_idr) { g_pide_idr = 0; ckl_session_send_command(&se, CKL_CMD_FRAME); }
            if (ckl_session_poll(&se, ya(), 5) < 0) r = -1;
        }
        g_movil = 0;
        LOG("%7u ms  sesion terminada (errores de envio %u, cabeceras malas %u)\n", ya(), se.tx_errors, se.reader.errors);
        ckl_session_free(&se);
        if (sim) break;
        ckl_qnx_cierra(q);
        espera_ms(500);
    }
    if (s) sim_cierra(s);
    return NULL;
}

/* ---- hilo de la ruleta ---- */
static void al_tecla(void *u, const dsit_evento *e)
{
    static dsit_mapa mapa;
    uint32_t o = 0;
    int v, back = !e->giro && e->tecla == DSIT_T_BACK, corto = 0;
    (void)u;
    if (e->inicial) return;
    g_teclas++;
    v = dsit_a_carplay(&mapa, e, &o);
    LOG("%7u ms  %s %s %d%s\n", ya(), e->giro ? "giro" : "tecla", dsit_nombre_tecla(e->tecla), e->valor, g_visible ? "" : " (para Audi)");
    if (back) corto = back_tecla(e);
    if (back && !corto) return;
    if (corto) { o = CKL_CMD_BACK; v = 1; }                    /* BACK cuenta al soltar: antes no se sabe si es largo */
    if (g_visible) while (v-- > 0) manda_orden(o);
}
/* ---- pintar ---- */
static u32 g_marca_vista;
static void pinta_ya(const u8 *yuv, u32 len, u32 marca)
{
    const u8 *pl[3];
    u32 t;
    int i;
    if (len < AN * AL * 3 / 2) return;
    pl[0] = yuv; pl[1] = yuv + AN * AL; pl[2] = pl[1] + AN * AL / 4;
    for (i = 0; i < 3; i++) {
        G.ActiveTexture(0x84C0 + i);
        G.TexSubImage2D(0x0DE1, 0, 0, 0, i ? AN / 2 : AN, i ? AL / 2 : AL, 0x1909, 0x1401, pl[i]);
    }
    G.DrawArrays(5, 0, 4);
    if (g_pintadas == 20) muestras(yuv);
    entrega();
    t = ya();
    if (!g_pintadas++) { g_t_foto1 = t; LOG("%7u ms  PRIMERA IMAGEN en pantalla\n", t); }
    else if (g_t_foto && t - g_t_foto > g_peor_hueco) g_peor_hueco = t - g_t_foto;
    g_t_foto = t;
    if (marca != g_marca_vista && g_fuente[0] == 's') {        /* esta es la imagen que contesta a una orden */
        u32 l = t - g_t_ord[marca % NORD];
        g_marca_vista = marca; g_lat_n++; g_lat_s += l;
        if (l > g_lat_max) g_lat_max = l;
        if (l < g_lat_min) g_lat_min = l;
    }
}

/* ---- hilo principal ---- */
static u32 g_ventanas, g_t_visible;
static unsigned int g_cpu;
static void *principal(void *nada)
{
    (void)nada;
    while (!g_salir) {
        u32 t0;
        unsigned int c0;
        while (!g_salir && (g_oculto || !g_movil || !cola())) espera_ms(10);
        if (g_salir) break;
        if (!ventana_abre() || !dec_abre(AN, AL)) { g_fallo = g_hito; g_salir = 1; }
        else {
            while (cola()) tira();                              /* lo que llego mientras se abria todo es viejo */
            g_pide_idr = 1;
            HITO("en marcha");
            g_visible = 1; g_ventanas++; g_t_foto = 0;
            t0 = ya(); c0 = clock();
            while (!g_salir && !g_oculto && g_movil) {
                recorta(10);
                if (dec_mete(-1)) { g_fallo = "el chip de video"; g_salir = 1; break; }
                if (!dec_saca()) espera_ms(2);
            }
            g_visible = 0;
            g_t_visible += ya() - t0; g_cpu += clock() - c0;
        }
        dec_cierra();
        ventana_cierra();
        LOG("%7u ms  pantalla para Audi\n", ya());
    }
    return NULL;
}

int main(int argc, char **argv)
{
    static const int sen[] = { 4, 6, 7, 8, 10, 11, 12, 15 };
    pthread_attr_t at, ap;
    pthread_t h[3];
    char ruta[256];
    int seg, i;
    u32 fps10, n = 0, t;

    if (argc < 4) { printf("uso: carplay <carpeta> <seg> sim:<pantallas>|usb [capa=16] [ruleta=ip:puerto|no] [fps=30]\n"); return 1; }
    seg = entero(argv[2]);
    if (seg < 1 || seg > 3600) seg = 30;
    g_fuente = argv[3];
    for (i = 4; i < argc; i++) {
        if (!strncmp(argv[i], "capa=", 5)) g_capa = argv[i] + 5;
        else if (!strncmp(argv[i], "fps=", 4)) g_fps = entero(argv[i] + 4);
        else arg_ruleta(argv[i]);
    }
    snprintf(ruta, sizeof ruta, "%s/carplay.txt", argv[1]);
    g_out = fopen(ruta, "w");
    g_ini = ahora_ms();
    LOG("carplay (mib1-carplay): %d s, %s, capa %s\n", seg, g_fuente, g_capa);
    for (i = 0; i < (int)(sizeof sen / sizeof *sen); i++) signal(sen[i], de_emergencia);
    signal(13, SIG_IGN);
    signal(SEN_ALARMA, de_emergencia);
    alarm((unsigned)seg + 25);
    pthread_attr_init(&at); pthread_attr_setstacksize(&at, 256 * 1024);
    pthread_attr_init(&ap); pthread_attr_setstacksize(&ap, 8 * 1024 * 1024);
    if ((g_con_ruleta && pthread_create(&h[0], &at, hilo_ruleta, NULL)) || pthread_create(&h[1], &at, hilo_adaptador, NULL) ||
        pthread_create(&h[2], &ap, principal, NULL)) { LOG("RESULTADO: FALLO, no puedo crear los hilos\n"); return 1; }
    while (!g_salir && ya() < (u32)seg * 1000u) {
        espera_ms(50);
        if (back_mantenido()) { g_oculto = !g_oculto; if (!g_oculto) g_pide_idr = 1; LOG("%7u ms  BACK mantenido: %s\n", ya(), g_oculto ? "a Audi" : "a CarPlay"); }
    }
    g_salir = 1;
    pthread_join(h[2], NULL);                                    /* cierra la ventana */
    pthread_join(h[1], NULL);                                    /* suelta el USB */

    for (i = 0; i < g_fallos_swap; i++) n++;
    t = g_t_visible ? g_t_visible : 1;
    fps10 = (u32)((float)g_pintadas * 10000.0f / (float)t);
    LOG("VIDEO: recibidas %u, decodificadas %u, pintadas %d, saltadas %u, tiradas %u\n", g_rx, g_dec, g_pintadas, g_saltadas, g_tiradas);
    LOG("RITMO: %u.%u imagenes/s, mayor parada %u ms, CPU %u %%, ventanas %u, fallos %u\n", fps10 / 10, fps10 - fps10 / 10 * 10, g_peor_hueco,
        (u32)((float)g_cpu / 10.0f / (float)t), g_ventanas, n);
    LOG("RULETA: %s, avisos %u, ordenes %u\n", !g_con_ruleta ? "no" : g_ruleta_ok ? "OK" : "SIN CONEXION", g_teclas, g_n_ord);
    if (g_lat_n) LOG("RESPUESTA: %u giros o pulsaciones vistos, media %u ms, entre %u y %u ms\n", g_lat_n, (u32)((float)g_lat_s / (float)g_lat_n), g_lat_min, g_lat_max);
    if (g_sonido) LOG("SONIDO recibido (sin reproducir): %u bytes\n", g_sonido);
    if (g_fallo) LOG("RESULTADO: FALLO en %s\n", g_fallo);
    else if (!g_pintadas) LOG("RESULTADO: SIN VIDEO\n");
    else LOG("RESULTADO: %s\n", g_con_ruleta && !g_ruleta_ok ? "VIDEO OK, SIN RULETA" : g_con_ruleta && !g_lat_n && g_fuente[0] == 's' ? "VIDEO OK, RULETA SIN USAR" : "TODO OK");
    LOG("FIN carplay\n");
    if (g_out) fclose(g_out);
    fflush(NULL);
    sync();
    _exit(0);                                                    /* sin destructores: las librerias de Nvidia fallan */
    return 0;
}
