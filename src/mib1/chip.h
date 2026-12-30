/* SPDX-License-Identifier: GPL-3.0-or-later
 * Piezas comunes de los programas que ensenan video en directo (carplay y espejo): cola de imagenes,
 * chip H.264 y ventana. Se incluye en un solo .c, despues de ver_video.c. El programa tiene que tener
 * pinta_ya(), que recibe cada imagen decodificada. */
#ifndef CHIP_H
#define CHIP_H
static const char *g_capa = "16";
static long g_ini;

/* tiempo desde el arranque, en ms (la resta aguanta la vuelta del contador de 32 bits) */
static u32 ya(void) { return (u32)ahora_ms() - (u32)g_ini; }

/* ---- cola de imagenes comprimidas: hilo del USB -> hilo principal ---- */
#define NAU 64
typedef struct { u8 *p; u32 len, marca, hecho; int idr, formato; } au_t;      /* formato: solo espejo */
static au_t g_au[NAU];
static volatile int g_auh, g_aut, g_falta_idr = 1, g_pide_idr;
static volatile u32 g_rx, g_tiradas, g_sonido, g_bytes_rx;

static int cola(void) { return (g_auh - g_aut + NAU) % NAU; }
static void tira(void) { free(g_au[g_aut].p); g_au[g_aut].p = NULL; BARRERA(); g_aut = (g_aut + 1) % NAU; g_tiradas++; }

static void pinta_ya(const u8 *yuv, u32 len, u32 marca);

/* ---- chip H.264 en directo ---- */
static u32 g_pin, g_pout;
static u32 g_marcas[256]; static int g_mi, g_mo;               /* marca de cada imagen metida, en orden */
static u32 g_dec, g_saltadas, g_lat_n, g_lat_s, g_lat_max, g_lat_min = 0xffffffffu;
static u32 g_t_foto1, g_t_foto, g_peor_hueco;
static int g_vistos;
static int g_guarda; static bh_t *g_ult;                       /* 1: quedarse la ultima imagen por si hay que repintarla */
static portdef_t g_salida;                                     /* como entrega el chip las imagenes */

/* abre el chip para imagenes de an x al (tamano codificado) */
static int dec_abre(u32 an, u32 al)
{
    static int iniciado;
    portparam_t pp;
    portdef_t d;
    int i, ev;
    HITO("abrir decodificador");
    if (!iniciado) {
        void *h = dlopen("libnvomx.so", RTLD_NOW);
        if (!h || !cargar(h) || p_init()) { LOG("ERROR: libnvomx.so\n"); return 0; }
        iniciado = 1;
    }
    g_ev_n = 0; g_inh = g_int = g_outh = g_outt = 0; g_nin = g_nout = g_fuera = g_eos = 0; g_mi = g_mo = 0; g_vistos = 0;
    if (!abrir("OMX.Nvidia.h264.decode")) return 0;
    memset(&pp, 0, sizeof pp);
    pp.nSize = sizeof pp; pp.nVersion = OMXVER;
    if (GETPAR(0x01000004, &pp)) return 0;
    g_pin = pp.nStartPortNumber; g_pout = g_pin + 1;
    if (!lee_puerto(g_pin, &d)) { d.nFrameWidth = an; d.nFrameHeight = al; d.eCompressionFormat = 7; SETPAR(0x02000001, &d); }
    if (!lee_puerto(g_pout, &d)) { d.nFrameWidth = an; d.nFrameHeight = al; SETPAR(0x02000001, &d); }
    ev = g_ev_n;
    if (CMD(0, 2, NULL) || !reserva(g_pin, g_inb, &g_nin, "entrada") || !reserva(g_pout, g_outb, &g_nout, "salida") || !espera_cmd(ev, 0, 2, 8000)) return 0;
    ev = g_ev_n;
    if (CMD(0, 3, NULL) || !espera_cmd(ev, 0, 3, 8000)) return 0;
    g_vistos = g_ev_n;
    if (!lee_puerto(g_pout, &g_salida)) LOG("salida del chip: %ux%u, linea %d, alto %u, color %u\n", g_salida.nFrameWidth, g_salida.nFrameHeight, g_salida.nStride, g_salida.nSliceHeight, g_salida.eColorFormat);
    for (i = 0; i < g_nout; i++) if (!pide_salida(g_outb[i])) return 0;
    for (i = 0; i < g_nin; i++) { g_inq[g_inh] = g_inb[i]; g_inh = (g_inh + 1) % NQ; }
    return 1;
}

static void dec_cierra(void)
{
    u32 st = 0;
    int i, ev = -1;
    HITO("cerrar decodificador");
    g_ult = NULL;
    if (!H) return;
    ((state_t)C->fn[F_GETSTATE])(H, &st);
    if (st == 3) { ev = g_ev_n; if (!CMD(0, 2, NULL)) espera_cmd(ev, 0, 2, 3000); ((state_t)C->fn[F_GETSTATE])(H, &st); }
    if (st == 2) { ev = g_ev_n; if (CMD(0, 1, NULL)) ev = -1; } else ev = -1;
    for (i = 0; i < g_nin; i++) ((free_t)C->fn[F_FREE])(H, g_pin, g_inb[i]);
    for (i = 0; i < g_nout; i++) ((free_t)C->fn[F_FREE])(H, g_pout, g_outb[i]);
    if (ev >= 0) espera_cmd(ev, 0, 1, 3000);
    p_freehandle(H);
    H = NULL;
}

