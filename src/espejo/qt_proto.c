/* SPDX-License-Identifier: GPL-3.0-or-later -- ver qt_proto.h */
#include <stdlib.h>
#include <string.h>
#include "qt_proto.h"

#define CC(a, b, c, d) ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))
#define PING CC('p','i','n','g')
#define SYNC CC('s','y','n','c')
#define ASYN CC('a','s','y','n')
#define RPLY CC('r','p','l','y')
#define TRAMA_MAX (2u * 1024 * 1024)        /* una imagen de 1440x1440 no llega a 1 MB */
#define SIN_RELOJ 1u                                 /* "referencia vacia" */

static uint32_t r32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t r64(const uint8_t *p) { return (uint64_t)r32(p) | (uint64_t)r32(p + 4) << 32; }
static uint8_t *w32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); return p + 4; }
static uint8_t *w64(uint8_t *p, uint64_t v) { return w32(w32(p, (uint32_t)v), (uint32_t)(v >> 32)); }

static void nota(qt_sesion *s, const char *q, const uint8_t *t, unsigned n) { if (s->cb.nota) s->cb.nota(s->cb.u, q, t, n); }
static int mal(qt_sesion *s, const char *q) { s->error = q; s->estado = QT_MAL; return -1; }
static int manda(qt_sesion *s, const uint8_t *d, const uint8_t *fin)
{
    return s->cb.envia(s->cb.u, d, (unsigned)(fin - d)) ? mal(s, "no puedo escribir por el USB") : 0;
}

const char *qt_nombre_estado(qt_estado e)
{
    static const char *n[] = { "esperando el saludo del iPhone", "esperando su reloj", "negociando", "con video", "parando", "parado", "error" };
    return n[e];
}

/* ---- diccionarios: longitud + marca + contenido; la longitud se rellena al cerrar ---- */
static uint8_t *abre(uint8_t *p, uint32_t marca) { return w32(p + 4, marca); }
static uint8_t *cierra(uint8_t *ini, uint8_t *p) { w32(ini, (uint32_t)(p - ini)); return p; }
static uint8_t *clave(uint8_t *p, const char *k)
{
    uint8_t *i = p;
    size_t n = strlen(k);
    p = abre(p, CC('s','t','r','k'));
    memcpy(p, k, n);
    return cierra(i, p + n);
}
static uint8_t *par_bool(uint8_t *p, const char *k, int v)
{
    uint8_t *i = p, *j;
    j = p = clave(abre(p, CC('k','e','y','v')), k);
    p = abre(p, CC('b','u','l','v')); *p++ = v ? 1 : 0;
    cierra(j, p);
    return cierra(i, p);
}
static uint8_t *par_real(uint8_t *p, const char *k, unsigned v)
{
    uint8_t *i = p, *j;
    double d = (double)v;
    uint64_t b;
    memcpy(&b, &d, 8);
    j = p = clave(abre(p, CC('k','e','y','v')), k);
    p = abre(p, CC('n','m','b','v')); *p++ = 6; p = w64(p, b);
    cierra(j, p);
    return cierra(i, p);
}

static uint8_t *asyn(uint8_t *p, uint64_t reloj, uint32_t tipo) { return w32(w64(w32(p + 4, ASYN), reloj), tipo); }

static int manda_hpd1(qt_sesion *s)
{
    uint8_t t[256], *p = asyn(t, SIN_RELOJ, CC('h','p','d','1')), *d = p, *k, *v;
    p = abre(p, CC('d','i','c','t'));
    p = par_bool(p, "Valeria", s->demo);
    p = par_bool(p, "HEVCDecoderSupports444", 0);
    k = p;
    v = p = clave(abre(p, CC('k','e','y','v')), "DisplaySize");
    p = abre(p, CC('d','i','c','t'));
    p = par_real(p, "Width", s->pide_ancho);
    p = par_real(p, "Height", s->pide_alto);
    cierra(v, p); cierra(k, p); cierra(d, p); cierra(t, p);
    return manda(s, t, p);
}
static int manda_corta(qt_sesion *s, uint64_t reloj, uint32_t tipo)
{
    uint8_t t[20], *p = asyn(t, reloj, tipo);
    w32(t, 20);
    return manda(s, t, p);
}
/* respuesta con 'n' bytes de contenido despues de un cero de 4 */
static int responde(qt_sesion *s, uint64_t id, const uint8_t *c, unsigned n)
{
    uint8_t t[96], *p = w32(w64(w32(w32(t, 20 + n), RPLY), id), 0);
    memcpy(p, c, n);
    return manda(s, t, p + n);
}
static int responde64(qt_sesion *s, uint64_t id, uint64_t v) { uint8_t b[8]; w64(b, v); return responde(s, id, b, 8); }

