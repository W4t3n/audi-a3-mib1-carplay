/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - ver_video: PRIMERA IMAGEN VISIBLE en la pantalla de la MMI.
 *
 * Une las piezas ya probadas: decodificador H.264 (OMX.Nvidia) + ventana (libKD/EGL).
 *   ver_video <carpeta> <seg> <video.h264> [capa]
 *   ver_video <carpeta> <seg> barrido      prueba varias capas y ensena el numero de cada una
 *
 * Como se ve sin tocar la HMI: displaymanager ensena, para cada capa de la vista actual, la
 * ventana MAS NUEVA cuyo titulo sea el numero de esa capa. Abriendo una ventana con la capa
 * de la HMI (16) la nuestra tapa la pantalla; al cerrarla vuelve a salir la de la HMI.
 *
 * Seguridad: solo dura unos segundos. Si el programa falla (senal) o se pasa de tiempo (alarm),
 * de_emergencia() cierra la ventana antes de salir: en la primera prueba (22-12-2026) se
 * quedaron las franjas congeladas en pantalla y la MMI se reinicio.
 * Conviene ensayar antes con una capa que no se ve (9999): hace lo mismo, sin mostrarse.
 * Todo corre en un hilo con 8 MB de pila: el compilador de shaders (libcgdrv) gasta mucha.
 * No escribe nada fuera de la carpeta del informe.
 *
 * Fase 1: franjas de colores con glClear (no necesita shaders).
 * Fase 2: el video, convirtiendo YUV->RGB en la GPU. */
#define OMX_SIN_MAIN
#include "../mmi_omx_prueba/omx_prueba.c"

#define AN 800
#define AL 480
#define KD_TAMANO 66            /* valores de esta version de libKD */
#define KD_TITULO 69
#define SEN_ALARMA 14

static struct {
    int (*kini)(void), (*kreal)(void *, void **), (*kiv)(void *, int, const int *), (*kcv)(void *, int, const char *);
    int (*kdest)(void *), (*kpump)(void);
    void *(*kwin)(void *, void *, void *);
    void *(*egd)(void *), *(*ews)(void *, void *, void *, const int *), *(*ecc)(void *, void *, void *, const int *);
    int (*ein)(void *, int *, int *), (*ech)(void *, const int *, void **, int, int *), (*emc)(void *, void *, void *, void *);
    int (*esw)(void *, void *), (*eds)(void *, void *), (*edc)(void *, void *), (*eterm)(void *), (*eerr)(void);
    void (*ClearColor)(float, float, float, float), (*Clear)(u32), (*Scissor)(int, int, int, int), (*Enable)(u32), (*Disable)(u32);
    void (*Viewport)(int, int, int, int), (*GenTextures)(int, u32 *), (*BindTexture)(u32, u32), (*ActiveTexture)(u32);
    void (*TexParameteri)(u32, u32, int), (*PixelStorei)(u32, int);
    void (*TexImage2D)(u32, int, int, int, int, int, u32, u32, const void *);
    void (*TexSubImage2D)(u32, int, int, int, int, int, u32, u32, const void *);
    u32 (*CreateShader)(u32), (*CreateProgram)(void), (*GetError)(void);
    void (*ShaderSource)(u32, int, const char **, const int *), (*CompileShader)(u32), (*GetShaderiv)(u32, u32, int *);
    void (*GetShaderInfoLog)(u32, int, int *, char *), (*AttachShader)(u32, u32), (*BindAttribLocation)(u32, u32, const char *);
    void (*LinkProgram)(u32), (*GetProgramiv)(u32, u32, int *), (*GetProgramInfoLog)(u32, int, int *, char *), (*UseProgram)(u32);
    int (*GetUniformLocation)(u32, const char *);
    void (*Uniform1i)(int, int), (*VertexAttribPointer)(u32, int, u32, int, int, const void *), (*EnableVertexAttribArray)(u32);
    void (*DrawArrays)(u32, int, int), (*ReadPixels)(int, int, int, int, u32, u32, void *);
    const char *(*GetString)(u32);
} G;

