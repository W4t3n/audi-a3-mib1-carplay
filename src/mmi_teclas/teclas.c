/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - teclas: lee la ruleta y los botones SIN parar ni reiniciar el menu de Audi.
 *   teclas <carpeta> <seg> saludo|servicio|escucha|escucha_lista [capa|sin] [ip] [puerto] [rev=N] [epoca=N] [agente=N]
 *
 * Tres escalones, para no dar en el coche mas pasos de los que hayan salido bien:
 *   saludo    se presenta al RCC, espera <seg> y se va
 *   servicio  ademas pide el servicio de teclas, sin apuntarse a nada
 *   escucha   ademas pide los avisos y los apunta durante <seg>; en pantalla, una fila de 7 casillas:
 *             girar mueve la seleccion y pulsar la marca
 * Solo manda los mensajes de dsi_teclas.c: ninguno cambia nada en la MMI. Para irse cierra la conexion.
 * La red va en su propio hilo: si la ventana falla, los eventos se apuntan igual.
 * Informe: <carpeta>/teclas.txt */
#define VER_SIN_MAIN
#include "../mmi_ver_video/ver_video.c"
#include "../entrada/dsi_teclas.h"
#include "../entrada/dsi_red.h"

static dsit g_d;
static dsit_mapa g_mapa;
static volatile int g_fin_red;          /* la conexion se ha acabado */
static const char *volatile g_por;      /* y por que */
static volatile int g_sel, g_marca[7], g_dcha, g_izda, g_pul, g_otros;
static volatile int g_primer;           /* signo del primer giro */
static int g_sd = -1;
static long g_t0;
static const char *g_capa = "16", *g_ip = DSIT_IP;
static int g_puerto = DSIT_PUERTO, g_rev = -1, g_epoca = -1, g_agente = DSIT_AGENTE;

static int entero(const char *p)
{
    int n = 0;
    while (*p >= '0' && *p <= '9') n = n * 10 + (*p++ - '0');
    return n;
}

static int envia(void *u, const uint8_t *b, unsigned n) { (void)u; return write(g_sd, b, n) == (int)n ? 0 : -1; }

static void traza(void *u, char s, const uint8_t *m, unsigned n)
{
    static const char hx[] = "0123456789abcdef";
    char t[260];
    unsigned i, k = 0;
    (void)u;
    for (i = 0; i < n && k < sizeof t - 4; i++) { t[k++] = hx[m[i] >> 4]; t[k++] = hx[m[i] & 15]; }
    t[k] = 0;
    LOG("%7ld ms  %c %s%s\n", ahora_ms() - g_t0, s, t, i < n ? "..." : "");
}

static const char *orden_txt(uint32_t o)
{
    return o == 100 ? "IZQUIERDA" : o == 101 ? "DERECHA" : o == 104 ? "PULSAR" : o == 105 ? "SOLTAR" : o == 106 ? "ATRAS" : "INICIO";
}

static void evento(void *u, const dsit_evento *e)
{
    uint32_t o = 0;
    int v = dsit_a_carplay(&g_mapa, e, &o), k;
    (void)u;
    LOG("%7ld ms  %s mando=%d (%s) valor=%d panel=%d validez=0x%x%s", ahora_ms() - g_t0, e->giro ? "GIRO " : "TECLA",
        e->tecla, dsit_nombre_tecla(e->tecla), e->valor, e->panel, e->validez, e->inicial ? " (valor inicial)\n" : "");
    if (e->inicial) return;
    if (v) LOG("  -> CarPlay: %s x%d\n", orden_txt(o), v); else LOG("\n");
    if (!v) { g_otros++; return; }
    if (e->giro) {
        if (!g_primer) g_primer = e->valor > 0 ? 1 : -1;
        k = e->valor > 0 ? v : -v;
        if (k > 0) g_dcha += v; else g_izda += v;
        g_sel = ((g_sel + k) % 7 + 7) % 7;
    } else if (o == 104) { g_pul++; g_marca[g_sel] = !g_marca[g_sel]; }
}