/* ---- H.264 ---- */
typedef struct { const uint8_t *p; unsigned n, bit; int mal; } bits_t;
static unsigned b1(bits_t *b) { unsigned v; if (b->bit >= b->n * 8) { b->mal = 1; return 0; } v = b->p[b->bit >> 3] >> (7 - (b->bit & 7)) & 1; b->bit++; return v; }
static unsigned bn(bits_t *b, int n) { unsigned v = 0; while (n--) v = v << 1 | b1(b); return v; }
static unsigned ue(bits_t *b) { int c = 0; while (!b1(b) && !b->mal && c < 31) c++; return (1u << c) - 1 + bn(b, c); }
static int se(bits_t *b) { unsigned v = ue(b); return v & 1 ? (int)((v + 1) >> 1) : -(int)(v >> 1); }
static void lista_escala(bits_t *b, int n)
{
    int i, ult = 8, sig = 8;
    for (i = 0; i < n; i++) { if (sig) sig = (ult + se(b)) & 255; if (sig) ult = sig; }
}
static unsigned sin_relleno(uint8_t *d, unsigned cap, const uint8_t *s, unsigned n)
{
    unsigned i, k = 0;
    for (i = 0; i < n && k < cap; i++) { if (i >= 2 && s[i] == 3 && !s[i - 1] && !s[i - 2]) continue; d[k++] = s[i]; }
    return k;
}
typedef struct { unsigned vui, fin; } marcas_t;     /* bit donde esta "hay VUI", y bit del aviso de orden (o final) */
static void lee_hrd(bits_t *b)
{
    unsigned k = ue(b);
    bn(b, 8);
    if (k > 31) { b->mal = 1; return; }
    for (k++; k--;) { ue(b); ue(b); b1(b); }
    bn(b, 20);
}
static int lee_sps(bits_t *b, qt_formato *f, marcas_t *m)
{
    unsigned perfil, i, k, marcos, ux, uy, l, r, a, z, h;
    perfil = bn(b, 8); bn(b, 8); f->nivel = bn(b, 8); ue(b);
    f->perfil = perfil; f->croma = 1; f->rec_izq = f->rec_arr = 0;
    if (perfil == 100 || perfil == 110 || perfil == 122 || perfil == 244 || perfil == 44 || perfil == 83 || perfil == 86 || perfil == 118 || perfil == 128) {
        f->croma = ue(b);
        if (f->croma == 3) b1(b);
        ue(b); ue(b); b1(b);
        if (b1(b)) for (i = 0, k = f->croma == 3 ? 12 : 8; i < k; i++) if (b1(b)) lista_escala(b, i < 6 ? 16 : 64);
    }
    ue(b);                                              /* log2_max_frame_num */
    k = ue(b);
    if (k == 0) ue(b);
    else if (k == 1) { b1(b); se(b); se(b); k = ue(b); if (k > 255) return 0; while (k--) se(b); }
    f->refs = ue(b); b1(b);
    f->an_cod = (ue(b) + 1) * 16; f->al_cod = (ue(b) + 1) * 16;
    marcos = b1(b);
    f->entrelazado = !marcos;
    if (!marcos) { b1(b); f->al_cod *= 2; }
    b1(b);
    if (f->an_cod > 8192 || f->al_cod > 8192 || !f->an_cod || !f->al_cod || b->mal) return 0;
    f->an_vis = f->an_cod; f->al_vis = f->al_cod;
    if (b1(b)) {
        ux = f->croma == 1 || f->croma == 2 ? 2 : 1; uy = (f->croma == 1 ? 2 : 1) * (marcos ? 1 : 2);
        l = ue(b); r = ue(b); a = ue(b); z = ue(b);
        if (b->mal || l > 8192 || r > 8192 || a > 8192 || z > 8192) return 0;
        l *= ux; r *= ux; a *= uy; z *= uy;
        if (l + r >= f->an_cod || a + z >= f->al_cod) return 0;
        f->rec_izq = l; f->rec_arr = a; f->an_vis -= l + r; f->al_vis -= a + z;
    }
    f->rango_completo = 0; f->matriz = 2; f->espera_orden = 1;
    m->vui = m->fin = b->bit;
    if (b1(b)) {
        if (b1(b) && bn(b, 8) == 255) bn(b, 32);       /* forma del pixel */
        if (b1(b)) b1(b);
        if (b1(b)) { bn(b, 3); f->rango_completo = b1(b); if (b1(b)) { bn(b, 16); f->matriz = bn(b, 8); } }
        if (b1(b)) { ue(b); ue(b); }
        if (b1(b)) { bn(b, 32); bn(b, 32); b1(b); }
        h = b1(b); if (h) lee_hrd(b);
        k = b1(b); if (k) lee_hrd(b);
        if (h || k) b1(b);
        b1(b);
        m->fin = b->bit;
        if (b1(b)) { b1(b); ue(b); ue(b); ue(b); ue(b); if (!ue(b)) f->espera_orden = 0; ue(b); }
        if (b->mal) { b->mal = 0; f->rango_completo = 0; m->fin = 0; }     /* el tamano ya se sabe: con eso basta */
    }
    return !b->mal;
}
static int abre_sps(const uint8_t *nal, unsigned n, uint8_t *t, unsigned cap, bits_t *b)
{
    if (n < 5 || n > cap || (nal[0] & 31) != 7) return 0;
    memset(b, 0, sizeof *b);
    b->n = sin_relleno(t, cap, nal + 1, n - 1); b->p = t;
    return 1;
}
int qt_lee_sps(const uint8_t *nal, unsigned n, qt_formato *f)
{
    uint8_t t[256];
    bits_t b;
    marcas_t m;
    return abre_sps(nal, n, t, sizeof t, &b) && lee_sps(&b, f, &m);
}

