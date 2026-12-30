/* SPDX-License-Identifier: GPL-3.0-or-later
 * libnvomx.so de mentira (PC): imita la maquina de estados de OpenMAX IL 1.1 con hilos.
 * Compilado con -DCON_AVCODEC (y -lavcodec -lavutil) decodifica de verdad; si no, da imagenes lisas.
 * SIM_RETRASO: imagenes que retiene antes de soltar la primera (3 si no se dice).
 * SIM_OMX: "" normal | cambio (PortSettingsChanged) | mudo (nunca da imagenes) | error | solo_csd */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
typedef unsigned int u32; typedef unsigned char u8; typedef int s32;
typedef struct { u32 nSize, nVersion; u8 *pBuffer; u32 nAllocLen, nFilledLen, nOffset;
    void *a, *b, *c, *d, *e; void *f; u32 tick; long long ts; u32 nFlags, o, i; } bh_t;
typedef struct { u32 nSize, nVersion; void *priv, *app; void *fn[18]; } comp_t;
typedef struct { u32 (*ev)(void *, void *, u32, u32, u32, void *); u32 (*empty)(void *, void *, bh_t *); u32 (*fill)(void *, void *, bh_t *); } cb_t;
typedef struct { u32 nSize, nVersion, port, dir, act, min, size, en, pob, dom; char *mime; void *nr; u32 w, h; s32 st;
    u32 sl, br, fps, fe, cod, col; void *nw; u32 c, al; } pd_t;