static void *red(void *nada)
{
    const char *por = "";
    static u8 b[2048];
    int n = 1, e;
    (void)nada;
    g_sd = dsir_conecta(g_ip, g_puerto, &por);
    if (g_sd < 0) { e = dsir_error(); LOG("connect: error %d\n", e); g_por = por; goto fin; }
    LOG("%7ld ms  CONECTADO a %s:%d\n", ahora_ms() - g_t0, g_ip, g_puerto);
    if (!dsit_empieza(&g_d))
        while ((n = read(g_sd, b, sizeof b)) > 0) if (dsit_recibe(&g_d, b, (unsigned)n)) break;
    e = n < 0 ? dsir_error() : 0;
    LOG("%7ld ms  FIN DE LECTURA: read=%d error=%d\n", ahora_ms() - g_t0, n, e);
    g_por = g_d.estado == DSIT_ERROR ? g_d.error : n < 0 ? "la conexion se ha roto (error de lectura)" : "el RCC ha cerrado la conexion";
fin:
    g_fin_red = 1;
    return NULL;
}

static void dibuja(void)
{
    int i, n = g_dcha + g_izda;
    G.Disable(0x0C11);
    G.ClearColor(0.05f, 0.07f, 0.12f, 1); G.Clear(0x4000);
    G.Enable(0x0C11);
    for (i = 0; i < 7; i++) {
        int x = 22 + i * 110;
        if (i == g_sel) { G.ClearColor(1, 1, 1, 1); rect(x - 8, 292, 112, 112); }
        if (g_marca[i]) G.ClearColor(0.1f, 0.8f, 0.3f, 1); else G.ClearColor(0.25f, 0.35f, 0.55f, 1);
        rect(x, 300, 96, 96);
    }
    G.ClearColor(1, 0.8f, 0.2f, 1);                   /* numero: clics de giro contados */
    cifra(n / 10 % 10, 260, 40); cifra(n % 10, 420, 40);
    G.Disable(0x0C11);
}

static long g_hasta;
static void *pantalla(void *nada)
{
    static const int acfg[] = { 0x3033, 4, 0x3040, 4, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3038 };
    static const int actx[] = { 0x3098, 2, 0x3038 };
    static const int tam[2] = { AN, AL };
    void *cfg = NULL, *win = NULL, *nat = NULL, *ctx = NULL;
    int n = 0, r, a = 0, b = 0, img = 0;
    (void)nada;
    HITO("ventana");
    if (!enlaza()) return NULL;
    r = G.kini();                               if (r) { LOG("ERROR kdInitializeNV %d\n", r); return NULL; }
    g_dpy = G.egd(NULL);
    if (!g_dpy || !G.ein(g_dpy, &a, &b))        { LOG("ERROR eglInitialize\n"); return NULL; }
    if (!G.ech(g_dpy, acfg, &cfg, 1, &n) || !n) { LOG("ERROR eglChooseConfig\n"); goto cierra; }
    win = G.kwin(g_dpy, cfg, NULL);             if (!win) { LOG("ERROR kdCreateWindow\n"); goto cierra; }
    g_win = win;
    if (G.kiv(win, KD_TAMANO, tam) || G.kcv(win, KD_TITULO, g_capa) || G.kreal(win, &nat)) { LOG("ERROR al preparar la ventana\n"); goto cierra; }
    g_sup = G.ews(g_dpy, cfg, nat, NULL);
    ctx = g_sup ? G.ecc(g_dpy, cfg, NULL, actx) : NULL;
    if (!ctx || !G.emc(g_dpy, g_sup, g_sup, ctx)) { LOG("ERROR superficie o contexto\n"); goto cierra; }
    G.Viewport(0, 0, AN, AL);
    LOG("VENTANA abierta en la capa %s\n", g_capa);
    while (ahora_ms() < g_hasta && !g_fin_red) { dibuja(); entrega(); img++; espera_ms(25); }
    LOG("ventana: %d imagenes, %d fallos\n", img, g_fallos_swap);
cierra:
    HITO("cerrar");
    g_win = NULL;
    G.emc(g_dpy, NULL, NULL, NULL);
    if (ctx) G.edc(g_dpy, ctx);
    if (g_sup) G.eds(g_dpy, g_sup);
    if (win) { r = G.kdest(win); LOG("ventana cerrada -> %d\n", r); }
    G.eterm(g_dpy);
    return NULL;
}

static int termina(void)
{
    LOG("FIN teclas\n");
    if (g_out) fclose(g_out);
    fflush(NULL);
    sync();
    _exit(0);           /* cierra la conexion; sin destructores (las librerias de Nvidia fallan con exit) */
    return 0;
}