typedef struct { uint8_t *p; unsigned bit, cap; } sal_t;
static void e1(sal_t *s, unsigned v) { if (s->bit >= s->cap * 8) return; if (!(s->bit & 7)) s->p[s->bit >> 3] = 0; if (v) s->p[s->bit >> 3] |= (uint8_t)(0x80 >> (s->bit & 7)); s->bit++; }
static void eue(sal_t *s, unsigned v) { int k = 0, i; v++; while (v >> (k + 1)) k++; for (i = 0; i < k; i++) e1(s, 0); for (i = k; i >= 0; i--) e1(s, v >> i & 1); }
unsigned qt_arregla_sps(const uint8_t *nal, unsigned n, uint8_t *d, unsigned cap)
{
    uint8_t t[256], u[300];
    qt_formato f;
    marcas_t m;
    bits_t b;
    sal_t s;
    unsigned i, k, mb, ceros, nivel;
    memset(&f, 0, sizeof f);
    if (!abre_sps(nal, n, t, sizeof t, &b) || !lee_sps(&b, &f, &m) || !m.fin || !f.espera_orden || f.entrelazado) return 0;
    b.bit = m.fin;
    if (m.fin != m.vui && b1(&b)) return 0;            /* ya decia algo del orden: no se toca */
    s.p = u; s.bit = 0; s.cap = sizeof u;
    for (b.bit = 0; b.bit < m.fin;) e1(&s, b1(&b));
    if (m.fin == m.vui) { e1(&s, 1); for (i = 0; i < 8; i++) e1(&s, 0); }     /* VUI vacio: ocho "no" */
    e1(&s, 1); e1(&s, 1);                              /* hay aviso; los vectores pueden salirse */
    eue(&s, 2); eue(&s, 1); eue(&s, 15); eue(&s, 15);  /* los limites que ya se suponen si no se dice nada */
    eue(&s, 0); eue(&s, f.refs ? f.refs : 1);          /* 0 imagenes desordenadas; las que hay que guardar */
    e1(&s, 1);
    while (s.bit & 7) e1(&s, 0);
    mb = (f.an_cod >> 4) * (f.al_cod >> 4);
    nivel = mb <= 1620 && f.refs <= 5 ? 31 : mb <= 3600 ? 32 : mb <= 8192 ? 41 : f.nivel;
    if (nivel < f.nivel) u[2] = (uint8_t)nivel;
    for (d[0] = nal[0], k = 1, ceros = 0, i = 0; i < s.bit >> 3; i++) {       /* volver a poner los 00 00 03 */
        if (k + 2 > cap) return 0;
        if (ceros == 2 && u[i] <= 3) { d[k++] = 3; ceros = 0; }
        d[k++] = u[i];
        ceros = u[i] ? 0 : ceros + 1;
    }
    return k;
}
static void lee_pps(const uint8_t *nal, unsigned n, qt_formato *f)
{
    uint8_t t[32];
    bits_t b;
    if (n < 2) return;
    memset(&b, 0, sizeof b);
    b.n = sin_relleno(t, sizeof t, nal + 1, n - 1); b.p = t;
    ue(&b); ue(&b); f->cabac = b1(&b);
}