static comp_t C; static cb_t cb; static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static pd_t P[2]; static int estado = 1, destino, n[2], cerrando, abriendo, cambiado, csd;
static bh_t *qi[8192], *qo[8192]; static int ih, it, oh, ot, eos_in, fotos; static const char *modo;
static volatile int vivo; static int retraso = 3;
#ifdef CON_AVCODEC
#include <libavcodec/avcodec.h>
static AVCodecContext *av; static AVPacket *pk; static AVFrame *fr;
static u8 *yuv[64]; static int yh, yt;                 /* imagenes decodificadas, por orden */
/* SIM_COLOCA: como entrega la imagen: "" lo visible | cod (con relleno a 16) | 32 (linea a multiplo de 32) */
static void coloca(u32 w, u32 h, u32 *st, u32 *sl)
{
    const char *c = getenv("SIM_COLOCA") ? getenv("SIM_COLOCA") : "";
    *st = w; *sl = h;
    if (!strcmp(c, "cod")) { *st = (w + 15) & ~15u; *sl = (h + 15) & ~15u; }
    if (!strcmp(c, "32")) { *st = (w + 31) & ~31u; *sl = (h + 15) & ~15u; }
}
static void decodifica(bh_t *b)
{
    int y;
    if (!av) { av = avcodec_alloc_context3(avcodec_find_decoder(AV_CODEC_ID_H264)); av->flags |= AV_CODEC_FLAG_LOW_DELAY; av->thread_count = 1; avcodec_open2(av, NULL, NULL); pk = av_packet_alloc(); fr = av_frame_alloc(); }
    pk->data = b->pBuffer + b->nOffset; pk->size = b->nFilledLen;
    if (avcodec_send_packet(av, pk)) fprintf(stderr, "SIM: el decodificador rechaza la imagen\n");
    while (!avcodec_receive_frame(av, fr)) {
        u32 st, sl, n; u8 *d; const int W = fr->width, H_ = fr->height;
        coloca(W, H_, &st, &sl); n = st * sl * 3 / 2; d = calloc(1, n + 4); memcpy(d, &n, 4); d += 4;
        if (fr->decode_error_flags) fprintf(stderr, "SIM: imagen con errores\n");
        for (y = 0; y < H_; y++) memcpy(d + y * st, fr->data[0] + y * fr->linesize[0], W);
        for (y = 0; y < H_ / 2; y++) { memcpy(d + st * sl + y * (st / 2), fr->data[1] + y * fr->linesize[1], W / 2); memcpy(d + st * sl * 5 / 4 + y * (st / 2), fr->data[2] + y * fr->linesize[2], W / 2); }
        yuv[yh++ % 64] = d;
    }
}
static u32 saca(u8 *p) { u8 *d; u32 n; if (yt == yh) return 0; d = yuv[yt++ % 64] - 4; memcpy(&n, d, 4); if (n > P[1].size) { fprintf(stderr, "SIM: la imagen (%u) no cabe en el buffer (%u)\n", n, P[1].size); abort(); } memcpy(p, d + 4, n); free(d); return n; }
#else
static void decodifica(bh_t *b) { (void)b; }
static u32 saca(u8 *p) { (void)p; return 0; }
#endif
#define EV(e,a,b) cb.ev(&C, NULL, e, a, b, NULL)
static void *hilo(void *x)
{
    (void)x;
    while (vivo) {
        int hecho = 0; usleep(300);
        pthread_mutex_lock(&m);
        if (destino == 2 && estado == 1 && n[0] == (int)P[0].act && n[1] == (int)P[1].act) { estado = 2; destino = 0; pthread_mutex_unlock(&m); EV(0, 0, 2); continue; }
        if (destino == 3 && estado == 2) { estado = 3; destino = 0; pthread_mutex_unlock(&m); EV(0, 0, 3); continue; }
        if (destino == 2 && estado == 3) {
            while (it != ih) cb.empty(&C, NULL, qi[it++]);
            while (ot != oh) { qo[ot]->nFilledLen = 0; cb.fill(&C, NULL, qo[ot++]); }
            estado = 2; destino = 0; pthread_mutex_unlock(&m); EV(0, 0, 2); continue; }
        if (destino == 1 && !n[0] && !n[1]) { estado = 1; destino = 0; pthread_mutex_unlock(&m); EV(0, 0, 1); continue; }
        if (cerrando) {
            while (ot != oh) { qo[ot]->nFilledLen = 0; cb.fill(&C, NULL, qo[ot++]); }
            if (!n[1]) { cerrando = 0; P[1].en = 0; pthread_mutex_unlock(&m); EV(0, 2, 1); continue; } }
        if (abriendo && n[1] == (int)P[1].act) { abriendo = 0; P[1].en = 1; pthread_mutex_unlock(&m); EV(0, 3, 1); continue; }
        if (estado == 3 && it != ih) {
            bh_t *b = qi[it];
            if (!strcmp(modo, "error")) { it++; pthread_mutex_unlock(&m); EV(1, 0x80001011u, 0); continue; }
            if (!strcmp(modo, "cambio") && !cambiado) { cambiado = 1; P[1].act = 6; P[1].size = 600000; pthread_mutex_unlock(&m); EV(3, 1, 0); continue; }
            if (b->nFlags & 0x80) { csd = 1; it++; pthread_mutex_unlock(&m); cb.empty(&C, NULL, b); continue; }
            if (P[1].en && !cerrando && !abriendo && (fotos >= retraso + 1 ? ot != oh : 1)) {
                it++; fotos++; decodifica(b); if (b->nFlags & 1) eos_in = 1; hecho = 1;
                if (!strcmp(modo, "mudo") || (!strcmp(modo, "solo_csd") && !csd)) fotos--; }
            if (hecho) { pthread_mutex_unlock(&m); cb.empty(&C, NULL, b); pthread_mutex_lock(&m); }
        }
        if (estado == 3 && P[1].en && !cerrando && ot != oh && (fotos > retraso - 1 || (eos_in && fotos))) {
            bh_t *o = qo[ot++]; u32 na = P[1].w * P[1].h * 3 / 2, ns; fotos--; ns = saca(o->pBuffer); if (ns) na = ns; else { static FILE *y; if (!y && getenv("SIM_YUV")) y = fopen(getenv("SIM_YUV"), "rb"); if (!y || fread(o->pBuffer, 1, 576000, y) != 576000) { memset(o->pBuffer, 90, na); o->pBuffer[5] = 200; } } o->nFilledLen = na;
            if (eos_in && !fotos) { o->nFlags = 1; eos_in = 0; }
            pthread_mutex_unlock(&m); cb.fill(&C, NULL, o); continue; }
        if (estado == 3 && eos_in && !fotos && ot != oh) { bh_t *o = qo[ot++]; o->nFilledLen = 0; o->nFlags = 1; eos_in = 0; pthread_mutex_unlock(&m); cb.fill(&C, NULL, o); continue; }
        pthread_mutex_unlock(&m);
    }
    return NULL;
}
static u32 cmd(void *h, u32 c, u32 p, void *d)
{ (void)h; (void)d; pthread_mutex_lock(&m);
  if (c == 0) { if ((estado == 1 && p != 2) || (estado == 2 && p == 2)) { pthread_mutex_unlock(&m); return 0x80001017u; } destino = p; }
  else if (c == 2) { if (p != 1) { pthread_mutex_unlock(&m); return 0x8000101bu; } cerrando = 1; }
  else if (c == 3) { if (P[1].en) { pthread_mutex_unlock(&m); return 0x80001018u; } abriendo = 1; }
  else if (c == 1) { pthread_mutex_unlock(&m); return p > 1 ? 0x8000101bu : 0; }
  pthread_mutex_unlock(&m); return 0; }
