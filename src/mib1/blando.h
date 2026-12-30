/* SPDX-License-Identifier: GPL-3.0-or-later
 * Descodificar H.264 con el procesador (FFmpeg) en vez de con el chip. El chip de la MMI estropea los bloques con
 * QP < 12, y el iPhone manda casi todo asi (94 % en la ronda 20). Se incluye en un solo .c, despues de chip.h y mando.h.
 *
 * Un hilo propio saca de la cola de chip.h y deja las imagenes en un puesto; el hilo principal pinta la mas nueva.
 * Todo lo de FFmpeg lo toca solo ese hilo. Cada puesto pasa por: LIBRE -> LISTA -> VISTA -> SUELTA -> LIBRE. */
#ifndef BLANDO_H
#define BLANDO_H
#include "libavcodec/avcodec.h"
#include "libavutil/cpu.h"
#include "libavutil/log.h"

enum { LIBRE, LISTA, VISTA, SUELTA };
#define NPUESTO 4
typedef struct { AVFrame *q; volatile int estado; u32 turno, marca; int formato; const u8 *yuv; u32 len; } puesto_t;
static puesto_t g_pu[NPUESTO];
static volatile int g_bl_dentro, g_bl_vacia, g_bl_mal;      /* descodificando; pedir que lo tire todo; ha fallado */
static u32 g_bl_ms, g_bl_max, g_bl_errores;
static puesto_t *g_pu_vista;

/* imagenes que ya han salido de la cola y aun no se han pintado */
static int bl_pendientes(void) { int i, n = g_bl_dentro; for (i = 0; i < NPUESTO; i++) n += g_pu[i].estado == LISTA; return n; }

/* las tres partes de la imagen seguidas y sin relleno, como las quiere la GPU */
static void bl_devuelve(void *nada, uint8_t *d) { (void)nada; av_free(d); }
static int bl_memoria(AVCodecContext *x, AVFrame *f, int flags)
{
    const int a = (f->width + 15) & ~15, l = (f->height + 15) & ~15, n = a * l * 3 / 2;
    u8 *d;
    (void)flags;
    if (x->pix_fmt != AV_PIX_FMT_YUV420P && x->pix_fmt != AV_PIX_FMT_YUVJ420P) return AVERROR(EINVAL);
    d = av_malloc((size_t)n + a * 8 + 64);                   /* algo de sobra: FFmpeg puede leer una linea de mas */
    if (!d) return AVERROR(ENOMEM);
    f->buf[0] = av_buffer_create(d, (size_t)n, bl_devuelve, NULL, 0);
    if (!f->buf[0]) { av_free(d); return AVERROR(ENOMEM); }
    f->data[0] = d; f->data[1] = d + a * l; f->data[2] = f->data[1] + a * l / 4;
    f->linesize[0] = a; f->linesize[1] = f->linesize[2] = a / 2;
    f->extended_data = f->data;
    return 0;
}
/* sin imagenes desde hace un rato: no hace falta mirar tan a menudo */
static int g_au_quieto(void) { static u32 rx, t; if (g_rx != rx) { rx = g_rx; t = ya(); } return ya() - t > 1000; }
static void bl_calla(void *a, int n, const char *f, va_list v) { (void)a; (void)n; (void)f; (void)v; }

static void bl_recoge(void) { int i; for (i = 0; i < NPUESTO; i++) if (g_pu[i].estado == SUELTA) { av_frame_unref(g_pu[i].q); BARRERA(); g_pu[i].estado = LIBRE; } }

static void *hilo_blando(void *nada)
{
    static u32 turno;
    AVCodecContext *x;
    AVPacket *p = NULL;
    AVFrame *q = NULL;
    int i, r;
    (void)nada;
    av_log_set_callback(bl_calla);
#ifdef __arm__
    av_force_cpu_flags(AV_CPU_FLAG_ARMV5TE | AV_CPU_FLAG_ARMV6 | AV_CPU_FLAG_ARMV6T2 | AV_CPU_FLAG_VFP | AV_CPU_FLAG_VFPV3);   /* en QNX no sabe averiguarlo; sin NEON */
#endif
    x = avcodec_alloc_context3(avcodec_find_decoder(AV_CODEC_ID_H264));
    if (x) { x->flags |= AV_CODEC_FLAG_LOW_DELAY; x->thread_count = 1; x->get_buffer2 = bl_memoria; }
    for (i = 0; i < NPUESTO; i++) if (!(g_pu[i].q = av_frame_alloc())) x = NULL;
    if (!x || avcodec_open2(x, NULL, NULL) || !(p = av_packet_alloc()) || !(q = av_frame_alloc())) { g_bl_mal = 1; return NULL; }
    while (!g_salir) {
        au_t *a;
        u32 t;
        bl_recoge();
        if (g_bl_vacia) {
            while (cola()) tira();
            for (i = 0; i < NPUESTO; i++) if (__sync_bool_compare_and_swap(&g_pu[i].estado, LISTA, SUELTA)) { }
            avcodec_flush_buffers(x);
            BARRERA();
            g_bl_vacia = 0;
        }
        for (i = 0; i < NPUESTO && g_pu[i].estado != LIBRE; i++) { }
        if (!cola() || i == NPUESTO) { espera_ms(g_auh == g_aut && g_au_quieto() ? 10 : 1); continue; }
        g_bl_dentro = 1;
        BARRERA();
        a = &g_au[g_aut];
        t = ya();
        av_packet_unref(p);
        p->data = a->p; p->size = (int)a->len;                /* FFmpeg se hace su copia */
        r = avcodec_send_packet(x, p);
        p->data = NULL; p->size = 0;
        if (!r) r = avcodec_receive_frame(x, q);
        if (!r && (q->flags & AV_FRAME_FLAG_CORRUPT || q->decode_error_flags)) g_bl_errores++;
        if (!r) {
            puesto_t *s = &g_pu[i];
            av_frame_move_ref(s->q, q);
            s->yuv = s->q->data[0];
            s->len = (u32)(s->q->linesize[0] * ((s->q->height + 15) & ~15)) * 3 / 2;
            s->marca = a->marca; s->formato = a->formato; s->turno = ++turno;
            g_dec++;
            t = ya() - t;
            g_bl_ms += t; if (t > g_bl_max) g_bl_max = t;
            BARRERA();
            s->estado = LISTA;
        } else if (r != AVERROR(EAGAIN)) { g_bl_errores++; if (g_bl_errores < 10) LOG("%7u ms  imagen que no se entiende (%d)\n", ya(), r); }
        free(a->p); a->p = NULL;
        BARRERA();
        g_aut = (g_aut + 1) % NAU;
        BARRERA();
        g_bl_dentro = 0;
    }
    return NULL;
}

/* la mas nueva de las listas, o NULL. La que se devuelve sigue valiendo hasta la siguiente */
static puesto_t *bl_ultima(void)
{
    puesto_t *s = NULL, *e;
    int i;
    for (i = 0; i < NPUESTO; i++) {
        e = &g_pu[i];
        if (e->estado != LISTA) continue;
        BARRERA();
        if (!s) s = e;
        else if ((int)(e->turno - s->turno) > 0) { g_saltadas++; s->estado = SUELTA; s = e; }
        else { g_saltadas++; e->estado = SUELTA; }
    }
    if (!s || !__sync_bool_compare_and_swap(&s->estado, LISTA, VISTA)) return NULL;
    if (g_pu_vista) { BARRERA(); g_pu_vista->estado = SUELTA; }
    return g_pu_vista = s;
}
#endif
