/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - gfx_sondeo: etapa 3 (reconocimiento de la pantalla de la MMI).
 * "egl" y "wfd" solo leen; "ventana" crea una ventana temporal (no cambia modos ni escribe nada).
 *   gfx_sondeo <carpeta> <seg> egl   inicializa EGL y pregunta fabricante/version/extensiones
 *   gfx_sondeo <carpeta> <seg> wfd   enumera dispositivos, puertos y pipelines de libWFD
 *   gfx_sondeo <carpeta> <seg> ventana [capa]   crea una ventana, por defecto en una capa que no se ve */
#include "mini_libc.h"

typedef unsigned int u32;
static FILE *g_out;
/* los argumentos se evaluan UNA sola vez: antes iban a printf y a fprintf, y un
 * LOG(..., cerrar_ventana()) la cerraba dos veces y bloqueaba la pantalla (22-12-2026) */
#define LOG(...) do { char log_[1200]; snprintf(log_, sizeof log_, __VA_ARGS__); printf("%s", log_); \
    if (g_out) { fprintf(g_out, "%s", log_); fflush(g_out); } } while (0)

/* prueba una libreria EGL concreta. Solo pregunta: no crea superficies ni dibuja. */
static int egl_una(const char *lib)
{
    void *h = dlopen(lib, RTLD_NOW);
    void *(*getdisp)(void *), *dpy;
    int (*init)(void *, int *, int *), (*term)(void *), (*err)(void), (*cfgs)(void *, void *, int, int *);
    const char *(*qs)(void *, int);
    int maj = 0, min = 0, r, k, n = 0;
    static const int nom[4] = { 0x3053, 0x3054, 0x3055, 0x308D };
    static const char *txt[4] = { "fabricante", "version", "extensiones", "APIs cliente" };
    if (!h) { const char *e = dlerror(); LOG("%s: no carga (%s)\n", lib, e ? e : "?"); return 0; }
    LOG("%s: cargada\n", lib);
    getdisp = (void *(*)(void *))dlsym(h, "eglGetDisplay");
    init = (int (*)(void *, int *, int *))dlsym(h, "eglInitialize");
    term = (int (*)(void *))dlsym(h, "eglTerminate");
    err = (int (*)(void))dlsym(h, "eglGetError");
    cfgs = (int (*)(void *, void *, int, int *))dlsym(h, "eglGetConfigs");
    qs = (const char *(*)(void *, int))dlsym(h, "eglQueryString");
    if (!getdisp || !init || !qs) { LOG("  faltan funciones EGL\n"); return 0; }
    dpy = getdisp(NULL);
    LOG("  eglGetDisplay(por defecto) -> %p  error=0x%x\n", dpy, err ? (u32)err() : 0);
    if (!dpy) return 0;
    r = init(dpy, &maj, &min);
    LOG("  eglInitialize -> %d  version %d.%d  error=0x%x\n", r, maj, min, err ? (u32)err() : 0);
    if (!r) return 0;
    for (k = 0; k < 4; k++) {
        const char *s = qs(dpy, nom[k]);
        LOG("  %s: %s\n", txt[k], s ? s : "(nulo)");
    }
    if (cfgs && cfgs(dpy, NULL, 0, &n)) LOG("  configuraciones: %d\n", n);
    if (term) term(dpy);
    LOG("  EGL OK con %s\n", lib);
    return 1;
}

static void egl(void)
{
    /* la buena es libEGL.so (Nvidia, en /lib). libEGL.so.1 es la generica de QNX: no sirve aqui
     * y cargar las dos en el mismo proceso lo hace fallar (visto en la ronda 2). */
    static const char *libs[] = { "libEGL.so", NULL };
    static const char *otras[] = { "libGLESv2.so", "libGLESv2.so.1", "libnvwinsys.so", "libnvrm.so",
        "libnvddk_2d.so", "libnvddk_2d_v2.so", "libgf.so.1", "libWFD.so.1", "libKD.so", NULL };
    const char *e = getenv("LD_LIBRARY_PATH");
    int k, ok = 0;
    LOG("LD_LIBRARY_PATH=%s\n", e ? e : "(no definido)");
    for (k = 0; otras[k]; k++) {
        void *h = dlopen(otras[k], RTLD_NOW);
        LOG("  %-20s %s\n", otras[k], h ? "SI" : "no");
        if (h) dlclose(h);
    }
    for (k = 0; libs[k]; k++) ok |= egl_una(libs[k]);
    LOG("RESULTADO: %s\n", ok ? "EGL OK" : "EGL NO DISPONIBLE");
}

