/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - ruleta: lee la ruleta y los botones y los ensena en pantalla.
 *   ruleta <carpeta> <s_espera> <s_prueba> [capa]
 *
 * El menu de Audi (HMI) lleva un modulo de pruebas, xEventRecorder, que sirve por TCP (puerto
 * 31337) una linea de texto por cada evento. Aqui se espera a que ese puerto exista, se manda
 * "start" y se apuntan las lineas:
 *   event,<clase>,<t>,<t>,<terminal>,<cuando>,<tecla>,<id>[,<sentido>,<clics>]
 *   id: 10401 pulsar, 10402 soltar, 10403 girar, 10404 mover (joystick)
 * Mientras tanto se ve una fila de 7 casillas: girar mueve la seleccion y pulsar la marca.
 * La red va en su propio hilo: si la ventana falla, los eventos se guardan igual.
 * Informe: <carpeta>/ruleta.txt */
#define VER_SIN_MAIN
#include "../mmi_ver_video/ver_video.c"

#ifndef __linux__
struct dir4 { u8 len, fam, puerto[2], ip[4], cero[8]; };
#define DIR4 { sizeof(struct dir4), 2, { 31337 >> 8, 31337 & 255 }, { 127, 0, 0, 1 }, { 0 } }
#else
struct dir4 { u8 fam, len, puerto[2], ip[4], cero[8]; };
#define DIR4 { 2, 0, { 31337 >> 8, 31337 & 255 }, { 127, 0, 0, 1 }, { 0 } }
#endif

static volatile int g_con, g_sinred, g_acaba;       /* 1: conectado / no se pudo conectar / terminar */
static volatile int g_sel, g_pul, g_giros, g_marca[7];
static int g_espera, g_prueba, g_sd = -1, g_dir_dcha = -99999;
static long g_ini;
static const char *g_capa = "16";

static int entero(const char *p)
{
    int n = 0, s = 1;
    if (*p == '-') { s = -1; p++; }
    while (*p >= '0' && *p <= '9') n = n * 10 + (*p++ - '0');
    return n * s;
}

static void evento(char *l)
{
    const char *c[12];
    int n = 0, id, clics;
    char *p = l;
    LOG("%7ld ms  %s\n", ahora_ms() - g_ini, l);
    if (strncmp(l, "event,", 6)) return;
    while (n < 12) {                                  /* separar por comas, sin copiar */
        c[n++] = p;
        while (*p && *p != ',') p++;
        if (!*p) break;
        *p++ = 0;
    }
    if (n < 8) return;
    id = entero(c[7]);
    if (id == 10401) { g_pul++; g_marca[g_sel] = !g_marca[g_sel]; }
    if (id == 10403 && n >= 10) {
        int d = entero(c[8]);
        clics = entero(c[9]); if (clics < 0) clics = -clics; if (clics < 1) clics = 1;
        if (g_dir_dcha == -99999) g_dir_dcha = d;     /* el primer giro que se pide es a la derecha */
        g_giros += clics;
        g_sel = (g_sel + (d == g_dir_dcha ? 1 : 6) * (clics % 7)) % 7;
    }
}

static void *red(void *nada)
{
    void *l = dlopen("libsocket.so.3", RTLD_NOW);
    int (*soc)(int, int, int) = NULL, (*con)(int, const void *, unsigned) = NULL;
    static const struct dir4 a = DIR4;
    static char linea[600];
    char b[256];
    int i, n, k = 0, t;
    (void)nada;
#ifdef __linux__
    if (!l) l = dlopen(NULL, RTLD_NOW);
#endif
    if (l) { *(void **)&soc = dlsym(l, "socket"); *(void **)&con = dlsym(l, "connect"); }
    if (!soc || !con) { LOG("ERROR: no hay sockets\n"); g_sinred = 1; return NULL; }
    for (t = 0; t < g_espera; t++) {
        int s = soc(2, 1, 0);
        if (s >= 0 && !con(s, &a, sizeof a)) { g_sd = s; break; }
        if (s >= 0) close(s);
        if (t % 15 == 0) LOG("[%3d s] el puerto 31337 no contesta todavia\n", t);
        sleep(1);
    }
    if (g_sd < 0) { LOG("RESULTADO: NO CONECTA en %d s\n", g_espera); g_sinred = 1; return NULL; }
    LOG("CONECTADO a los %d s\n", t);
    write(g_sd, "start\n", 6);
    g_ini = ahora_ms();
    g_con = 1;
    while (!g_acaba && (n = read(g_sd, b, sizeof b)) > 0) {
        for (i = 0; i < n; i++) {
            if (b[i] == '\n') { linea[k] = 0; if (k) evento(linea); k = 0; }
            else if (b[i] != '\r' && k < (int)sizeof linea - 1) linea[k++] = b[i];
        }
    }
    if (!g_acaba) LOG("la MMI ha cerrado la conexion\n");
    return NULL;
}