static void *g_dpy, *g_sup, *volatile g_win;
static const char *volatile g_hito = "inicio";
/* apunta por donde va, en el informe y para de_emergencia(); sync() por si la MMI se reinicia */
#define HITO(t) do { g_hito = t; LOG("[%s]\n", t); sync(); } while (0)
static u32 g_tex[3];
static int g_pintadas, g_fallos_swap;
static long g_t_video;

static int enlaza(void)
{
    void *k = dlopen("libKD.so", RTLD_NOW), *e = dlopen("libEGL.so", RTLD_NOW), *g = dlopen("libGLESv2.so", RTLD_NOW);
    if (!k || !e || !g) { LOG("ERROR: KD=%d EGL=%d GLES=%d\n", !!k, !!e, !!g); return 0; }
#define F(v, h, n) *(void **)&G.v = dlsym(h, n); if (!G.v) { LOG("ERROR: falta %s\n", n); return 0; }
    F(kini, k, "kdInitializeNV") F(kwin, k, "kdCreateWindow") F(kreal, k, "kdRealizeWindow") F(kiv, k, "kdSetWindowPropertyiv")
    F(kcv, k, "kdSetWindowPropertycv") F(kdest, k, "kdDestroyWindow") F(kpump, k, "kdPumpEvents")
    F(egd, e, "eglGetDisplay") F(ein, e, "eglInitialize") F(ech, e, "eglChooseConfig") F(ews, e, "eglCreateWindowSurface")
    F(ecc, e, "eglCreateContext") F(emc, e, "eglMakeCurrent") F(esw, e, "eglSwapBuffers") F(eds, e, "eglDestroySurface")
    F(edc, e, "eglDestroyContext") F(eterm, e, "eglTerminate") F(eerr, e, "eglGetError")
#define L(n) F(n, g, "gl" #n)
    L(ClearColor) L(Clear) L(Scissor) L(Enable) L(Disable) L(Viewport) L(GenTextures) L(BindTexture) L(ActiveTexture)
    L(TexParameteri) L(PixelStorei) L(TexImage2D) L(TexSubImage2D) L(CreateShader) L(CreateProgram) L(GetError)
    L(ShaderSource) L(CompileShader) L(GetShaderiv) L(GetShaderInfoLog) L(AttachShader) L(BindAttribLocation) L(LinkProgram)
    L(GetProgramiv) L(GetProgramInfoLog) L(UseProgram) L(GetUniformLocation) L(Uniform1i) L(VertexAttribPointer)
    L(EnableVertexAttribArray) L(DrawArrays) L(ReadPixels) L(GetString)
#undef L
#undef F
    return 1;
}

static void entrega(void)
{
    if (!G.esw(g_dpy, g_sup)) { if (!g_fallos_swap++) LOG("eglSwapBuffers fallo: 0x%x\n", G.eerr()); }
    G.kpump();
}

/* fase 1: franjas de colores y una barra que se mueve; solo glClear + glScissor */
static void franjas(int ms)
{
    static const float col[7][3] = { {1,1,1}, {1,1,0}, {0,1,1}, {0,1,0}, {1,0,1}, {1,0,0}, {0,0,1} };
    long t0 = ahora_ms(), t;
    int i, n = 0;
    while ((t = ahora_ms() - t0) < ms) {
        G.Disable(0x0C11);                                  /* SCISSOR_TEST */
        G.ClearColor(0, 0, 0, 1); G.Clear(0x4000);
        G.Enable(0x0C11);
        for (i = 0; i < 7; i++) {
            G.Scissor(i * AN / 7, 80, AN / 7 + 1, AL - 80);
            G.ClearColor(col[i][0], col[i][1], col[i][2], 1); G.Clear(0x4000);
        }
        G.Scissor((int)((float)t * (AN - 100) / ms), 20, 100, 40);
        G.ClearColor(1, 1, 1, 1); G.Clear(0x4000);
        G.Disable(0x0C11);
        entrega();
        n++;
        espera_ms(15);
    }
    LOG("FASE 1 (franjas): %d imagenes en %d ms\n", n, ms);
}