static void wfd(void)
{
    void *h = dlopen("libWFD.so.1", RTLD_NOW);
    int (*enumdev)(int *, int, const int *);
    void *(*create)(int, const int *);
    int (*enumport)(void *, int *, int, const int *), (*enumpipe)(void *, int *, int, const int *);
    int (*geterr)(void *);
    void (*destroy)(void *);
    int ids[16], n, i, np, npi, pid[16];
    void *dev;
    if (!h) { LOG("ERROR: no carga libWFD.so.1\n"); return; }
    enumdev = (int (*)(int *, int, const int *))dlsym(h, "wfdEnumerateDevices");
    create = (void *(*)(int, const int *))dlsym(h, "wfdCreateDevice");
    enumport = (int (*)(void *, int *, int, const int *))dlsym(h, "wfdEnumeratePorts");
    enumpipe = (int (*)(void *, int *, int, const int *))dlsym(h, "wfdEnumeratePipelines");
    geterr = (int (*)(void *))dlsym(h, "wfdGetError");
    destroy = (void (*)(void *))dlsym(h, "wfdDestroyDevice");
    if (!enumdev || !create || !enumport || !enumpipe || !destroy) { LOG("ERROR: faltan funciones WFD\n"); return; }
    n = enumdev(ids, 16, NULL);
    LOG("wfdEnumerateDevices -> %d dispositivos:", n);
    for (i = 0; i < n && i < 16; i++) LOG(" %d", ids[i]);
    LOG("\n");
    LOG("entorno: GRAPHICS_ROOT=%s\n", getenv("GRAPHICS_ROOT") ? getenv("GRAPHICS_ROOT") : "(no definido)");
    { static const int atr[1] = { 0 };
      int ii;
      dev = create(0, NULL);
      LOG("wfdCreateDevice(0=por defecto, NULL) -> %p\n", dev);
      if (dev) destroy(dev);
      for (ii = 0; ii < n && ii < 2; ii++) {
          dev = create(ids[ii], atr);
          LOG("wfdCreateDevice(%d, lista vacia) -> %p\n", ids[ii], dev);
          if (dev) destroy(dev);
      } }
    for (i = 0; i < n && i < 4; i++) {
        dev = create(ids[i], NULL);
        LOG("wfdCreateDevice(%d) -> %p  error=0x%x\n", ids[i], dev, (dev && geterr) ? (u32)geterr(dev) : 0);
        if (!dev) continue;
        np = enumport(dev, pid, 16, NULL);
        LOG("  puertos: %d:", np);
        { int k; for (k = 0; k < np && k < 16; k++) LOG(" %d", pid[k]); }
        LOG("\n");
        npi = enumpipe(dev, pid, 16, NULL);
        LOG("  pipelines: %d:", npi);
        { int k; for (k = 0; k < npi && k < 16; k++) LOG(" %d", pid[k]); }
        LOG("\n");
        destroy(dev);
        LOG("  wfdDestroyDevice ok\n");
    }
}

/* Crea una ventana como cualquier programa de la MMI (libKD + EGL), pinta unos fotogramas de
 * un color y la cierra. El gestor (displaymanager) lee el titulo de la ventana como un numero
 * de capa y solo la ensena si esa capa esta en la vista actual: con un numero que nadie usa
 * la ventana existe pero NO se ve. Comprueba todo el camino sin tocar la pantalla. */