/* ---- trozos: longitud (incluida) + marca + contenido ---- */
typedef struct { uint32_t marca; const uint8_t *p; unsigned n; } trozo_t;
static int trozo(const uint8_t **p, const uint8_t *fin, trozo_t *t)
{
    uint32_t l;
    if (fin - *p < 8) return 0;
    l = r32(*p);
    if (l < 8 || l > (uint32_t)(fin - *p)) return 0;
    t->marca = r32(*p + 4); t->p = *p + 8; t->n = l - 8;
    *p += l;
    return 1;
}

/* avcC: version, perfil, compat, nivel, 111111xx = bytes de longitud - 1, 111nnnnn = cuantos SPS... */
static int lee_avcc(qt_sesion *s, const uint8_t *p, unsigned n, qt_formato *f)
{
    unsigned k, i, l, o, o0, sal = 0, hay_sps = 0, hay_pps = 0;
    int fase;
    if (n < 7 || p[0] != 1) return 0;
    s->tam_nal = (p[4] & 3) + 1;
    k = p[5] & 31; o = 6;
    for (fase = 0; fase < 2; fase++) {
        for (i = 0; i < k; i++) {
            if (o + 2 > n) return 0;
            l = (unsigned)p[o] << 8 | p[o + 1]; o += 2;
            if (!l || o + l > n || sal + l + 4 > sizeof s->csd) return 0;
            s->csd[sal] = s->csd[sal + 1] = s->csd[sal + 2] = 0; s->csd[sal + 3] = 1;
            o0 = l;
            if (fase || s->sps_tal_cual || !(o0 = qt_arregla_sps(p + o, l, s->csd + sal + 4, (unsigned)sizeof s->csd - sal - 4))) memcpy(s->csd + sal + 4, p + o, o0 = l);
            if (!fase && !hay_sps) hay_sps = (unsigned)qt_lee_sps(p + o, l, f);
            if (fase && !hay_pps) { lee_pps(p + o, l, f); hay_pps = 1; }
            sal += o0 + 4; o += l;
        }
        if (!fase) { if (o >= n) return 0; k = p[o++] & 31; }
    }
    s->ncsd = sal;
    return hay_sps && hay_pps;
}

