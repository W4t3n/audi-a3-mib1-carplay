/* SPDX-License-Identifier: GPL-3.0-or-later -- ver iphone_sim.h */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "iphone_sim.h"
typedef uint8_t u8; typedef uint32_t u32; typedef uint64_t u64;
#define CC(s) ((u32)(u8)s[0] << 24 | (u32)(u8)s[1] << 16 | (u32)(u8)s[2] << 8 | (u32)(u8)s[3])
struct iphone_sim {
    const char *patron, *modo, *mal;
    u8 *sal; unsigned ns, cs, os;            /* cola hacia el programa */
    u8 ent[4096]; unsigned ne;
    u8 *v; unsigned nv, pv;                  /* video */
    u8 sps[256], pps[256]; unsigned nsps, npps; int cambia;
    u64 id, espera[32]; u32 tipo[32]; int nesp;
    unsigned ancho, alto, img, per; int demo, hpd1, parado, cvrp, turno, giro;
};
static u32 r32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static u64 r64(const u8 *p) { return r32(p) | (u64)r32(p + 4) << 32; }
static void mal(iphone_sim *s, const char *t) { if (!s->mal) s->mal = t; }
static void pon(iphone_sim *s, const void *d, unsigned n)
{
    if (s->ns + n > s->cs) { s->cs = (s->ns + n) * 2; s->sal = realloc(s->sal, s->cs); }
    memcpy(s->sal + s->ns, d, n); s->ns += n;
}
static void p32(iphone_sim *s, u32 v) { u8 b[4] = { v, v >> 8, v >> 16, v >> 24 }; pon(s, b, 4); }
static void p64(iphone_sim *s, u64 v) { p32(s, (u32)v); p32(s, (u32)(v >> 32)); }
static unsigned abre(iphone_sim *s, const char *m) { unsigned i = s->ns; p32(s, 0); p32(s, CC(m)); return i; }
static void cierra(iphone_sim *s, unsigned i) { u32 l = s->ns - i; s->sal[i] = l; s->sal[i + 1] = l >> 8; s->sal[i + 2] = l >> 16; s->sal[i + 3] = l >> 24; }
static unsigned sync_(iphone_sim *s, u64 reloj, const char *t)
{
    unsigned i = abre(s, "sync");
    p64(s, reloj); p32(s, CC(t)); p64(s, ++s->id);
    s->espera[s->nesp] = s->id; s->tipo[s->nesp++] = CC(t);
    return i;
}
static unsigned asyn_(iphone_sim *s, u64 reloj, const char *t) { unsigned i = abre(s, "asyn"); p64(s, reloj); p32(s, CC(t)); return i; }
static void idxk(iphone_sim *s, int k) { unsigned i = abre(s, "idxk"); u8 b[2] = { k, 0 }; pon(s, b, 2); cierra(s, i); }
static void strk(iphone_sim *s, const char *k) { unsigned i = abre(s, "strk"); pon(s, k, strlen(k)); cierra(s, i); }