#define KD_TAMANO 66
#define KD_TITULO 69
static void ventana(const char *capa)
{
    static const int acfg[] = { 0x3033, 4, 0x3040, 4, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3038 };
    static const int actx[] = { 0x3098, 2, 0x3038 };
    int tam[2] = { 800, 480 };
    void *k = dlopen("libKD.so", RTLD_NOW), *e = dlopen("libEGL.so", RTLD_NOW), *g = dlopen("libGLESv2.so", RTLD_NOW);
    void *dpy, *cfg = NULL, *win = NULL, *nat = NULL, *sup = NULL, *ctx = NULL;
    int n = 0, r, maj = 0, min = 0, i, bien = 0;
    int (*kini)(void), (*kreal)(void *, void **), (*kiv)(void *, int, const int *), (*kcv)(void *, int, const char *);
    int (*kdest)(void *), (*kpump)(void), (*kerr)(void);
    void *(*kwin)(void *, void *, void *);
    void *(*egd)(void *), *(*ews)(void *, void *, void *, const int *), *(*ecc)(void *, void *, void *, const int *);
    int (*ein)(void *, int *, int *), (*ech)(void *, const int *, void **, int, int *), (*emc)(void *, void *, void *, void *);
    int (*esw)(void *, void *), (*eds)(void *, void *), (*edc)(void *, void *), (*eterm)(void *), (*eerr)(void);
    void (*gcc)(float, float, float, float), (*gcl)(unsigned);
    LOG("libKD=%s libEGL=%s libGLESv2=%s\n", k ? "SI" : "no", e ? "SI" : "no", g ? "SI" : "no");
    if (!k || !e || !g) return;
#define F(v, h, nom) *(void **)&v = dlsym(h, nom); if (!v) { LOG("falta %s\n", nom); return; }
    F(kini, k, "kdInitializeNV") F(kwin, k, "kdCreateWindow") F(kreal, k, "kdRealizeWindow")
    F(kiv, k, "kdSetWindowPropertyiv") F(kcv, k, "kdSetWindowPropertycv") F(kdest, k, "kdDestroyWindow")
    F(kpump, k, "kdPumpEvents") F(kerr, k, "kdGetError")
    F(egd, e, "eglGetDisplay") F(ein, e, "eglInitialize") F(ech, e, "eglChooseConfig") F(ews, e, "eglCreateWindowSurface")
    F(ecc, e, "eglCreateContext") F(emc, e, "eglMakeCurrent") F(esw, e, "eglSwapBuffers") F(eds, e, "eglDestroySurface")
    F(edc, e, "eglDestroyContext") F(eterm, e, "eglTerminate") F(eerr, e, "eglGetError")
    F(gcc, g, "glClearColor") F(gcl, g, "glClear")
#undef F
    r = kini();                          LOG("kdInitializeNV -> %d\n", r);
    if (r) return;
    dpy = egd(NULL);                     LOG("eglGetDisplay -> %p\n", dpy);
    if (!dpy) return;
    r = ein(dpy, &maj, &min);            LOG("eglInitialize -> %d (%d.%d)\n", r, maj, min);
    if (!r) return;
    r = ech(dpy, acfg, &cfg, 1, &n);     LOG("eglChooseConfig -> %d, encontradas=%d\n", r, n);
    if (!r || n < 1) goto fin;
    win = kwin(dpy, cfg, NULL);          LOG("kdCreateWindow -> %p kdError=%d\n", win, kerr());
    if (!win) goto fin;
    r = kiv(win, KD_TAMANO, tam);        LOG("tamano 800x480 -> %d\n", r);
    r = kcv(win, KD_TITULO, capa);       LOG("titulo (capa) \"%s\" -> %d\n", capa, r);
    r = kreal(win, &nat);                LOG("kdRealizeWindow -> %d nativa=%p\n", r, nat);
    if (r) goto fin;
    sup = ews(dpy, cfg, nat, NULL);      LOG("eglCreateWindowSurface -> %p error=0x%x\n", sup, eerr());
    if (!sup) goto fin;
    ctx = ecc(dpy, cfg, NULL, actx);     LOG("eglCreateContext -> %p error=0x%x\n", ctx, eerr());
    if (!ctx) goto fin;
    r = emc(dpy, sup, sup, ctx);         LOG("eglMakeCurrent -> %d error=0x%x\n", r, eerr());
    if (!r) goto fin;
    for (i = 0; i < 30; i++) {
        kpump();
        gcc(0.0f, 0.6f, 0.2f, 1.0f);
        gcl(0x4000);
        r = esw(dpy, sup);
        if (i == 0 || !r) LOG("fotograma %d: eglSwapBuffers -> %d error=0x%x\n", i, r, eerr());
        if (!r) break;
        bien++;
        usleep(50000);
    }
    LOG("fotogramas entregados: %d de 30\n", bien);
fin:
    emc(dpy, NULL, NULL, NULL);
    if (ctx) edc(dpy, ctx);
    if (sup) eds(dpy, sup);
    if (win) { r = kdest(win); LOG("kdDestroyWindow -> %d\n", r); }
    eterm(dpy);
    LOG("RESULTADO: %s\n", bien == 30 ? "VENTANA OK" : "VENTANA CON FALLOS");
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "/net/mmx/fs/sda0/mib1_prueba";
    const char *modo = argc > 3 ? argv[3] : "egl";
    char ruta[256];
    snprintf(ruta, sizeof ruta, "%s/gfx_sondeo_%s.txt", dir, modo);
    g_out = fopen(ruta, "w");
    LOG("gfx_sondeo (mib1-carplay): modo %s\n", modo);
    if (!strcmp(modo, "egl")) egl();
    else if (!strcmp(modo, "wfd")) wfd();
    else if (!strcmp(modo, "ventana")) ventana(argc > 4 ? argv[4] : "9999");
    else LOG("modo desconocido\n");
    LOG("FIN gfx_sondeo\n");
    if (g_out) fclose(g_out);
    fflush(NULL);
    _exit(0);      /* sin return: las librerias de Nvidia fallan en sus destructores al salir con exit() */
    return 0;
}
