/* SPDX-License-Identifier: GPL-3.0-or-later
 * Ver adaptador_sim.h */
#include "mini_libc.h"
#include "adaptador_sim.h"

#define FOTO_MS   33
#define MAX_FICH  (8u * 1024u * 1024u)

struct sim_adaptador {
    uint8_t *f; uint32_t len, estados, fotos;
    ckl_reader rx;
    uint8_t *sal; uint32_t cap, ini, fin, tope;   /* mensaje a medio entregar; tope: fin del trozo actual */
    int abierto, paso, estado;                    /* estado 0..7 menu, 8..15 dentro de un boton */
    uint32_t foto, n_orden, marca, ancho, alto;
    long t_abierto, t_foto;
};

static long ms(void) { struct timespec t; clock_gettime(0, &t); return (long)((unsigned long)t.tv_sec * 1000ul + (unsigned long)t.tv_nsec / 1000000ul); }
static uint32_t l32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void e32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

static void orden(sim_adaptador *s, uint32_t o)
{
    int antes = s->estado;
    if (o == CKL_CMD_FRAME) { s->foto = 0; return; }           /* piden una imagen completa */
    if (o < 100 || o > 200) return;
    s->n_orden++;
    if (s->estado < 8) {
        if (o == CKL_CMD_LEFT)  s->estado = (s->estado + 7) % 8;
        if (o == CKL_CMD_RIGHT) s->estado = (s->estado + 1) % 8;
        if (o == CKL_CMD_SELECT_DOWN) s->estado += 8;
    } else if (o == CKL_CMD_BACK || o == CKL_CMD_HOME || o == CKL_CMD_SELECT_DOWN) s->estado -= 8;
    if (s->estado != antes) { s->foto = 0; s->marca = s->n_orden; }
}

static void del_coche(void *u, const ckl_hdr *h, const uint8_t *p)
{
    sim_adaptador *s = (sim_adaptador *)u;
    if (h->type == CKL_MSG_OPEN && h->len >= 28) { s->ancho = l32(p); s->alto = l32(p + 4); s->abierto = 1; s->paso = 0; s->t_abierto = ms(); }
    if (h->type == CKL_MSG_COMMAND && h->len >= 4) orden(s, l32(p));
}

static int escribe(void *c, const uint8_t *d, size_t n, int t)
{
    sim_adaptador *s = (sim_adaptador *)c;
    (void)t;
    return ckl_reader_feed(&s->rx, d, n, del_coche, s) < 0 || s->rx.errors ? -1 : 0;
}

static uint8_t *mensaje(sim_adaptador *s, uint32_t tipo, uint32_t len)
{
    ckl_hdr_encode(s->sal, tipo, len);
    s->ini = 0; s->fin = CKL_HDR_LEN + len; s->tope = CKL_HDR_LEN;      /* como el real: cabecera y datos por separado */
    return s->sal + CKL_HDR_LEN;
}

/* prepara el siguiente mensaje si ya toca */
static void siguiente(sim_adaptador *s)
{
    long t = ms();
    uint8_t *p;
    if (!s->abierto) return;
    if (s->paso == 0 && t - s->t_abierto >= 200) { p = mensaje(s, CKL_MSG_PLUGGED, 8); e32(p, CKL_PHONE_CARPLAY); e32(p + 4, 1); s->paso = 1; return; }
    if (s->paso == 1) { p = mensaje(s, CKL_MSG_PHASE, 4); e32(p, 8); s->paso = 2; s->t_foto = t + 100; return; }
    if (s->paso == 2 && t - s->t_foto >= 0) {
        const uint8_t *e = s->f + 16 + 8 * ((uint32_t)s->estado * s->fotos + s->foto);
        uint32_t len = l32(e + 4);
        p = mensaje(s, CKL_MSG_VIDEO, 20 + len);
        e32(p, s->ancho); e32(p + 4, s->alto); e32(p + 8, 0); e32(p + 12, len); e32(p + 16, s->marca);
        memcpy(p + 20, s->f + l32(e), len);
        if (++s->foto >= s->fotos) s->foto = 0;
        s->t_foto += FOTO_MS;
        if (t - s->t_foto > 200) s->t_foto = t;                /* si el coche se atasca, no acumular */
    }
}

static int lee(void *c, uint8_t *d, size_t n, int timeout)
{
    sim_adaptador *s = (sim_adaptador *)c;
    long t0 = ms();
    for (;;) {
        if (s->ini == s->fin) siguiente(s);
        if (s->ini < s->fin) {
            uint32_t k = s->tope - s->ini;
            if (k > n) k = (uint32_t)n;
            memcpy(d, s->sal + s->ini, k);
            s->ini += k;
            if (s->ini == s->tope) s->tope = s->fin;
            return (int)k;
        }
        if (ms() - t0 >= timeout) return 0;
        usleep(1000);
    }
}

sim_adaptador *sim_abre(const char *fich, const char **error)
{
    sim_adaptador *s = (sim_adaptador *)malloc(sizeof *s);
    uint32_t i, max = 0, n;
    FILE *f;
    if (!s) { *error = "sin memoria"; return NULL; }
    memset(s, 0, sizeof *s);
    f = fopen(fich, "r");
    if (!f) { *error = "no puedo abrir el fichero de pantallas"; free(s); return NULL; }
    s->f = (uint8_t *)malloc(MAX_FICH);
    if (s->f) s->len = (uint32_t)fread(s->f, 1, MAX_FICH, f);
    fclose(f);
    *error = "fichero de pantallas estropeado";
    if (s->len < 16 || memcmp(s->f, "MSIM", 4) || l32(s->f + 4) != 1 || l32(s->f + 8) != 16) goto mal;
    s->estados = 16; s->fotos = l32(s->f + 12);
    n = s->estados * s->fotos;
    if (!s->fotos || s->fotos > 1000 || 16 + 8 * n > s->len) goto mal;
    for (i = 0; i < n; i++) {
        uint32_t p = l32(s->f + 16 + 8 * i), l = l32(s->f + 20 + 8 * i);
        if (p > s->len || l > s->len - p) goto mal;
        if (l > max) max = l;
    }
    s->cap = CKL_HDR_LEN + 20 + max;
    s->sal = (uint8_t *)malloc(s->cap);
    if (!s->sal || ckl_reader_init(&s->rx, 4096)) { *error = "sin memoria"; goto mal; }
    *error = NULL;
    return s;
mal:
    free(s->sal); free(s->f); free(s);
    return NULL;
}

void sim_transporte(sim_adaptador *s, ckl_transport *t) { t->ctx = s; t->write = escribe; t->read = lee; }
void sim_cierra(sim_adaptador *s) { if (s) { ckl_reader_free(&s->rx); free(s->sal); free(s->f); free(s); } }
