/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - omx_prueba: etapa 2 (decodificar H.264 con el chip de la MMI).
 *
 * Usa libnvomx.so (OpenMAX IL estandar 1.1, componentes Nvidia). Sin cabeceras
 * de OMX: las estructuras estan escritas a mano segun OMX_Core.h/OMX_Component.h
 * y OMX_Video.h 1.1.2 (ARM 32 bits). TODO se registra paso a paso: si algo falla
 * el informe dice en que llamada y con que codigo.
 *
 *   omx_prueba <carpeta> <seg> lista            lista componentes y roles
 *   omx_prueba <carpeta> <seg> sonda            abre OMX.Nvidia.h264.decode y vuelca puertos
 *   omx_prueba <carpeta> <seg> decodifica <h264> [salida.yuv] [normal|csd] [componente]
 *       normal: SPS+PPS+imagen juntos en el primer buffer
 *       csd   : SPS+PPS en un buffer aparte marcado CODECCONFIG
 *
 * "decodifica" lee un H.264 Annex-B (800x480), lo parte en unidades de acceso, lo
 * mete al decodificador y cuenta los fotogramas de salida; guarda el primero. */
#include "mini_libc.h"

typedef unsigned char u8;
typedef unsigned int u32;
typedef int s32;

#define OMXVER 0x00020101u
#define E_NOMORE 0x8000100Eu

static FILE *g_out;
/* los argumentos se evaluan UNA sola vez: antes iban a printf y a fprintf, y un
 * LOG(..., cerrar_ventana()) la cerraba dos veces y bloqueaba la pantalla (22-12-2026) */
#define LOG(...) do { char log_[1200]; snprintf(log_, sizeof log_, __VA_ARGS__); printf("%s", log_); \
    if (g_out) { fprintf(g_out, "%s", log_); fflush(g_out); } } while (0)

typedef struct {
    u32 nSize, nVersion; u8 *pBuffer; u32 nAllocLen, nFilledLen, nOffset;
    void *pAppPrivate, *pPlatformPrivate, *pInputPortPrivate, *pOutputPortPrivate;
    void *hMarkTargetComponent; void *pMarkData; u32 nTickCount;
    long long nTimeStamp; u32 nFlags, nOutputPortIndex, nInputPortIndex;
} bh_t;

typedef struct { u32 nSize, nVersion; void *priv, *app; void *fn[18]; } comp_t;
enum { F_GETVER, F_CMD, F_GETPAR, F_SETPAR, F_GETCFG, F_SETCFG, F_EXTIDX, F_GETSTATE,
       F_TUNNEL, F_USEBUF, F_ALLOC, F_FREE, F_EMPTY, F_FILL, F_SETCB, F_DEINIT, F_USEEGL, F_ROLE };

typedef u32 (*cmd_t)(void *, u32, u32, void *);
typedef u32 (*par_t)(void *, u32, void *);
typedef u32 (*ext_t)(void *, const char *, u32 *);
typedef u32 (*state_t)(void *, u32 *);
typedef u32 (*alloc_t)(void *, bh_t **, u32, void *, u32);
typedef u32 (*free_t)(void *, u32, bh_t *);
typedef u32 (*buf_t)(void *, bh_t *);
typedef u32 (*role_t)(void *, u8 *, u32);

typedef struct {
    u32 (*ev)(void *, void *, u32, u32, u32, void *);
    u32 (*empty)(void *, void *, bh_t *);
    u32 (*fill)(void *, void *, bh_t *);
} cb_t;

typedef struct {
    u32 nSize, nVersion, nPortIndex, eDir, nBufferCountActual, nBufferCountMin, nBufferSize,
        bEnabled, bPopulated, eDomain;
    char *cMIMEType; void *pNativeRender; u32 nFrameWidth, nFrameHeight; s32 nStride;
    u32 nSliceHeight, nBitrate, xFramerate, bFlagErrorConcealment, eCompressionFormat, eColorFormat;
    void *pNativeWindow;
    u32 bBuffersContiguous, nBufferAlignment;
} portdef_t;