int main(int argc, char **argv)
{
    static const int sen[] = { 4, 6, 7, 8, 10, 11, 12, 15 };
    static const dsit_estado llega[] = { DSIT_SALUDADO, DSIT_CON_SERVICIO, DSIT_ESCUCHANDO };
    static const char *nom[] = { "SALUDO", "SERVICIO", "ESCUCHA" };
    dsit_cb cb = { NULL, envia, evento, traza };
    pthread_attr_t at;
    pthread_t h1, h2;
    char ruta[256];
    int seg, meta, lista, ventana, k = 0;
    unsigned i;
    long t;

    if (argc < 4) { printf("uso: teclas <carpeta> <seg> saludo|servicio|escucha|escucha_lista [capa|sin] [ip] [puerto]\n"); return 1; }
    seg = entero(argv[2]);
    if (seg < 1 || seg > 120) seg = 5;
    lista = !strcmp(argv[3], "escucha_lista");
    if (!strcmp(argv[3], "saludo")) meta = DSIT_HASTA_SALUDO;
    else if (!strcmp(argv[3], "servicio")) meta = DSIT_HASTA_SERVICIO;
    else if (lista || !strcmp(argv[3], "escucha")) meta = DSIT_HASTA_AVISOS;
    else { printf("modo desconocido: %s\n", argv[3]); return 1; }
    for (i = 4; i < (unsigned)argc; i++) {
        if (!strncmp(argv[i], "rev=", 4)) g_rev = entero(argv[i] + 4);
        else if (!strncmp(argv[i], "epoca=", 6)) g_epoca = entero(argv[i] + 6);
        else if (!strncmp(argv[i], "agente=", 7)) g_agente = entero(argv[i] + 7);
        else if (k == 0) { g_capa = argv[i]; k++; }
        else if (k == 1) { g_ip = argv[i]; k++; }
        else g_puerto = entero(argv[i]);
    }
    ventana = meta == DSIT_HASTA_AVISOS && strcmp(g_capa, "sin");

    snprintf(ruta, sizeof ruta, "%s/teclas.txt", argv[1]);
    g_out = fopen(ruta, "w");
    for (i = 0; i < sizeof sen / sizeof *sen; i++) signal(sen[i], de_emergencia);
    signal(13, SIG_IGN);
    signal(SEN_ALARMA, de_emergencia);
    alarm(seg + 25);

    g_t0 = ahora_ms();
    dsit_inicia(&g_d, &cb, g_agente, (dsit_meta)meta, lista);
    if (g_rev >= 0) g_d.revision = g_rev;
    if (g_epoca >= 0) g_d.epoca = g_epoca;
    LOG("teclas (mib1-carplay): %s, %d s, agente %d, revision %d, epoca %d\n", argv[3], seg, g_agente, g_d.revision, g_d.epoca);
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 256 * 1024);
    if (pthread_create(&h1, &at, red, NULL)) { LOG("ERROR: no puedo crear el hilo\n"); return 1; }
    HITO("esperar al RCC");
    for (t = 0; t < 100 && !g_fin_red && g_d.estado != llega[meta]; t++) espera_ms(100);
    if (g_d.estado != llega[meta]) {
        LOG("RESULTADO: %s NO: %s\n", nom[meta], g_fin_red && g_por ? g_por : "el RCC no contesta en 10 s");
        return termina();
    }
    LOG("%s hecho a los %ld ms\n", nom[meta], ahora_ms() - g_t0);

    g_hasta = ahora_ms() + seg * 1000L;
    if (ventana) {
        pthread_attr_setstacksize(&at, 8 * 1024 * 1024);
        if (pthread_create(&h2, &at, pantalla, NULL)) LOG("ERROR: sin hilo para la ventana\n"); else pthread_join(h2, NULL);
    }
    while (ahora_ms() < g_hasta && !g_fin_red) espera_ms(100);      /* si la ventana fallo, seguir apuntando */

    if (g_fin_red) { LOG("RESULTADO: %s CORTADO: %s\n", nom[meta], g_por); if (meta < DSIT_HASTA_AVISOS) return termina(); }
    else if (meta < DSIT_HASTA_AVISOS) { LOG("RESULTADO: %s OK\n", nom[meta]); return termina(); }
    LOG("AVISOS recibidos: %u\n", g_d.avisos);
    LOG("CUENTA: derecha %d, izquierda %d, pulsaciones %d, otros %d; primer giro: %s\n", g_dcha, g_izda, g_pul, g_otros,
        g_primer > 0 ? "DERECHA" : g_primer < 0 ? "IZQUIERDA" : "ninguno");
    LOG("RESULTADO: %s\n", g_dcha && g_izda && g_pul ? "RULETA OK" : g_dcha || g_izda || g_pul ? "RULETA A MEDIAS" : "SIN EVENTOS");
    return termina();
}