static void dibuja(void)
{
    int i;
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
    cifra(g_giros / 10 % 10, 260, 40); cifra(g_giros % 10, 420, 40);
    G.Disable(0x0C11);
}

static void *pantalla(void *nada)
{
    static const int acfg[] = { 0x3033, 4, 0x3040, 4, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3038 };
    static const int actx[] = { 0x3098, 2, 0x3038 };
    static const int tam[2] = { AN, AL };
    void *cfg = NULL, *win = NULL, *nat = NULL, *ctx = NULL;
    int n = 0, r = 0, a = 0, b = 0, img = 0;
    long fin;
    (void)nada;
    while (!g_con && !g_sinred) espera_ms(100);
    if (g_sinred) goto fin;
    alarm(g_prueba + 15);
    fin = ahora_ms() + g_prueba * 1000L;
    HITO("ventana de la ruleta");
    if (!enlaza()) goto espera;
    r = G.kini();                               if (r) { LOG("ERROR kdInitializeNV %d\n", r); goto espera; }
    g_dpy = G.egd(NULL);
    if (!g_dpy || !G.ein(g_dpy, &a, &b))        { LOG("ERROR eglInitialize\n"); goto espera; }
    if (!G.ech(g_dpy, acfg, &cfg, 1, &n) || !n) { LOG("ERROR eglChooseConfig\n"); goto cierra; }
    win = G.kwin(g_dpy, cfg, NULL);             if (!win) { LOG("ERROR kdCreateWindow\n"); goto cierra; }
    g_win = win;
    if (G.kiv(win, KD_TAMANO, tam) || G.kcv(win, KD_TITULO, g_capa) || G.kreal(win, &nat)) { LOG("ERROR al preparar la ventana\n"); goto cierra; }
    g_sup = G.ews(g_dpy, cfg, nat, NULL);
    ctx = g_sup ? G.ecc(g_dpy, cfg, NULL, actx) : NULL;
    if (!ctx || !G.emc(g_dpy, g_sup, g_sup, ctx)) { LOG("ERROR superficie o contexto\n"); goto cierra; }
    G.Viewport(0, 0, AN, AL);
    LOG("VENTANA abierta en la capa %s\n", g_capa);
    while (ahora_ms() < fin) { dibuja(); entrega(); img++; espera_ms(25); }
    LOG("ventana: %d imagenes, %d fallos\n", img, g_fallos_swap);
cierra:
    HITO("cerrar");
    g_win = NULL;
    G.emc(g_dpy, NULL, NULL, NULL);
    if (ctx) G.edc(g_dpy, ctx);
    if (g_sup) G.eds(g_dpy, g_sup);
    if (win) { r = G.kdest(win); LOG("ventana cerrada -> %d\n", r); }
    G.eterm(g_dpy);
espera:                                             /* si la ventana fallo, seguir apuntando eventos */
    while (ahora_ms() < fin) espera_ms(200);
    g_acaba = 1;
    write(g_sd, "stop\nexit\n", 10);
    espera_ms(300);
    LOG("RESULTADO: %s: %d clics de giro, %d pulsaciones\n", g_giros && g_pul ? "RULETA OK" : g_giros || g_pul ? "RULETA A MEDIAS" : "SIN EVENTOS", g_giros, g_pul);
fin:
    LOG("FIN ruleta\n");
    if (g_out) fclose(g_out);
    fflush(NULL);
    sync();
    _exit(0);
    return NULL;
}

int main(int argc, char **argv)
{
    static const int sen[] = { 4, 6, 7, 8, 10, 11, 12, 15 };
    pthread_attr_t at;
    pthread_t h1, h2;
    char ruta[256];
    unsigned i;
    if (argc < 4) { printf("uso: ruleta <carpeta> <s_espera> <s_prueba> [capa]\n"); return 1; }
    g_espera = entero(argv[2]); g_prueba = entero(argv[3]);
    if (g_espera < 1 || g_espera > 400) g_espera = 180;
    if (g_prueba < 5 || g_prueba > 120) g_prueba = 45;
    if (argc > 4) g_capa = argv[4];
    snprintf(ruta, sizeof ruta, "%s/ruleta.txt", argv[1]);
    g_out = fopen(ruta, "w");
    LOG("ruleta (mib1-carplay): espero %d s, prueba de %d s, capa %s\n", g_espera, g_prueba, g_capa);
    for (i = 0; i < sizeof sen / sizeof *sen; i++) signal(sen[i], de_emergencia);
    signal(13, SIG_IGN);
    signal(SEN_ALARMA, de_emergencia);
    if (pthread_create(&h1, NULL, red, NULL)) return 1;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 8 * 1024 * 1024);
    if (pthread_create(&h2, &at, pantalla, NULL)) return 1;
    pthread_join(h2, NULL);
    return 0;
}