typedef struct { u32 nSize, nVersion, nPortIndex, nIndex, eCompressionFormat, eColorFormat, xFramerate; } vfmt_t;
typedef struct { u32 nSize, nVersion, nPorts, nStartPortNumber; } portparam_t;

static u32 (*p_init)(void);
static u32 (*p_deinit)(void);
static u32 (*p_getname)(char *, u32, u32);
static u32 (*p_gethandle)(void **, const char *, void *, cb_t *);
static u32 (*p_freehandle)(void *);
static u32 (*p_roles)(const char *, u32 *, u8 **);

static comp_t *C;
static void *H;

#define CMD(c, p, d)      ((cmd_t)C->fn[F_CMD])(H, c, p, d)
#define GETPAR(i, p)      ((par_t)C->fn[F_GETPAR])(H, i, p)
#define SETPAR(i, p)      ((par_t)C->fn[F_SETPAR])(H, i, p)

/* ---- eventos y colas (los callbacks llegan en hilos del componente) ----
 * La MMI tiene dos nucleos: hace falta una barrera entre escribir el dato y avisar. */
#define BARRERA() __sync_synchronize()
#define NEV 64
static volatile struct { u32 ev, d1, d2; } g_ev[NEV];
static volatile int g_ev_n;                  /* solo crece */
#define NQ 64
static bh_t *volatile g_inq[NQ], *volatile g_outq[NQ];
static volatile int g_inh, g_int, g_outh, g_outt;

static u32 al_evento(void *h, void *app, u32 ev, u32 d1, u32 d2, void *pd)
{
    int n = g_ev_n;
    (void)h; (void)app; (void)pd;
    if (n >= NEV) return 0;
    g_ev[n].ev = ev; g_ev[n].d1 = d1; g_ev[n].d2 = d2;
    BARRERA();
    g_ev_n = n + 1;
    return 0;
}
static u32 al_vacio(void *h, void *app, bh_t *b)
{
    (void)h; (void)app;
    g_inq[g_inh] = b; BARRERA(); g_inh = (g_inh + 1) % NQ;
    return 0;
}
static u32 al_lleno(void *h, void *app, bh_t *b)
{
    (void)h; (void)app;
    g_outq[g_outh] = b; BARRERA(); g_outh = (g_outh + 1) % NQ;
    return 0;
}