static u32 shader(u32 tipo, const char *txt)
{
    char msj[512];
    int ok = 0, l = 0;
    u32 s = G.CreateShader(tipo);
    HITO(tipo == 0x8B31 ? "compilar shader de vertices" : "compilar shader de color");
    G.ShaderSource(s, 1, &txt, NULL);
    G.CompileShader(s);
    G.GetShaderiv(s, 0x8B81, &ok);
    if (!ok) { msj[0] = 0; G.GetShaderInfoLog(s, sizeof msj, &l, msj); LOG("ERROR al compilar el shader 0x%x: %s\n", tipo, msj); return 0; }
    return s;
}

static int prepara_video(void)
{
    static const char *vs = "attribute vec2 p; attribute vec2 t; varying vec2 v;\n"
        "void main() { v = t; gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *fs = "precision mediump float; varying vec2 v; uniform sampler2D ty, tu, tv;\n"
        "void main() { float y = 1.1643 * (texture2D(ty, v).r - 0.0625);\n"
        " float u = texture2D(tu, v).r - 0.5; float w = texture2D(tv, v).r - 0.5;\n"
        " gl_FragColor = vec4(y + 1.5958 * w, y - 0.39173 * u - 0.8129 * w, y + 2.017 * u, 1.0); }\n";
    static const float pos[8] = { -1, -1, 1, -1, -1, 1, 1, 1 }, tc[8] = { 0, 1, 1, 1, 0, 0, 1, 0 };
    char msj[512];
    int ok = 0, l = 0, i;
    u32 v, f, pr;
    {   /* el compilador de shaders de Nvidia usa simbolos de C++ que no declara: el programa se
         * enlaza con libecpp/libcpp (QCC65_NEEDED) para que ya esten cargados */
        void *cg;
        HITO("cargar libcgdrv.so");
        cg = dlopen("libcgdrv.so", RTLD_NOW);
        if (cg) LOG("libcgdrv.so: cargada\n");
        else { const char *e = dlerror(); LOG("libcgdrv.so: NO carga (%s)\n", e ? e : "?"); }
    }
    HITO("datos de la GPU");
    LOG("GPU: %s / %s\n", G.GetString(0x1F01), G.GetString(0x1F02));
    v = shader(0x8B31, vs); f = shader(0x8B30, fs);
    if (!v || !f) return 0;
    HITO("enlazar shaders");
    pr = G.CreateProgram();
    G.AttachShader(pr, v); G.AttachShader(pr, f);
    G.BindAttribLocation(pr, 0, "p"); G.BindAttribLocation(pr, 1, "t");
    G.LinkProgram(pr);
    G.GetProgramiv(pr, 0x8B82, &ok);
    if (!ok) { msj[0] = 0; G.GetProgramInfoLog(pr, sizeof msj, &l, msj); LOG("ERROR al enlazar: %s\n", msj); return 0; }
    G.UseProgram(pr);
    G.Uniform1i(G.GetUniformLocation(pr, "ty"), 0);
    G.Uniform1i(G.GetUniformLocation(pr, "tu"), 1);
    G.Uniform1i(G.GetUniformLocation(pr, "tv"), 2);
    G.VertexAttribPointer(0, 2, 0x1406, 0, 0, pos); G.EnableVertexAttribArray(0);
    G.VertexAttribPointer(1, 2, 0x1406, 0, 0, tc);  G.EnableVertexAttribArray(1);
    G.PixelStorei(0x0CF5, 1);                               /* UNPACK_ALIGNMENT */
    HITO("crear texturas");
    G.GenTextures(3, g_tex);
    for (i = 0; i < 3; i++) {
        G.ActiveTexture(0x84C0 + i);
        G.BindTexture(0x0DE1, g_tex[i]);
        G.TexParameteri(0x0DE1, 0x2801, 0x2601); G.TexParameteri(0x0DE1, 0x2800, 0x2601);      /* LINEAR */
        G.TexParameteri(0x0DE1, 0x2802, 0x812F); G.TexParameteri(0x0DE1, 0x2803, 0x812F);      /* CLAMP_TO_EDGE */
        G.TexImage2D(0x0DE1, 0, 0x1909, i ? AN / 2 : AN, i ? AL / 2 : AL, 0, 0x1909, 0x1401, NULL);
    }
    i = (int)G.GetError();
    LOG("Shaders y texturas listos (glGetError=0x%x)\n", i);
    return i == 0;
}