/* siguiente NAL desde pv; devuelve longitud y deja *ini */
static unsigned nal(iphone_sim *s, unsigned p, unsigned *ini, unsigned *sig)
{
    unsigned i = p, f;
    while (i + 3 < s->nv && !(s->v[i] == 0 && s->v[i + 1] == 0 && s->v[i + 2] == 1)) i++;
    if (i + 3 >= s->nv) return 0;
    *ini = i + 3;
    for (f = *ini; f + 3 < s->nv && !(s->v[f] == 0 && s->v[f + 1] == 0 && (s->v[f + 2] == 1 || (s->v[f + 2] == 0 && s->v[f + 3] == 1))); f++) ;
    if (f + 3 >= s->nv) f = s->nv;
    *sig = f;
    return f - *ini;
}
static void fdsc(iphone_sim *s)
{
    unsigned f = abre(s, "fdsc"), i, e, k, d, k2, a;
    u32 w = 0, h = 0;
    i = abre(s, "mdia"); p32(s, CC("vide")); cierra(s, i);
    w = s->ancho; h = s->alto;
    i = abre(s, "vdim"); p32(s, w); p32(s, h); cierra(s, i);
    i = abre(s, "codc"); p32(s, strcmp(s->modo, "hevc") ? CC("avc1") : CC("hvc1")); cierra(s, i);
    e = abre(s, "extn");
    k = abre(s, "keyv"); idxk(s, 0x31); d = abre(s, "dict"); k2 = abre(s, "keyv"); idxk(s, 0x69);
    a = abre(s, "datv");
    { u8 c[6] = { 1, s->sps[1], s->sps[2], s->sps[3], 0xff, 0xe1 }, l[2] = { s->nsps >> 8, s->nsps }, m[3] = { 1, s->npps >> 8, s->npps };
      pon(s, c, 6); pon(s, l, 2); pon(s, s->sps, s->nsps); pon(s, m, 3); pon(s, s->pps, s->npps); }
    if (s->sps[1] >= 100) { u8 x[4] = { 0xfd, 0xf8, 0xf8, 0 }; pon(s, x, 4); }
    cierra(s, a); cierra(s, k2); cierra(s, d); cierra(s, k); cierra(s, e); cierra(s, f);
}
/* avanza hasta la siguiente imagen, recogiendo SPS y PPS; devuelve 1 si hay imagen en ini,len */
static int siguiente(iphone_sim *s, unsigned *ini, unsigned *len)
{
    unsigned l, sig; int vueltas = 0;
    for (;;) {
        l = nal(s, s->pv, ini, &sig);
        if (!l) { if (vueltas++) return 0; s->pv = 0; continue; }
        s->pv = sig;
        switch (s->v[*ini] & 31) {
        case 7: if (l != s->nsps || memcmp(s->sps, s->v + *ini, l)) { memcpy(s->sps, s->v + *ini, l); s->nsps = l; s->cambia = 1; } break;
        case 8: if (l != s->npps || memcmp(s->pps, s->v + *ini, l)) { memcpy(s->pps, s->v + *ini, l); s->npps = l; s->cambia = 1; } break;
        case 1: case 5: *len = l; return 1;
        }
    }
}
static void carga(iphone_sim *s)
{
    char n[512]; FILE *f; unsigned ini, len;
    snprintf(n, sizeof n, s->patron, s->ancho);
    f = fopen(n, "rb");
    if (!f) { mal(s, "el simulador no encuentra el video"); return; }
    fseek(f, 0, SEEK_END); s->nv = ftell(f); rewind(f); free(s->v); s->v = malloc(s->nv); if (fread(s->v, 1, s->nv, f) != s->nv) abort(); fclose(f);
    s->pv = 0; s->nsps = s->npps = 0;
    siguiente(s, &ini, &len); s->pv = 0;
}
/* SIM_IPHONE_QUIETA=<n>: tras n imagenes la pantalla se queda quieta y no manda mas */
static void feed(iphone_sim *s)
{
    unsigned i, b, c, ini, len, k; u8 l[4];
    if (getenv("SIM_IPHONE_QUIETA") && s->img >= (unsigned)atoi(getenv("SIM_IPHONE_QUIETA"))) return;
    if (!siguiente(s, &ini, &len)) return;
    i = asyn_(s, 0x7fff0001, "feed"); b = abre(s, "sbuf");
    c = abre(s, "opts"); for (k = 0; k < 6; k++) p32(s, k); cierra(s, c);
    c = abre(s, "stia"); for (k = 0; k < 18; k++) p32(s, 0); cierra(s, c);
    c = abre(s, "sdat"); l[0] = len >> 24; l[1] = len >> 16; l[2] = len >> 8; l[3] = len; pon(s, l, 4); pon(s, s->v + ini, len); cierra(s, c);
    c = abre(s, "nsmp"); p32(s, 1); cierra(s, c);
    c = abre(s, "ssiz"); p32(s, len + 4); cierra(s, c);
    if (s->cambia) { fdsc(s); s->cambia = 0; }
    c = abre(s, "satt"); k = abre(s, "keyv"); idxk(s, 19); { unsigned q = abre(s, "bulv"); pon(s, "\1", 1); cierra(s, q); } cierra(s, k);
    if (s->giro >= 0) { k = abre(s, "keyv"); idxk(s, 29); { unsigned q = abre(s, "nmbv"); pon(s, "\3", 1); p32(s, s->giro); cierra(s, q); } cierra(s, k); }
    cierra(s, c); cierra(s, b); cierra(s, i);
    s->img++;
}
/* HPD1 { Valeria: b, HEVC...: b, DisplaySize: { Width: f64, Height: f64 } } */
static int trozo(const u8 *p, unsigned n, const char *m) { return n >= 8 && r32(p) >= 8 && r32(p) <= n && r32(p + 4) == CC(m); }
static void lee_hpd1(iphone_sim *s, const u8 *p, unsigned n)
{
    unsigned o, k, l; double d;
    if (!trozo(p, n, "dict") || r32(p) != n) { mal(s, "HPD1 sin diccionario"); return; }
    for (o = 8; o < n; o += r32(p + o)) {
        const u8 *q = p + o; char nom[64] = "";
        if (!trozo(q, n - o, "keyv") || !trozo(q + 8, r32(q) - 8, "strk")) { mal(s, "HPD1 mal formado"); return; }
        k = r32(q + 8) - 8; memcpy(nom, q + 16, k < 63 ? k : 63); l = 8 + r32(q + 8);
        if (l + r32(q + l) != r32(q)) { mal(s, "HPD1: longitud del valor"); return; }
        if (!strcmp(nom, "Valeria") && trozo(q + l, r32(q) - l, "bulv")) s->demo = q[l + 8];
        else if (!strcmp(nom, "HEVCDecoderSupports444") && trozo(q + l, r32(q) - l, "bulv")) { if (q[l + 8]) mal(s, "HPD1 pide HEVC"); }
        else if (!strcmp(nom, "DisplaySize") && trozo(q + l, r32(q) - l, "dict") && r32(q + l) == 8 + 38 + 39) {
            const u8 *e = q + l + 8;
            if (memcmp(e + 16, "Width", 5) || e[29] != 6 || memcmp(e + 38 + 16, "Height", 6) || e[38 + 30] != 6) { mal(s, "HPD1: tamano mal formado"); return; }
            memcpy(&d, e + 30, 8); s->ancho = (unsigned)d; memcpy(&d, e + 38 + 31, 8); s->alto = (unsigned)d;
        } else { mal(s, "HPD1: clave desconocida"); return; }
    }
    if (!s->ancho || !s->alto) mal(s, "HPD1 sin tamano");
    s->hpd1 = 1;
}
static void contesta(iphone_sim *s, const u8 *t, unsigned n)
{
    int i; u32 tipo;
    if (n < 20) { mal(s, "RPLY corto"); return; }
    for (i = 0; i < s->nesp && s->espera[i] != r64(t + 8); i++) ;
    if (i == s->nesp) { mal(s, "RPLY a algo que no se ha preguntado"); return; }
    tipo = s->tipo[i]; s->espera[i] = s->espera[--s->nesp]; s->tipo[i] = s->tipo[s->nesp];
    if (n != (tipo == CC("time") ? 44u : tipo == CC("afmt") ? 62u : tipo == CC("go! ") || tipo == CC("stop") ? 24u : 28u)) { mal(s, "RPLY de longitud equivocada"); return; }
    if (tipo == CC("skew")) { double d; memcpy(&d, t + 20, 8); if (d != 48000.0) mal(s, "SKEW"); }
    if (tipo == CC("time") && (r32(t + 28) != 1000000000u || r32(t + 32) != 1)) mal(s, "TIME");
    if (tipo == CC("cwpa")) {
        unsigned c, d, k;
        if (!s->hpd1) { mal(s, "contesta CWPA sin haber mandado HPD1"); return; }
        carga(s);
        if (s->mal) return;
        c = sync_(s, 1, "cvrp"); p64(s, 0x113538da0ull); d = abre(s, "dict");
        k = abre(s, "keyv"); strk(s, "FormatDescription"); fdsc(s); cierra(s, k); cierra(s, d); cierra(s, c); s->cambia = 0;
    } else if (tipo == CC("cvrp")) {
        cierra(s, sync_(s, 0x7fff0001, "clok"));
        { unsigned a = asyn_(s, 0x7fff0001, "sprp"); strk(s, "ObeyEmptyMediaMarkers"); cierra(s, a); }
        s->cvrp = 1;
        if (s->per && !s->turno++) feed(s);
    } else if (tipo == CC("clok")) { cierra(s, sync_(s, 0x7fff1000, "time")); cierra(s, sync_(s, 0x7fff1000, "time")); }
    else if (tipo == CC("time") && !strcmp(s->modo, "raro")) {
        unsigned a = sync_(s, 1, "xyzw"); cierra(s, a); s->nesp--;
        a = sync_(s, 0x7fff0001, "go! "); p32(s, 1); cierra(s, a);
        cierra(s, sync_(s, 0x7fff0001, "skew"));
        a = asyn_(s, 0x7fff0001, "tjmp"); for (n = 0; n < 13; n++) p32(s, n); cierra(s, a);
        a = abre(s, "abcd"); p32(s, 5); cierra(s, a);
        s->modo = "";
    }
}
static void trama(iphone_sim *s, const u8 *t, unsigned n)
{
    u32 m = r32(t + 4), tipo;
    if (m == CC("ping")) {
        if (n != 16 || r32(t + 8) || r32(t + 12) != 1) mal(s, "PING mal");
        if (!strcmp(s->modo, "espera")) { s->modo = ""; pon(s, t, 16); return; }
        if (!strcmp(s->modo, "sin_confianza")) return;
        if (!strcmp(s->modo, "callado")) { s->modo = ""; return; }          /* saluda, no hace caso a la primera respuesta */
        if (!s->id) { unsigned a = sync_(s, 1, "cwpa"); p64(s, 0x4000135a000074e0ull); cierra(s, a); }
    } else if (m == CC("rply")) contesta(s, t, n);
    else if (m == CC("asyn") && n >= 20) {
        tipo = r32(t + 16);
        if (tipo == CC("hpd1")) lee_hpd1(s, t + 20, n - 20);
        else if (tipo == CC("need")) {
            if (n != 20 || r64(t + 8) != 0x113538da0ull) mal(s, "NEED con otro reloj");
            s->per++;
            if (s->cvrp && !s->parado) feed(s);
        } else if (tipo == CC("hpd0")) {
            if (r64(t + 8) != 1) mal(s, "HPD0 con reloj");
            s->parado = 1;
            cierra(s, sync_(s, 0x7fff0001, "stop")); cierra(s, asyn_(s, 0x7fff0001, "rels"));
        } else mal(s, "ASYN desconocido");
    } else mal(s, "trama desconocida");
}
void iph_recibe(iphone_sim *s, const u8 *d, unsigned n)
{
    unsigned l;
    if (!strcmp(s->modo, "mudo")) return;
    while (n && !s->mal) {
        unsigned k = n < sizeof s->ent - s->ne ? n : sizeof s->ent - s->ne;
        memcpy(s->ent + s->ne, d, k); s->ne += k; d += k; n -= k;
        while (s->ne >= 8 && (l = r32(s->ent)) <= s->ne) {
            if (l < 8) { mal(s, "longitud"); return; }
            trama(s, s->ent, l); memmove(s->ent, s->ent + l, s->ne - l); s->ne -= l;
        }
        if (s->ne == sizeof s->ent) mal(s, "trama enorme");
    }
}
int iph_lee(iphone_sim *s, u8 *d, unsigned n)
{
    unsigned k = s->ns - s->os;
    if (k > n) k = n;
    memcpy(d, s->sal + s->os, k); s->os += k;
    if (s->os == s->ns) s->os = s->ns = 0;
    return (int)k;
}
iphone_sim *iph_abre(const char *h264, const char *modo)
{
    static const u8 ping[16] = { 16,0,0,0, 'g','n','i','p', 0,0,0,0, 1,0,0,0 };
    iphone_sim *s = calloc(1, sizeof *s);
    s->patron = h264; s->modo = modo ? modo : ""; s->giro = getenv("SIM_IPHONE_GIRO") ? atoi(getenv("SIM_IPHONE_GIRO")) : -1;
    s->cs = 65536; s->sal = malloc(s->cs);
    if (strcmp(s->modo, "mudo") && strcmp(s->modo, "espera")) pon(s, ping, 16);
    return s;
}
void iph_cierra(iphone_sim *s) { free(s->sal); free(s->v); free(s); }
const char *iph_mal(const iphone_sim *s) { return s->mal; }
void iph_datos(const iphone_sim *s, unsigned *an, unsigned *al, int *demo, unsigned *img, unsigned *per, int *par)
{ *an = s->ancho; *al = s->alto; *demo = s->demo; *img = s->img; *per = s->per; *par = s->parado; }