static void lee_formato(qt_sesion *s, const uint8_t *p, unsigned n)
{
    const uint8_t *fin = p + n;
    qt_formato f;
    trozo_t t;
    unsigned i;
    int video = 0;
    memset(&f, 0, sizeof f);
    while (trozo(&p, fin, &t)) {
        if (t.marca == CC('m','d','i','a') && t.n >= 4) video = r32(t.p) == CC('v','i','d','e');
        else if (t.marca == CC('v','d','i','m') && t.n >= 8) { f.ancho = r32(t.p); f.alto = r32(t.p + 4); }
        else if (t.marca == CC('c','o','d','c') && t.n >= 4) { uint32_t c = r32(t.p); for (i = 0; i < 4; i++) f.codec[i] = (char)(c >> (24 - 8 * i)); }
        else if (t.marca == CC('e','x','t','n') && (!strcmp(f.codec, "avc1") || !strcmp(f.codec, "avc3")))
            /* el avcC va dentro de dos diccionarios: se busca el bloque de datos que lo parezca */
            for (i = 4; i + 8 <= t.n && !f.vale; i++)
                if (r32(t.p + i) == CC('d','a','t','v')) {
                    uint32_t l = r32(t.p + i - 4);
                    if (l > 8 && l - 4 <= t.n - i) f.vale = lee_avcc(s, t.p + i + 4, l - 8, &f);
                }
    }
    if (!video || !memcmp(&f, &s->fmt, sizeof f)) return;
    memcpy(&s->fmt, &f, sizeof f);
    if (s->cb.formato) s->cb.formato(s->cb.u, &s->fmt);
}

/* el movil marca como hay que girar la imagen (clave 29): medido por iPhoneMirror en un iPad */
static int lee_giro(const uint8_t *p, unsigned n)
{
    const uint8_t *fin = p + n, *q;
    trozo_t par, k, v;
    while (trozo(&p, fin, &par)) {
        if (par.marca != CC('k','e','y','v')) continue;
        q = par.p;
        if (!trozo(&q, par.p + par.n, &k) || k.marca != CC('i','d','x','k') || k.n != 2 || k.p[0] != 29 || k.p[1]) continue;
        if (!trozo(&q, par.p + par.n, &v) || v.marca != CC('n','m','b','v') || v.n != 5 || v.p[0] != 3) continue;
        switch (r32(v.p + 1)) { case 0: return 0; case 3: return 180; case 4: return 90; case 7: return 270; default: return -1; }
    }
    return -1;
}

static int da_imagen(qt_sesion *s, const uint8_t *p, unsigned n, int giro)
{
    unsigned o = 0, k, l, sal = 0;
    qt_imagen im;
    if (!s->fmt.vale) return 0;
    if (s->ncsd + n * 2 + 16 > s->cimg) {            /* *2: por si la longitud va en 1 o 2 bytes */
        uint8_t *m = (uint8_t *)realloc(s->img, s->ncsd + n * 2 + 16);
        if (!m) return mal(s, "sin memoria");
        s->img = m; s->cimg = s->ncsd + n * 2 + 16;
    }
    im.clave = 0;
    for (o = 0; o + s->tam_nal < n; o += s->tam_nal + l) {
        for (l = 0, k = 0; k < s->tam_nal; k++) l = l << 8 | p[o + k];
        if (!l || l > n - o - s->tam_nal) { nota(s, "imagen mal cortada", p, n < 32 ? n : 32); return 0; }
        if ((p[o + s->tam_nal] & 31) == 5) im.clave = 1;
    }
    if (im.clave) { memcpy(s->img, s->csd, s->ncsd); sal = s->ncsd; }
    for (o = 0; o + s->tam_nal < n; o += s->tam_nal + l) {
        for (l = 0, k = 0; k < s->tam_nal; k++) l = l << 8 | p[o + k];
        s->img[sal] = s->img[sal + 1] = s->img[sal + 2] = 0; s->img[sal + 3] = 1;
        memcpy(s->img + sal + 4, p + o + s->tam_nal, l);
        sal += l + 4;
    }
    im.h264 = s->img; im.len = sal; im.giro = giro;
    s->imagenes++; s->claves += (unsigned)im.clave;
    s->cb.imagen(s->cb.u, &im);
    return 0;
}