/* compara unos puntos pintados por la GPU con el color que deberian tener segun el YUV */
static int limita(float v) { v = v * 255.0f + 0.5f; return v < 0 ? 0 : v > 255 ? 255 : (int)v; }
static void muestras(const u8 *yuv)
{
    static const int px[4][2] = { { 100, 60 }, { 400, 150 }, { 700, 240 }, { 400, 420 } };
    int i, k, mal = 0;
    for (i = 0; i < 4; i++) {
        int x = px[i][0], y = px[i][1], d = 0, e[3];
        u8 c[4] = { 0, 0, 0, 0 };
        float Y = 1.1643f * (yuv[y * AN + x] / 255.0f - 0.0625f);
        float U = yuv[AN * AL + y / 2 * (AN / 2) + x / 2] / 255.0f - 0.5f;
        float V = yuv[AN * AL * 5 / 4 + y / 2 * (AN / 2) + x / 2] / 255.0f - 0.5f;
        e[0] = limita(Y + 1.5958f * V); e[1] = limita(Y - 0.39173f * U - 0.8129f * V); e[2] = limita(Y + 2.017f * U);
        G.ReadPixels(x, AL - 1 - y, 1, 1, 0x1908, 0x1401, c);
        for (k = 0; k < 3; k++) { int q = e[k] - c[k]; if (q < 0) q = -q; if (q > d) d = q; }
        if (d > 24) mal++;
        LOG("  punto %d,%d: GPU %d,%d,%d  esperado %d,%d,%d\n", x, y, c[0], c[1], c[2], e[0], e[1], e[2]);
    }
    LOG("COLORES: %s\n", mal ? "DISTINTOS" : "OK");
}

/* la llama el decodificador con cada imagen YUV 4:2:0 plana de 800x480 */
static void pinta(const u8 *yuv, u32 len)
{
    long objetivo;
    int i;
    const u8 *pl[3];
    if (len < AN * AL * 3 / 2) return;
    if (!g_pintadas) g_t_video = ahora_ms();
    pl[0] = yuv; pl[1] = yuv + AN * AL; pl[2] = pl[1] + AN * AL / 4;
    for (i = 0; i < 3; i++) {
        G.ActiveTexture(0x84C0 + i);
        G.TexSubImage2D(0x0DE1, 0, 0, 0, i ? AN / 2 : AN, i ? AL / 2 : AL, 0x1909, 0x1401, pl[i]);
    }
    if (!g_pintadas) HITO("pintar la primera imagen");
    G.DrawArrays(5, 0, 4);                                  /* TRIANGLE_STRIP */
    if (g_pintadas == 100) muestras(yuv);
    entrega();
    g_pintadas++;
    objetivo = g_t_video + g_pintadas * 100L / 3;           /* 30 fps */
    while (ahora_ms() < objetivo) espera_ms(2);
}

/* un numero grande de 7 segmentos con rectangulos de glClear (sin shaders) */
static void rect(int x, int y, int w, int h) { G.Scissor(x, y, w, h); G.Clear(0x4000); }
static void cifra(int c, int x, int y)
{
    static const u8 seg[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };
    int s = seg[c % 10];                                    /* bits: a b c d e f g; y crece hacia arriba */
    if (s & 1)  rect(x, y + 200, 120, 20);
    if (s & 2)  rect(x + 100, y + 110, 20, 110);
    if (s & 4)  rect(x + 100, y, 20, 110);
    if (s & 8)  rect(x, y, 120, 20);
    if (s & 16) rect(x, y, 20, 110);
    if (s & 32) rect(x, y + 110, 20, 110);
    if (s & 64) rect(x, y + 100, 120, 20);
}