/* atiende los avisos del chip; -1 si hay que dejarlo */
static int dec_eventos(void)
{
    while (g_vistos < g_ev_n) {
        BARRERA();
        if (g_ev[g_vistos].ev == 1) { LOG("ERROR del chip: 0x%x\n", g_ev[g_vistos].d1); return -1; }
        if (g_ev[g_vistos].ev == 3 && g_ev[g_vistos].d1 == g_pout && (g_ev[g_vistos].d2 == 0 || g_ev[g_vistos].d2 == 0x02000001)) {
            int antes = g_rec;
            g_ult = NULL;
            if (!rehace_salida(g_pout)) return -1;
            g_mo = (g_mo + g_rec - antes) % 256;                    /* las que se han perdido al rehacerla */
        }
        if (g_ev[g_vistos].ev == 3) lee_puerto(g_pout, &g_salida);
        g_vistos++;
    }
    return 0;
}

/* mete en el chip las imagenes que quepan; -1 si hay que dejarlo. Las que no caben en un buffer van en
 * varios. Se para al llegar a una de otro formato (formato = -1: no mirarlo) */
static int dec_mete(int formato)
{
    while (g_aut != g_auh && g_int != g_inh && (formato < 0 || g_au[g_aut].formato == formato)) {
        au_t *a;
        bh_t *b;
        u32 k;
        BARRERA();
        a = &g_au[g_aut]; b = g_inq[g_int];
        g_int = (g_int + 1) % NQ;
        k = a->len - a->hecho;
        if (k > b->nAllocLen) k = b->nAllocLen;
        memcpy(b->pBuffer, a->p + a->hecho, k);
        a->hecho += k;
        b->nOffset = 0; b->nFilledLen = k; b->nInputPortIndex = g_pin;
        b->nTimeStamp = (long long)ya() * 1000LL; b->nFlags = 0;
        if (a->hecho == a->len) {
            b->nFlags = 0x10;                                       /* fin de imagen */
            g_marcas[g_mi] = a->marca; g_mi = (g_mi + 1) % 256;
            free(a->p); a->p = NULL; BARRERA(); g_aut = (g_aut + 1) % NAU;
        }
        if (((buf_t)C->fn[F_EMPTY])(H, b)) { LOG("ERROR: EmptyThisBuffer\n"); return -1; }
    }
    return dec_eventos();
}

/* saca lo que haya decodificado y pinta solo lo ultimo; devuelve cuantas ha sacado */
static int dec_saca(void)
{
    static u32 marca;
    bh_t *ult = NULL, *b;
    int n = 0;
    while (g_outt != g_outh) {
        BARRERA();
        b = g_outq[g_outt]; g_outt = (g_outt + 1) % NQ; g_fuera--;
        if (!b->nFilledLen) { pide_salida(b); continue; }
        if (g_mo != g_mi) { marca = g_marcas[g_mo]; g_mo = (g_mo + 1) % 256; }
        n++; g_dec++;
        if (ult) { g_saltadas++; pide_salida(ult); }
        ult = b;
    }
    if (!ult) return 0;
    pinta_ya(ult->pBuffer + ult->nOffset, ult->nFilledLen, marca);
    if (g_guarda) { bh_t *t = g_ult; g_ult = ult; ult = t; }
    if (ult) pide_salida(ult);
    return n;
}

/* ---- ventana ---- */
static void *g_cfg, *g_ctx;
static int ventana_abre(void)
{
    static const int acfg[] = { 0x3033, 4, 0x3040, 4, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3038 };
    static const int actx[] = { 0x3098, 2, 0x3038 };
    static const int tam[2] = { AN, AL };
    static int iniciado;
    void *win, *nat = NULL;
    int a, b, n = 0;
    HITO("abrir ventana");
    if (!iniciado) {
        if (!enlaza() || G.kini()) return 0;
        g_dpy = G.egd(NULL);
        if (!g_dpy || !G.ein(g_dpy, &a, &b) || !G.ech(g_dpy, acfg, &g_cfg, 1, &n) || !n) { LOG("ERROR EGL 0x%x\n", G.eerr()); return 0; }
        iniciado = 1;
    }
    win = G.kwin(g_dpy, g_cfg, NULL);
    if (!win) return 0;
    g_win = win;
    if (G.kiv(win, KD_TAMANO, tam) || G.kcv(win, KD_TITULO, g_capa) || G.kreal(win, &nat)) return 0;
    g_sup = G.ews(g_dpy, g_cfg, nat, NULL);
    g_ctx = g_sup ? G.ecc(g_dpy, g_cfg, NULL, actx) : NULL;
    if (!g_ctx || !G.emc(g_dpy, g_sup, g_sup, g_ctx)) { LOG("ERROR EGL 0x%x\n", G.eerr()); return 0; }
    G.Viewport(0, 0, AN, AL);
    return prepara_video();
}
static void ventana_cierra(void)
{
    void *w = g_win;
    HITO("cerrar ventana");
    g_win = NULL;
    if (!g_dpy) return;
    G.emc(g_dpy, NULL, NULL, NULL);
    if (g_ctx) G.edc(g_dpy, g_ctx);
    if (g_sup) G.eds(g_dpy, g_sup);
    g_ctx = g_sup = NULL;
    if (w) { int r = G.kdest(w); LOG("ventana cerrada -> %d\n", r); G.kpump(); }
}

static int entero(const char *p) { int n = 0; while (*p >= '0' && *p <= '9') n = n * 10 + (*p++ - '0'); return n; }

#endif