/* FEED: ... + sbuf { opts, stia, sdat, nsmp, ssiz, fdsc, satt, sary } */
static int al_feed(qt_sesion *s, const uint8_t *t, unsigned n)
{
    const uint8_t *p = t + 16, *fin = t + n, *datos = NULL;
    unsigned ndatos = 0;
    int giro = -1;
    trozo_t sb, c;
    if (!trozo(&p, fin, &sb) || sb.marca != CC('s','b','u','f')) { nota(s, "FEED raro", t, n < 64 ? n : 64); return 0; }
    p = sb.p; fin = sb.p + sb.n;
    while (trozo(&p, fin, &c)) {
        if (c.marca == CC('f','d','s','c')) lee_formato(s, c.p, c.n);
        else if (c.marca == CC('s','d','a','t')) { datos = c.p; ndatos = c.n; }
        else if (c.marca == CC('s','a','t','t')) giro = lee_giro(c.p, c.n);
    }
    return datos ? da_imagen(s, datos, ndatos, giro) : 0;
}

static int al_sync(qt_sesion *s, const uint8_t *t, unsigned n)
{
    static const uint8_t err[42] = { 42,0,0,0,'t','c','i','d', 34,0,0,0,'v','y','e','k', 13,0,0,0,'k','r','t','s','E','r','r','o','r', 13,0,0,0,'v','b','m','n',3 };
    uint64_t reloj, id, v;
    uint32_t tipo;
    uint8_t b[24];
    if (n < 28) { nota(s, "SYNC corto", t, n); return 0; }
    reloj = r64(t + 8); tipo = r32(t + 16); id = r64(t + 20);
    v = n >= 36 ? r64(t + 28) : 0;
    switch (tipo) {
    case CC('c','w','p','a'):
        if (n < 36) return mal(s, "CWPA corto");
        if (s->estado < QT_NEGOCIA) s->estado = QT_NEGOCIA;
        return manda_hpd1(s) || responde64(s, id, v + 0x1000) ? -1 : 0;
    case CC('c','v','r','p'):
        if (n < 36) return mal(s, "CVRP corto");
        s->reloj_video = v; s->hay_video = 1;
        if (n > 44 && r32(t + 40) == CC('d','i','c','t')) {      /* trae ya el primer formato */
            const uint8_t *p = t + 44, *fin = t + n, *q;
            trozo_t par, k, d;
            while (trozo(&p, fin, &par)) { q = par.p; if (trozo(&q, par.p + par.n, &k) && trozo(&q, par.p + par.n, &d) && d.marca == CC('f','d','s','c')) lee_formato(s, d.p, d.n); }
        }
        return qt_pide(s) || responde64(s, id, v + 0x1000af) ? -1 : 0;
    case CC('c','l','o','k'): return responde64(s, id, reloj + 0x10000);
    case CC('t','i','m','e'):
        w64(b, s->cb.reloj_ns(s->cb.u) - s->t0); w32(b + 8, 1000000000u); w32(b + 12, 1); w64(b + 16, 0);
        return responde(s, id, b, 24);
    case CC('a','f','m','t'): return responde(s, id, err, 42);
    case CC('s','k','e','w'): return responde64(s, id, 0x40e7700000000000ull);                 /* 48000.0 */
    case CC('g','o','!',' '): return responde(s, id, (const uint8_t *)"\0\0\0\0", 4);
    case CC('s','t','o','p'):
        if (s->estado == QT_PARANDO) s->estado = QT_PARADO;
        return responde(s, id, (const uint8_t *)"\0\0\0\0", 4);
    default: s->raras++; nota(s, "SYNC desconocido", t, n < 64 ? n : 64); return 0;
    }
}

static int al_asyn(qt_sesion *s, const uint8_t *t, unsigned n)
{
    uint32_t tipo;
    if (n < 20) { nota(s, "ASYN corto", t, n); return 0; }
    tipo = r32(t + 16);
    if (tipo == CC('f','e','e','d')) {
        if (s->estado < QT_VIDEO) s->estado = QT_VIDEO;
        return al_feed(s, t + 4, n - 4);
    }
    if (tipo == CC('e','a','t','!')) { s->sonidos++; return 0; }
    if (tipo == CC('r','e','l','s') && s->estado == QT_PARANDO) s->estado = QT_PARADO;
    nota(s, "ASYN", t, n < 64 ? n : 64);
    return 0;
}