/* abre una ventana en cada capa de la lista y ensena su numero: las que se vean estan activas */
static void barrido(void *cfg, const int *actx, const int *tam)
{
    static const int capas[] = { 36, 19, 35, 41, 43, 45, 51, 56, 0 };
    static const float col[8][3] = { {.6f,0,0}, {0,.5f,0}, {0,0,.7f}, {.5f,.4f,0}, {.5f,0,.5f}, {0,.5f,.5f}, {.7f,.3f,0}, {.3f,.3f,.3f} };
    int i, k;
    for (i = 0; capas[i]; i++) {
        char t[16];
        void *w, *nat = NULL, *sup = NULL, *ctx = NULL;
        snprintf(t, sizeof t, "%d", capas[i]);
        w = G.kwin(g_dpy, cfg, NULL);
        if (!w) { LOG("capa %s: sin ventana\n", t); continue; }
        if (!G.kiv(w, KD_TAMANO, tam) && !G.kcv(w, KD_TITULO, t) && !G.kreal(w, &nat) && (sup = G.ews(g_dpy, cfg, nat, NULL)) &&
            (ctx = G.ecc(g_dpy, cfg, NULL, actx)) && G.emc(g_dpy, sup, sup, ctx)) {
            g_sup = sup;
            for (k = 0; k < 30; k++) {
                G.Disable(0x0C11);
                G.ClearColor(col[i][0], col[i][1], col[i][2], 1); G.Clear(0x4000);
                G.Enable(0x0C11);
                G.ClearColor(1, 1, 1, 1);
                cifra(capas[i] / 10, 250, 130); cifra(capas[i] % 10, 430, 130);
                G.Disable(0x0C11);
                entrega();
                espera_ms(50);
            }
            LOG("capa %s: 30 imagenes\n", t);
        } else LOG("capa %s: fallo 0x%x\n", t, G.eerr());
        G.emc(g_dpy, NULL, NULL, NULL);
        if (ctx) G.edc(g_dpy, ctx);
        if (sup) G.eds(g_dpy, sup);
        G.kdest(w);
        G.kpump();
        espera_ms(150);
    }
    g_sup = NULL;
    LOG("RESULTADO: BARRIDO HECHO, fallos de eglSwapBuffers: %d\n", g_fallos_swap);
}

/* ultimo recurso: quitar nuestra ventana de la pantalla y salir */
static void de_emergencia(int sen)
{
    static volatile int ya;
    if (ya++) _exit(98);
    signal(SEN_ALARMA, _exit);          /* si cerrar la ventana tambien se atasca, salir en 3 s */
    alarm(3);
    LOG("EMERGENCIA: senal %d en [%s]\n", sen, g_hito);
    if (g_win) { void *w = g_win; int q; g_win = NULL; q = G.kdest(w); LOG("ventana cerrada de emergencia -> %d\n", q); }
    if (g_dpy) G.eterm(g_dpy);
    LOG("RESULTADO: FALLO en [%s]\n", g_hito);
    /* sin fclose: otro hilo puede estar escribiendo */
    if (g_out) fflush(g_out);
    fflush(NULL);
    sync();
    _exit(97);
}