static void espera_ms(int ms) { usleep(ms * 1000); }
static long ahora_ms(void)
{
    struct timespec t;
    clock_gettime(0, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

static const char *nom_estado(u32 s)
{
    switch (s) { case 0: return "Invalid"; case 1: return "Loaded"; case 2: return "Idle";
                 case 3: return "Executing"; case 4: return "Pause"; case 5: return "WaitForResources";
                 default: return "?"; }
}

static const char *nom_evento(u32 e)
{
    switch (e) { case 0: return "CmdComplete"; case 1: return "ERROR"; case 2: return "Mark";
                 case 3: return "PortSettingsChanged"; case 4: return "BufferFlag"; default: return "otro"; }
}

/* espera el CmdComplete de una orden (cmd: 0 estado, 2 cerrar puerto, 3 abrir puerto) entre
 * los eventos llegados desde 'desde'. 1 = llego, 0 = error o tiempo agotado */
static int espera_cmd(int desde, u32 cmd, u32 dato, int ms)
{
    long t0 = ahora_ms();
    int i;
    for (;;) {
        int n = g_ev_n;
        BARRERA();
        for (i = desde; i < n; i++) {
            if (g_ev[i].ev == 0 && g_ev[i].d1 == cmd && g_ev[i].d2 == dato) return 1;
            if (g_ev[i].ev == 1) return 0;
        }
        if (ahora_ms() - t0 > ms) return 0;
        espera_ms(5);
    }
}

static void vuelca_eventos(void)
{
    int i;
    for (i = 0; i < g_ev_n; i++)
        LOG("  evento %d: %s (%u) d1=0x%x d2=0x%x\n", i, nom_evento(g_ev[i].ev), g_ev[i].ev, g_ev[i].d1, g_ev[i].d2);
}

static int cargar(void *h)
{
    p_init = (u32 (*)(void))dlsym(h, "OMX_Init");
    p_deinit = (u32 (*)(void))dlsym(h, "OMX_Deinit");
    p_getname = (u32 (*)(char *, u32, u32))dlsym(h, "OMX_ComponentNameEnum");
    p_gethandle = (u32 (*)(void **, const char *, void *, cb_t *))dlsym(h, "OMX_GetHandle");
    p_freehandle = (u32 (*)(void *))dlsym(h, "OMX_FreeHandle");
    p_roles = (u32 (*)(const char *, u32 *, u8 **))dlsym(h, "OMX_GetRolesOfComponent");
    return p_init && p_deinit && p_getname && p_gethandle && p_freehandle && p_roles;
}

static void lista(void)
{
    char nom[160];
    u32 i, r;
    for (i = 0; i < 200; i++) {
        r = p_getname(nom, sizeof nom, i);
        if (r) { if (r != E_NOMORE) LOG("  (fin de la lista, codigo 0x%x)\n", r); break; }
        LOG("  [%2u] %s", i, nom);
        if (strstr(nom, "264") || strstr(nom, "video") || strstr(nom, "render") || strstr(nom, "image") ||
            strstr(nom, "mpeg") || strstr(nom, "vc1")) {
            u32 nr = 0, k;
            r = p_roles(nom, &nr, NULL);
            if (!r && nr) {
                u8 *buf = (u8 *)malloc(nr * 128);
                u8 **rp = (u8 **)malloc(nr * 4);
                if (buf && rp) {
                    for (k = 0; k < nr; k++) rp[k] = buf + k * 128;
                    r = p_roles(nom, &nr, rp);
                    if (!r) for (k = 0; k < nr; k++) LOG("  rol=%s", (char *)rp[k]);
                }
            }
        }
        LOG("\n");
    }
}

static int abrir(const char *nombre)
{
    static cb_t cb = { al_evento, al_vacio, al_lleno };
    u32 r = p_gethandle(&H, nombre, NULL, &cb);
    LOG("OMX_GetHandle(%s) -> 0x%x%s\n", nombre, r, r ? " (FALLO)" : " (ok)");
    if (r || !H) return 0;
    C = (comp_t *)H;
    LOG("  componente: nSize=%u version=%08x\n", C->nSize, C->nVersion);
    return 1;
}

static void vuelca_puerto(u32 n)
{
    portdef_t d;
    vfmt_t f;
    u32 r, k;
    char *p = (char *)&d;
    for (k = 0; k < sizeof d; k++) p[k] = 0;
    d.nSize = sizeof d; d.nVersion = OMXVER; d.nPortIndex = n;
    r = GETPAR(0x02000001, &d);
    LOG("  PUERTO %u: GetParameter(PortDefinition) -> 0x%x\n", n, r);
    if (r) return;
    LOG("    sentido=%s dominio=%u buffers actual=%u min=%u tam=%u habilitado=%u poblado=%u\n",
        d.eDir == 0 ? "ENTRADA" : "SALIDA", d.eDomain, d.nBufferCountActual, d.nBufferCountMin,
        d.nBufferSize, d.bEnabled, d.bPopulated);
    LOG("    video: %ux%u stride=%d slice=%u bitrate=%u fps(Q16)=%u coding=%u color=%u mime=%s\n",
        d.nFrameWidth, d.nFrameHeight, d.nStride, d.nSliceHeight, d.nBitrate, d.xFramerate,
        d.eCompressionFormat, d.eColorFormat, d.cMIMEType ? d.cMIMEType : "-");
    for (k = 0; k < 16; k++) {
        char *q = (char *)&f;
        u32 j;
        for (j = 0; j < sizeof f; j++) q[j] = 0;
        f.nSize = sizeof f; f.nVersion = OMXVER; f.nPortIndex = n; f.nIndex = k;
        r = GETPAR(0x06000001, &f);
        if (r) { if (r != E_NOMORE) LOG("    formato %u -> 0x%x\n", k, r); break; }
        LOG("    formato %u: coding=%u color=%u fps=%u\n", k, f.eCompressionFormat, f.eColorFormat, f.xFramerate);
    }
}

/* vuelca en crudo (palabras de 32 bits) lo que devuelve GetParameter/GetConfig de un indice de extension */
static void vuelca_crudo(const char *nombre, u32 puerto, int config)
{
    u32 w[256], idx = 0, r, k;
    for (k = 0; k < 256; k++) w[k] = 0;
    r = ((ext_t)C->fn[F_EXTIDX])(H, nombre, &idx);
    if (r) { LOG("  %s: sin indice (0x%x)\n", nombre, r); return; }
    w[0] = sizeof w; w[1] = OMXVER; w[2] = puerto;
    r = ((par_t)C->fn[config ? F_GETCFG : F_GETPAR])(H, idx, w);
    LOG("  %s (puerto %u) -> 0x%x :", nombre, puerto, r);
    if (!r) for (k = 2; k < 12; k++) LOG(" %08x", w[k]);
    LOG("\n");
}

static void sonda(void)
{
    portparam_t pp;
    u32 r, i, st = 99, idx;
    static const char *ext[] = { "OMX.Nvidia.index.param.streamtype", "OMX.Nvidia.index.param.outputformat",
        "OMX.Nvidia.index.param.maxframes", "OMX.Nvidia.index.param.lowmemmode",
        "OMX.Nvidia.index.config.video.capabilities", NULL };
    pp.nSize = sizeof pp; pp.nVersion = OMXVER; pp.nPorts = 0; pp.nStartPortNumber = 0;
    r = GETPAR(0x01000004, &pp);
    LOG("  GetParameter(VideoInit) -> 0x%x  puertos=%u primero=%u\n", r, pp.nPorts, pp.nStartPortNumber);
    r = ((state_t)C->fn[F_GETSTATE])(H, &st);
    LOG("  estado inicial: %s (0x%x)\n", nom_estado(st), r);
    for (i = 0; i < pp.nPorts && i < 4; i++) vuelca_puerto(pp.nStartPortNumber + i);
    for (i = 0; ext[i]; i++) {
        idx = 0;
        r = ((ext_t)C->fn[F_EXTIDX])(H, ext[i], &idx);
        LOG("  extension %s -> 0x%x indice=0x%x\n", ext[i], r, idx);
    }
    vuelca_crudo("OMX.Nvidia.index.param.streamtype", 0, 0);
    vuelca_crudo("OMX.Nvidia.index.param.outputformat", 1, 0);
    vuelca_crudo("OMX.Nvidia.index.param.maxframes", 0, 0);
    vuelca_crudo("OMX.Nvidia.index.param.lowmemmode", 0, 0);
    vuelca_crudo("OMX.Nvidia.index.config.video.capabilities", 0, 1);
}

/* ---- decodificacion ---- */
static u8 *g_file;
static u32 g_len;

/* siguiente codigo de inicio 00 00 01 desde 'desde'; devuelve posicion del primer 00 o -1 */
static int sig_inicio(u32 desde)
{
    u32 i;
    for (i = desde; i + 3 <= g_len; i++)
        if (g_file[i] == 0 && g_file[i + 1] == 0 && g_file[i + 2] == 1) return (int)i;
    return -1;
}

/* devuelve la siguiente unidad de acceso [ini,fin): NALs hasta incluir un VCL (tipo 1 o 5) */
static int sig_au(u32 *pos, u32 *ini, u32 *fin)
{
    u32 p = *pos;
    int a = sig_inicio(p);
    if (a < 0) return 0;
    *ini = (u32)a;
    for (;;) {
        int b = sig_inicio((u32)a + 3);
        u32 fin_nal = b < 0 ? g_len : (u32)b;
        u8 tipo = g_file[a + 3] & 31;
        /* un cero extra antes del codigo de inicio de 4 bytes pertenece al siguiente */
        if (b > 0 && g_file[b - 1] == 0) fin_nal = (u32)b - 1;
        if (b < 0) { *fin = g_len; *pos = g_len; return 1; }
        if (tipo == 1 || tipo == 5) {
            *fin = fin_nal;
            *pos = fin_nal;
            return 1;
        }
        a = b;
    }
}

static bh_t *g_inb[16], *g_outb[16];
static int g_nin, g_nout, g_fuera;           /* g_fuera: buffers de salida en manos del componente */
static u8 *g_foto; static u32 g_foto_len;    /* copia del primer fotograma */
static int g_rec, g_eos; static u32 g_bytes;
static void (*g_al_foto)(const u8 *, u32);   /* si se define, recibe cada imagen decodificada */
static long g_t0, g_t_primero;

static u32 lee_puerto(u32 n, portdef_t *d)
{
    memset(d, 0, sizeof *d);
    d->nSize = sizeof *d; d->nVersion = OMXVER; d->nPortIndex = n;
    return GETPAR(0x02000001, d);
}

static int reserva(u32 puerto, bh_t **v, int *n, const char *nom)
{
    portdef_t d;
    u32 r = lee_puerto(puerto, &d), k;
    *n = 0;
    if (r) { LOG("GetParameter(puerto %u) -> 0x%x\n", puerto, r); return 0; }
    if (d.nBufferCountActual > 16) { LOG("%s: pide %u buffers, demasiados\n", nom, d.nBufferCountActual); return 0; }
    for (k = 0; k < d.nBufferCountActual; k++) {
        r = ((alloc_t)C->fn[F_ALLOC])(H, &v[k], puerto, NULL, d.nBufferSize);
        if (r || !v[k]) { LOG("AllocateBuffer %s %u -> 0x%x (FALLO)\n", nom, k, r); return 0; }
        (*n)++;
    }
    LOG("Buffers de %s: %d x %u bytes", nom, *n, d.nBufferSize);
    if (*n) LOG("  (cabecera: nSize=%u nAllocLen=%u datos=%p)", v[0]->nSize, v[0]->nAllocLen, (void *)v[0]->pBuffer);
    LOG("\n");
    return *n > 0;
}

static int pide_salida(bh_t *b)
{
    u32 r;
    b->nFilledLen = 0; b->nOffset = 0; b->nFlags = 0;
    r = ((buf_t)C->fn[F_FILL])(H, b);
    if (r) { LOG("FillThisBuffer -> 0x%x\n", r); return 0; }
    g_fuera++;
    return 1;
}

/* recoge los buffers de salida que ya ha devuelto el componente */
static void recoge(int repone)
{
    while (g_outt != g_outh) {
        bh_t *b;
        BARRERA();
        b = g_outq[g_outt];
        g_outt = (g_outt + 1) % NQ;
        g_fuera--;
        if (b->nFlags & 1) g_eos = 1;
        if (b->nFilledLen) {
            if (!g_rec) {
                g_t_primero = ahora_ms() - g_t0;
                g_foto = (u8 *)malloc(b->nFilledLen);
                if (g_foto) { g_foto_len = b->nFilledLen; memcpy(g_foto, b->pBuffer + b->nOffset, g_foto_len); }
            }
            g_rec++;
            if (g_al_foto) g_al_foto(b->pBuffer + b->nOffset, b->nFilledLen);
            g_bytes += b->nFilledLen;
        }
        if (repone && !g_eos) pide_salida(b);
    }
}

/* el decodificador ha visto el tamano real del video: hay que rehacer la salida */
static int rehace_salida(u32 pout)
{
    int ev = g_ev_n, i;
    long t = ahora_ms();
    u32 r;
    LOG("CAMBIO DE PUERTO: rehago los buffers de salida\n");
    r = CMD(2, pout, NULL);
    if (r) { LOG("  cerrar puerto -> 0x%x\n", r); return 0; }
    while (g_fuera > 0 && ahora_ms() - t < 3000) { recoge(0); espera_ms(2); }
    if (g_fuera > 0) LOG("  AVISO: %d buffers sin devolver\n", g_fuera);
    for (i = 0; i < g_nout; i++) ((free_t)C->fn[F_FREE])(H, pout, g_outb[i]);
    g_nout = 0; g_fuera = 0;
    if (!espera_cmd(ev, 2, pout, 3000)) { LOG("  el puerto no se cerro\n"); return 0; }
    ev = g_ev_n;
    r = CMD(3, pout, NULL);
    if (r) { LOG("  abrir puerto -> 0x%x\n", r); return 0; }
    if (!reserva(pout, g_outb, &g_nout, "salida (nuevos)")) return 0;
    if (!espera_cmd(ev, 3, pout, 3000)) { LOG("  el puerto no se abrio\n"); return 0; }
    vuelca_puerto(pout);
    for (i = 0; i < g_nout; i++) if (!pide_salida(g_outb[i])) return 0;
    return 1;
}

/* donde empieza la imagen (primer NAL de tipo 1..5) dentro de una unidad de acceso */
static u32 inicio_imagen(u32 ini, u32 fin)
{
    int a = sig_inicio(ini);
    while (a >= 0 && (u32)a + 3 < fin) {
        u8 t = g_file[a + 3] & 31;
        if (t >= 1 && t <= 5) return ((u32)a > ini && g_file[a - 1] == 0) ? (u32)a - 1 : (u32)a;
        a = sig_inicio((u32)a + 3);
    }
    return ini;
}

static void decodifica(const char *fich, const char *salida, int csd, int seg)
{
    portparam_t pp;
    portdef_t d;
    u32 r, st = 0, pin, pout, pos = 0, ini = 0, fin = 0, corte, aus = 0;
    int i, ev, vistos = 0, pend = 0, acabado = 0, mal = 0;
    long t1;
    FILE *f;

    f = fopen(fich, "r");
    if (!f) { LOG("ERROR: no puedo abrir %s\n", fich); return; }
    g_file = (u8 *)malloc(2 * 1024 * 1024);
    if (!g_file) { LOG("ERROR: sin memoria\n"); fclose(f); return; }
    g_len = (u32)fread(g_file, 1, 2 * 1024 * 1024, f);
    fclose(f);
    LOG("Fichero %s: %u bytes, envio %s\n", fich, g_len, csd ? "con SPS/PPS aparte (csd)" : "normal");
    if (g_len < 100) { LOG("ERROR: fichero vacio\n"); return; }

    memset(&pp, 0, sizeof pp);
    pp.nSize = sizeof pp; pp.nVersion = OMXVER;
    r = GETPAR(0x01000004, &pp);
    if (r) { LOG("ERROR: GetParameter(VideoInit) -> 0x%x\n", r); return; }
    pin = pp.nStartPortNumber; pout = pin + 1;

    r = lee_puerto(pin, &d);
    if (!r) { d.nFrameWidth = 800; d.nFrameHeight = 480; d.eCompressionFormat = 7; r = SETPAR(0x02000001, &d); }
    LOG("Entrada 800x480 AVC -> 0x%x\n", r);
    r = lee_puerto(pout, &d);
    if (!r) { d.nFrameWidth = 800; d.nFrameHeight = 480; r = SETPAR(0x02000001, &d); }
    LOG("Salida 800x480 -> 0x%x\n", r);
    vuelca_puerto(pin);
    vuelca_puerto(pout);

    /* Loaded -> Idle: la orden no se completa hasta tener todos los buffers */
    ev = g_ev_n;
    r = CMD(0, 2, NULL);
    LOG("SendCommand(Idle) -> 0x%x\n", r);
    if (r) return;
    if (!reserva(pin, g_inb, &g_nin, "entrada") || !reserva(pout, g_outb, &g_nout, "salida")) goto fin;
    i = espera_cmd(ev, 0, 2, 8000);
    LOG("Idle %s\n", i ? "ALCANZADO" : "NO alcanzado");
    if (!i) goto fin;

    ev = g_ev_n;
    r = CMD(0, 3, NULL);
    i = r ? 0 : espera_cmd(ev, 0, 3, 8000);
    LOG("SendCommand(Executing) -> 0x%x  Executing %s\n", r, i ? "ALCANZADO" : "NO alcanzado");
    if (!i) goto fin;

    vistos = g_ev_n;
    g_t0 = ahora_ms();
    for (i = 0; i < g_nout; i++) if (!pide_salida(g_outb[i])) goto fin;
    for (i = 0; i < g_nin; i++) { g_inq[g_inh] = g_inb[i]; g_inh = (g_inh + 1) % NQ; }

    while (!g_eos && !mal && ahora_ms() - g_t0 < seg * 1000L) {
        while (!acabado && g_int != g_inh) {
            bh_t *b;
            u32 des, hasta, marcas = 0x10;                  /* ENDOFFRAME */
            if (!pend) {
                if (!sig_au(&pos, &ini, &fin)) { acabado = 1; break; }
                pend = 1;
            }
            des = ini; hasta = fin;
            if (csd && aus == 0 && pend == 1 && (corte = inicio_imagen(ini, fin)) > ini) {
                hasta = corte; marcas = 0x10 | 0x80; pend = 2;     /* CODECCONFIG */
            } else {
                if (pend == 2) des = inicio_imagen(ini, fin);
                pend = 0;
            }
            BARRERA();
            b = g_inq[g_int];
            g_int = (g_int + 1) % NQ;
            if (hasta - des > b->nAllocLen) { LOG("trozo de %u bytes no cabe (%u)\n", hasta - des, b->nAllocLen); mal = 1; break; }
            memcpy(b->pBuffer, g_file + des, hasta - des);
            b->nOffset = 0; b->nFilledLen = hasta - des;
            b->nTimeStamp = (long long)aus * 33333LL;
            if (pend != 2) {
                if (aus == 0) marcas |= 0x2;                /* STARTTIME */
                aus++;
                if (sig_inicio(pos) < 0) { marcas |= 0x1; acabado = 1; }   /* EOS en la ultima */
            }
            b->nFlags = marcas;
            b->nInputPortIndex = pin;
            r = ((buf_t)C->fn[F_EMPTY])(H, b);
            if (r) { LOG("EmptyThisBuffer (AU %u) -> 0x%x\n", aus, r); mal = 1; break; }
        }
        while (vistos < g_ev_n && !mal) {
            BARRERA();
            if (g_ev[vistos].ev == 1) { LOG("EVENTO DE ERROR del componente: 0x%x\n", g_ev[vistos].d1); mal = 1; }
            if (g_ev[vistos].ev == 3 && g_ev[vistos].d1 == pout &&
                (g_ev[vistos].d2 == 0 || g_ev[vistos].d2 == 0x02000001) && !rehace_salida(pout)) mal = 1;
            vistos++;
        }
        recoge(1);
        espera_ms(2);
    }
    t1 = ahora_ms() - g_t0;
    LOG("RESULTADO: %s: enviadas=%u imagenes, recibidas=%d, bytes=%u, en %ld ms (%.1f fps), primera a los %ld ms, fin=%s\n",
        g_rec ? "VIDEO OK" : "SIN IMAGENES", aus, g_rec, g_bytes, t1,
        t1 > 0 ? g_rec * 1000.0 / t1 : 0.0, g_t_primero, g_eos ? "normal (EOS)" : mal ? "error" : "tiempo agotado");
    if (g_rec) LOG("VELOCIDAD: %.1f fps\n", t1 > 0 ? g_rec * 1000.0 / t1 : 0.0);
    if (g_foto && salida) {
        u32 s = 0, k, mn = 255, mx = 0;
        f = fopen(salida, "w");
        if (f) { fwrite(g_foto, 1, g_foto_len, f); fclose(f); }
        for (k = 0; k < g_foto_len; k++) { s += g_foto[k]; if (g_foto[k] < mn) mn = g_foto[k]; if (g_foto[k] > mx) mx = g_foto[k]; }
        LOG("PRIMERA IMAGEN: %u bytes, media=%u min=%u max=%u, %s %s\n", g_foto_len, (u32)((double)s / g_foto_len), mn, mx,
            f ? "guardada en" : "NO se pudo guardar en", salida);
    }
fin:
    vuelca_eventos();
    /* cierre ordenado segun el estado real */
    ((state_t)C->fn[F_GETSTATE])(H, &st);
    if (st == 3) { ev = g_ev_n; if (!CMD(0, 2, NULL)) espera_cmd(ev, 0, 2, 3000); ((state_t)C->fn[F_GETSTATE])(H, &st); }
    if (st == 2) { ev = g_ev_n; if (CMD(0, 1, NULL)) ev = -1; } else ev = -1;
    for (i = 0; i < g_nin; i++) ((free_t)C->fn[F_FREE])(H, pin, g_inb[i]);
    for (i = 0; i < g_nout; i++) ((free_t)C->fn[F_FREE])(H, pout, g_outb[i]);
    if (ev >= 0) espera_cmd(ev, 0, 1, 3000);
    ((state_t)C->fn[F_GETSTATE])(H, &st);
    LOG("estado final: %s\n", nom_estado(st));
}

#ifndef OMX_SIN_MAIN
int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "/net/mmx/fs/sda0/mib1_prueba";
    const char *modo = argc > 3 ? argv[3] : "lista";
    char ruta[256];
    void *h;
    u32 r;

    snprintf(ruta, sizeof ruta, "%s/omx_prueba.txt", dir);
    g_out = fopen(ruta, "w");
    LOG("omx_prueba (mib1-carplay): modo %s\n", modo);
    h = dlopen("libnvomx.so", RTLD_NOW);
    if (!h) { const char *e = dlerror(); LOG("ERROR: no carga libnvomx.so (%s)\n", e ? e : "?"); goto fin; }
    if (!cargar(h)) { LOG("ERROR: faltan funciones OMX_*\n"); goto fin; }
    r = p_init();
    LOG("OMX_Init -> 0x%x\n", r);
    if (r) goto fin;

    if (!strcmp(modo, "lista")) lista();
    else if (!strcmp(modo, "sonda")) {
        if (abrir("OMX.Nvidia.h264.decode")) { sonda(); p_freehandle(H); }
    } else if (!strcmp(modo, "decodifica")) {
        const char *fich = argc > 4 ? argv[4] : "/net/mmx/fs/sda0/mib1/media/prueba_base_800x480.h264";
        const char *sal = argc > 5 ? argv[5] : NULL;
        int csd = argc > 6 && argv[6][0] == 'c';
        if (abrir(argc > 7 ? argv[7] : "OMX.Nvidia.h264.decode")) {
            decodifica(fich, sal, csd, 20);
            r = p_freehandle(H);
            LOG("OMX_FreeHandle -> 0x%x\n", r);
        }
    } else LOG("modo desconocido\n");
    p_deinit();
fin:
    LOG("FIN omx_prueba\n");
    if (g_out) fclose(g_out);
    return 0;
}
#endif