static u32 getp(void *h, u32 i, void *p)
{ u32 *w = p; (void)h;
  if (i == 0x01000004) { w[2] = 2; w[3] = 0; return 0; }
  if (i == 0x02000001) { pd_t *d = p; if (d->port > 1) return 0x8000101bu; *d = P[d->port]; return 0; }
  if (i == 0x06000001) { if (w[3]) return 0x8000100eu; w[4] = 7; return 0; }
  return 0x8000101au; }
static u32 setp(void *h, u32 i, void *p) { pd_t *d = p; (void)h; if (i != 0x02000001) return 0x8000101au;
  P[d->port].w = d->w; P[d->port].h = d->h; if (d->port == 1) P[1].size = d->w * d->h * 3 / 2; return 0; }
static u32 ext(void *h, const char *s, u32 *i) { (void)h; (void)s; *i = 0x7f000001; return 0; }
static u32 gst(void *h, u32 *s) { (void)h; *s = estado; return 0; }
static u32 alloc(void *h, bh_t **b, u32 p, void *a, u32 t)
{ (void)h; (void)a; if (!destino && !(p == 1 && abriendo)) return 0x80001017u; *b = calloc(1, sizeof(bh_t)); (*b)->nSize = sizeof(bh_t); (*b)->pBuffer = malloc(t); (*b)->nAllocLen = t; pthread_mutex_lock(&m); n[p]++; pthread_mutex_unlock(&m); return 0; }
static u32 lib(void *h, u32 p, bh_t *b) { (void)h; pthread_mutex_lock(&m); n[p]--; free(b->pBuffer); free(b); pthread_mutex_unlock(&m); return 0; }
static u32 vacia(void *h, bh_t *b) { (void)h; if (estado != 3) return 0x80001018u; pthread_mutex_lock(&m); qi[ih++] = b; if (ih > 8000) { memmove(qi, qi + it, (ih - it) * sizeof *qi); ih -= it; it = 0; } pthread_mutex_unlock(&m); return 0; }
static u32 llena(void *h, bh_t *b) { (void)h; if (estado != 3) return 0x80001018u; pthread_mutex_lock(&m); qo[oh++ ] = b; if (oh > 8000) { memmove(qo, qo + ot, (oh - ot) * sizeof *qo); oh -= ot; ot = 0; } pthread_mutex_unlock(&m); return 0; }
static pthread_t th;
u32 OMX_Init(void) { modo = getenv("SIM_OMX") ? getenv("SIM_OMX") : ""; if (getenv("SIM_RETRASO")) retraso = atoi(getenv("SIM_RETRASO")); return 0; }
u32 OMX_Deinit(void) { return 0; }
u32 OMX_ComponentNameEnum(char *s, u32 l, u32 i) { if (i) return 0x8000100eu; snprintf(s, l, "OMX.falso.h264"); return 0; }
u32 OMX_GetRolesOfComponent(const char *c, u32 *k, u8 **r) { (void)c; (void)r; *k = 0; return 0; }
u32 OMX_GetHandle(void **h, const char *c, void *a, cb_t *k)
{ (void)c; (void)a; cb = *k; C.nSize = 88; C.nVersion = 0x10101;
  P[0] = (pd_t){ 0, 0, 0, 0, 10, 10, 307200, 1, 0, 1, "video/H264", 0, 176, 144, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0 };
  P[1] = (pd_t){ 0, 0, 1, 1, 4, 4, 38016, 1, 0, 1, "x", 0, 176, 144, 0, 0, 0, 0, 0, 0, 19, 0, 0, 0 };
  C.fn[1] = cmd; C.fn[2] = getp; C.fn[3] = setp; C.fn[4] = getp; C.fn[6] = ext; C.fn[7] = gst; C.fn[10] = alloc; C.fn[11] = lib; C.fn[12] = vacia; C.fn[13] = llena;
  estado = 1; destino = n[0] = n[1] = cerrando = abriendo = cambiado = csd = ih = it = oh = ot = eos_in = fotos = 0;   /* se puede volver a abrir */
#ifdef CON_AVCODEC
  if (av) avcodec_flush_buffers(av);
  while (yt != yh) free(yuv[yt++ % 64] - 4);
#endif
  vivo = 1; pthread_create(&th, NULL, hilo, NULL); *h = &C; return 0; }
u32 OMX_FreeHandle(void *h) { (void)h; vivo = 0; pthread_join(th, NULL); return 0; }