#ifndef VER_SIN_MAIN          /* mmi_ruleta usa solo la ventana y las cifras */
static int g_argc; static char **g_argv;
static void *principal(void *nada)
{
    int argc = g_argc; char **argv = g_argv;
    static const int acfg[] = { 0x3033, 4, 0x3040, 4, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3038 };
    static const int actx[] = { 0x3098, 2, 0x3038 };
    static const int tam[2] = { AN, AL };
    const char *dir = argc > 1 ? argv[1] : "/net/mmx/fs/sda0/mib1_prueba";
    const char *fich = argc > 3 ? argv[3] : "/net/mmx/fs/sda0/mib1/media/demo_800x480.h264";
    const char *capa = argc > 4 ? argv[4] : "16";
    char ruta[256];
    void *cfg = NULL, *win = NULL, *nat = NULL, *ctx = NULL, *h;
    int n = 0, r, a = 0, b = 0, video = 0, listo = 0, oculta = strlen(capa) > 2;
    long ms = 0;
    unsigned int cpu = 0;

    (void)nada;
    snprintf(ruta, sizeof ruta, "%s/ver_video.txt", dir);
    g_out = fopen(ruta, "w");
    LOG("ver_video (mib1-carplay): capa %s, %s\n", capa, fich);
    if (!enlaza()) goto fin;
    r = G.kini();                               if (r) { LOG("ERROR kdInitializeNV %d\n", r); goto fin; }
    g_dpy = G.egd(NULL);
    if (!g_dpy || !G.ein(g_dpy, &a, &b))        { LOG("ERROR eglInitialize 0x%x\n", G.eerr()); goto fin; }
    if (!G.ech(g_dpy, acfg, &cfg, 1, &n) || !n) { LOG("ERROR eglChooseConfig 0x%x\n", G.eerr()); goto cierra; }
    if (!strcmp(fich, "barrido")) { barrido(cfg, actx, tam); goto cierra; }
    HITO("crear ventana");
    win = G.kwin(g_dpy, cfg, NULL);             if (!win) { LOG("ERROR kdCreateWindow\n"); goto cierra; }
    g_win = win;
    r = G.kiv(win, KD_TAMANO, tam);
    if (r || (r = G.kcv(win, KD_TITULO, capa)) || (r = G.kreal(win, &nat))) { LOG("ERROR al preparar la ventana: %d\n", r); goto cierra; }
    g_sup = G.ews(g_dpy, cfg, nat, NULL);       if (!g_sup) { LOG("ERROR eglCreateWindowSurface 0x%x\n", G.eerr()); goto cierra; }
    ctx = G.ecc(g_dpy, cfg, NULL, actx);
    if (!ctx || !G.emc(g_dpy, g_sup, g_sup, ctx)) { LOG("ERROR contexto 0x%x\n", G.eerr()); goto cierra; }
    G.Viewport(0, 0, AN, AL);
    LOG("Ventana creada en la capa %s\n", capa);
    listo = prepara_video();            /* antes de pintar nada: si esto falla, no se llega a ver nada raro */
    HITO("franjas");
    franjas(oculta ? 500 : 4000);

    HITO("abrir decodificador");
    if (listo && (h = dlopen("libnvomx.so", RTLD_NOW)) != NULL && cargar(h) && !p_init()) {
        if (abrir("OMX.Nvidia.h264.decode")) {
            g_al_foto = pinta;
            HITO("decodificar y pintar");
            cpu = clock();
            decodifica(fich, NULL, 0, 15);
            ms = ahora_ms() - g_t_video;
            cpu = clock() - cpu;
            p_freehandle(H);
            video = g_pintadas > 0;
        }
        p_deinit();
    }
    if (video && ms > 0) LOG("CPU de nuestro programa durante el video: %.0f %%\n", (float)cpu / 10.0f / (float)ms);
    if (video) LOG("FASE 2 (video): %d imagenes pintadas en %ld ms (%.1f fps)\n", g_pintadas, ms, ms > 0 ? g_pintadas * 1000.0 / ms : 0.0);
    LOG("fallos de eglSwapBuffers: %d, glGetError=0x%x\n", g_fallos_swap, G.GetError());
    LOG("RESULTADO: %s\n", g_fallos_swap ? "CON FALLOS" : video ? "FRANJAS Y VIDEO OK" : "SOLO FRANJAS");
cierra:
    HITO("cerrar");
    g_win = NULL;
    G.emc(g_dpy, NULL, NULL, NULL);
    if (ctx) G.edc(g_dpy, ctx);
    if (g_sup) G.eds(g_dpy, g_sup);
    if (win) { r = G.kdest(win); LOG("ventana cerrada -> %d\n", r); }
    G.eterm(g_dpy);
fin:
    LOG("FIN ver_video\n");
    if (g_out) fclose(g_out);
    fflush(NULL);
    sync();
    _exit(0);       /* sin destructores: las librerias de Nvidia fallan al salir con exit() */
    return NULL;
}

int main(int argc, char **argv)
{
    static const int sen[] = { 4, 6, 7, 8, 10, 11, 12, 15 };   /* ILL ABRT EMT/BUS FPE BUS SEGV SYS TERM */
    pthread_attr_t at;
    pthread_t h;
    unsigned i;
    g_argc = argc; g_argv = argv;
    for (i = 0; i < sizeof sen / sizeof *sen; i++) signal(sen[i], de_emergencia);
    signal(SEN_ALARMA, de_emergencia);
    alarm(30);
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 8 * 1024 * 1024);
    if (pthread_create(&h, &at, principal, NULL)) { printf("ERROR: no puedo crear el hilo\n"); return 1; }
    pthread_join(h, NULL);
    return 0;
}
#endif