#define PERDIDO_MAX (2u * TRAMA_MAX)
static int una_trama(qt_sesion *s, const uint8_t *t, unsigned n)
{
    uint32_t m = r32(t + 4);
    s->tramas++;
    if (m == PING) { if (s->estado == QT_ESPERA_PING) s->estado = QT_ESPERA_RELOJ; nota(s, "PING", t, n < 16 ? n : 16); return qt_ping(s); }
    if (m == SYNC) { nota(s, "SYNC", t, n < 64 ? n : 64); return al_sync(s, t, n); }
    if (m == ASYN) return al_asyn(s, t, n);
    if (m == RPLY) { nota(s, "RPLY", t, n < 32 ? n : 32); return 0; }
    s->raras++; nota(s, "trama desconocida", t, n < 32 ? n : 32);
    return 0;
}

/* donde empieza la siguiente trama que lo parezca, a partir de o; si no hay, casi al final (una puede estar a medias) */
static unsigned busca_trama(const uint8_t *b, unsigned o, unsigned n)
{
    uint32_t l, m;
    for (; o + 8 <= n; o++) {
        l = r32(b + o); m = r32(b + o + 4);
        if (l >= 16 && l <= TRAMA_MAX && (m == PING || m == SYNC || m == ASYN)) return o;
    }
    return o;
}

int qt_recibe(qt_sesion *s, const uint8_t *d, unsigned n)
{
    unsigned o = 0, l, m;
    if (s->estado == QT_MAL) return -1;
    if (s->n + n > s->cap) {
        unsigned c = s->cap ? s->cap : 65536;
        uint8_t *m;
        while (c < s->n + n) c *= 2;
        m = (uint8_t *)realloc(s->buf, c);
        if (!m) return mal(s, "sin memoria");
        s->buf = m; s->cap = c;
    }
    memcpy(s->buf + s->n, d, n);
    s->n += n;
    while (s->n - o >= 8) {
        l = r32(s->buf + o); m = r32(s->buf + o + 4);
        if (s->perdido || l < 8 || l > TRAMA_MAX || (s->estado >= QT_NEGOCIA && m != PING && m != SYNC && m != ASYN && m != RPLY)) {
            /* se ha perdido o estropeado un trozo por el camino: tirar hasta la siguiente trama y seguir */
            unsigned v = o;
            if (!s->perdido) { s->perdido = 1; s->saltos++; nota(s, "hilo perdido", s->buf + o, s->n - o < 32 ? s->n - o : 32); }
            o = busca_trama(s->buf, o, s->n);
            s->tirados += o - v;
            if (s->tirados > PERDIDO_MAX) return mal(s, "datos sin sentido por el USB");
            if (s->n - o < 8) break;
            s->perdido = 0; s->tirados = 0;
            continue;
        }
        if (s->n - o < l) break;
        if (una_trama(s, s->buf + o, l)) return -1;
        o += l;
    }
    if (o) { memmove(s->buf, s->buf + o, s->n - o); s->n -= o; }
    return 0;
}

int qt_pide(qt_sesion *s)
{
    if (!s->hay_video || s->estado >= QT_PARANDO) return 0;
    s->pedidas++;
    return manda_corta(s, s->reloj_video, CC('n','e','e','d'));
}
int qt_ping(qt_sesion *s)
{
    uint8_t t[16];
    return manda(s, t, w32(w32(w32(w32(t, 16), PING), 0), 1));
}
int qt_para(qt_sesion *s)
{
    if (s->estado >= QT_PARANDO) return 0;
    if (s->estado < QT_NEGOCIA) { s->estado = QT_PARADO; return 0; }
    s->estado = QT_PARANDO;
    return manda_corta(s, SIN_RELOJ, CC('h','p','d','0'));
}

void qt_inicia(qt_sesion *s, const qt_cb *cb, unsigned ancho, unsigned alto, int demo)
{
    memset(s, 0, sizeof *s);
    s->cb = *cb; s->pide_ancho = ancho; s->pide_alto = alto; s->demo = demo;
    s->tam_nal = 4;
    s->t0 = cb->reloj_ns(cb->u);
}
void qt_libera(qt_sesion *s) { free(s->buf); free(s->img); s->buf = s->img = NULL; s->cap = s->n = s->cimg = 0; }
