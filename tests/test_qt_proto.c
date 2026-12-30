/* SPDX-License-Identifier: GPL-3.0-or-later
 * Pruebas de src/espejo/qt_proto.c contra el iPhone de mentira.
 *   test_qt_proto [video.h264]            conversacion entera, con los bytes cortados al azar (sin video: uno inventado)
 *   test_qt_proto - <trama> [...]         solo comprueba que tramas sueltas de fichero no lo rompen */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "qt_proto.h"
#include "sim/iphone_sim.h"
static int fallos, hechas;
#define OK(c, ...) do { hechas++; if (!(c)) { fallos++; printf("FALLO linea %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* un SPS/PPS y unas imagenes pequenas inventadas: no hace falta decodificarlas */
static const uint8_t SPS_800[] = { 0x67,0x42,0xc0,0x1f,0xda,0x03,0x20,0xf6,0x84,0x00,0x00,0x03,0x00,0x04 };
typedef struct { iphone_sim *ip; unsigned img, claves, formatos, bytes; int giro; qt_formato f; uint64_t t; uint8_t ult[8]; } yo_t;
static int envia(void *u, const uint8_t *d, unsigned n) { iph_recibe(((yo_t *)u)->ip, d, n); return 0; }
static uint64_t reloj(void *u) { return ((yo_t *)u)->t += 1000000; }
static void formato(void *u, const qt_formato *f) { yo_t *y = u; y->f = *f; y->formatos++; }
static void imagen(void *u, const qt_imagen *i)
{
    yo_t *y = u;
    y->img++; y->claves += i->clave; y->bytes += i->len; y->giro = i->giro;
    OK(i->len > 5 && !i->h264[0] && !i->h264[1] && !i->h264[2] && i->h264[3] == 1, "no empieza por 00 00 00 01");
    OK((i->h264[4] & 31) == (i->clave ? 7 : 1), "primer NAL %d", i->h264[4] & 31);
}
static void imagen_floja(void *u, const qt_imagen *i) { yo_t *y = u; (void)i; y->img++; }
static const qt_cb CB0 = { NULL, envia, reloj, formato, imagen, NULL };

static void paseo(const char *video, const char *modo, unsigned an, unsigned al, int trocea, int demo)
{
    yo_t y;
    qt_cb cb = CB0;
    qt_sesion s;
    uint8_t b[70000];
    unsigned a = 0, h = 0, im = 0, pe = 0, v;
    int n, d = 0, p = 0, r = 0;
    memset(&y, 0, sizeof y);
    y.ip = iph_abre(video, modo); cb.u = &y;
    qt_inicia(&s, &cb, an, al, demo);
    if (!strcmp(modo, "espera")) { OK(iph_lee(y.ip, b, 100) == 0, "deberia callar"); qt_ping(&s); }
    for (v = 0; v < 400000 && y.img < 200 && !r; v++) {
        unsigned k = trocea ? 1 + (unsigned)(rand() % trocea) : sizeof b;
        n = iph_lee(y.ip, b, k > sizeof b ? sizeof b : k);
        if (n <= 0) break;
        v = y.img;
        r = qt_recibe(&s, b, (unsigned)n);
        if (y.img != v) qt_pide(&s);
        v = 0;
    }
    iph_datos(y.ip, &a, &h, &d, &im, &pe, &p);
    OK(!r && !iph_mal(y.ip), "%s", s.error ? s.error : iph_mal(y.ip) ? iph_mal(y.ip) : "?");
    OK(a == an && h == al && d == demo, "HPD1 pide %ux%u", a, h);
    if (!strcmp(modo, "hevc")) { OK(y.img == 0 && y.formatos == 1 && !y.f.vale && !strcmp(y.f.codec, "hvc1"), "HEVC: %u %u", y.img, y.formatos); goto fin; }
    OK(y.img == 200 && y.claves > 0 && s.estado == QT_VIDEO, "imagenes %u claves %u estado %s", y.img, y.claves, qt_nombre_estado(s.estado));
    OK(y.formatos >= 1 && y.f.vale && y.f.an_vis && y.f.al_vis, "formato");
    OK(!qt_para(&s), "parar");
    while ((n = iph_lee(y.ip, b, sizeof b)) > 0) qt_recibe(&s, b, (unsigned)n);
    iph_datos(y.ip, &a, &h, &d, &im, &pe, &p);
    OK(p && s.estado == QT_PARADO && !iph_mal(y.ip), "parada: %s %s", qt_nombre_estado(s.estado), iph_mal(y.ip) ? iph_mal(y.ip) : "");
    printf("  %-6s trozos<=%-5d %ux%u -> visible %ux%u (cod %ux%u) perfil %u refs %u cabac %u, %u formatos, %u bytes\n", *modo ? modo : "normal", trocea, an, al,
        y.f.an_vis, y.f.al_vis, y.f.an_cod, y.f.al_cod, y.f.perfil, y.f.refs, y.f.cabac, y.formatos, y.bytes);
fin:
    qt_libera(&s); iph_cierra(y.ip);
}

/* por el camino se pierde un trozo (o llega con basura): tiene que volver a coger el hilo y seguir */
static void corte(const char *video, int basura_en_vez)
{
    yo_t y;
    qt_cb cb = CB0;
    qt_sesion s;
    static uint8_t b[4096];
    unsigned v = 0, sal = 0, l = 0;
    int n, r = 0, hecho = 0, vacias = 0;
    memset(&y, 0, sizeof y);
    y.ip = iph_abre(video, ""); cb.u = &y; cb.imagen = imagen_floja;
    qt_inicia(&s, &cb, 800, 800, 0);
    while (y.img < 200 && !r && vacias < 5) {
        n = iph_lee(y.ip, b, sizeof b);
        if (n <= 0) { vacias++; qt_pide(&s); continue; }
        vacias = 0;
        if (y.img >= 50 && ++l % 40 == 0 && hecho < 5) { hecho++; if (!basura_en_vez) continue; memset(b, 0x5a + hecho, (unsigned)n); }
        v = y.img; sal = s.saltos;
        r = qt_recibe(&s, b, (unsigned)n);
        if (y.img != v || s.saltos != sal) qt_pide(&s);
    }
    OK(!r && y.img == 200 && s.estado == QT_VIDEO, "corte: %d, %u imagenes, %u saltos, %s", r, y.img, s.saltos, s.error ? s.error : "");
    printf("  trozo %s: %d veces, %u saltos, sigue\n", basura_en_vez ? "estropeado" : "perdido", hecho, s.saltos);
    qt_libera(&s); iph_cierra(y.ip);
}

/* bytes al azar y tramas estropeadas: no puede leer fuera (se compila con ASan) */
static uint64_t reloj_f(void *u) { (void)u; return 0; }
static int nada(void *u, const uint8_t *d, unsigned n) { (void)u; (void)d; (void)n; return 0; }
static unsigned leidos;
static void nada_im(void *u, const qt_imagen *i) { unsigned k; (void)u; for (k = 0; k < i->len; k++) leidos += i->h264[k]; }
static void basura(const uint8_t *base, unsigned nb, int veces)
{
    static const qt_cb c = { NULL, nada, reloj_f, NULL, nada_im, NULL };
    uint8_t *b = malloc(nb + 64);
    int i, k;
    for (i = 0; i < veces; i++) {
        qt_sesion s;
        qt_inicia(&s, &c, 800, 800, 0);
        memcpy(b, base, nb);
        for (k = 0; k < 1 + i % 6; k++) b[(i & 1 ? rand() % (nb < 1200 ? nb : 1200) : rand() % nb)] = (uint8_t)rand();
        if (i % 3 && nb >= 4) { b[0] = (uint8_t)nb; b[1] = (uint8_t)(nb >> 8); b[2] = (uint8_t)(nb >> 16); b[3] = 0; }
        qt_recibe(&s, b, nb); qt_recibe(&s, b, nb);
        qt_libera(&s);
    }
    free(b);
}

/* un Annex-B con SPS y PPS buenos y rebanadas de relleno: el protocolo no las mira por dentro */
static const char *inventado(void)
{
    static const char *nom = "qt_proto_prueba.h264";
    static const uint8_t pps[] = { 0,0,0,1, 0x68,0xce,0x3c,0x80 };
    FILE *f = fopen(nom, "wb"); int i, k;
    if (!f) return NULL;
    for (i = 0; i < 60; i++) {
        if (i % 20 == 0) { fwrite("\0\0\0\1", 1, 4, f); fwrite(SPS_800, 1, sizeof SPS_800, f); fwrite(pps, 1, sizeof pps, f); }
        fwrite("\0\0\0\1", 1, 4, f); fputc(i % 20 ? 0x41 : 0x65, f);
        for (k = 0; k < 200 + i * 37; k++) fputc(1 + rand() % 255, f);
    }
    fclose(f);
    return nom;
}

/* SPS sin VUI: 800x480, nivel 5.1. Arreglado, tiene que decir lo mismo y avisar del orden */
static void arreglos(void)
{
    static const uint8_t sin_vui[] = { 0x67, 0x42, 0xc0, 0x33, 0xda, 0x03, 0x20, 0xf6, 0x40 };
    static const uint8_t iphone[] = { 0x27,0x64,0x00,0x33,0xac,0x56,0x80,0x47,0x01,0x33,0xe6,0x9e,0x6e,0x04,0x04,0x04,0x04 };
    uint8_t d[64];
    qt_formato a, b;
    unsigned n;
    memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
    OK(qt_lee_sps(sin_vui, sizeof sin_vui, &a) && a.an_vis == 800 && a.al_vis == 480 && a.espera_orden, "SPS sin VUI %ux%u", a.an_vis, a.al_vis);
    n = qt_arregla_sps(sin_vui, sizeof sin_vui, d, sizeof d);
    OK(n > sizeof sin_vui && qt_lee_sps(d, n, &b) && b.an_vis == 800 && b.al_vis == 480 && !b.espera_orden && b.nivel == 31, "SPS sin VUI arreglado: %u, %ux%u nivel %u", n, b.an_vis, b.al_vis, b.nivel);
    OK(!qt_arregla_sps(d, n, d, sizeof d), "arreglar dos veces");
    memset(&a, 0, sizeof a);
    OK(qt_lee_sps(iphone, sizeof iphone, &a) && a.an_vis == 1126 && a.al_vis == 2436 && a.rango_completo && a.matriz == 2 && a.espera_orden, "SPS de iPhone %ux%u", a.an_vis, a.al_vis);
    n = qt_arregla_sps(iphone, sizeof iphone, d, sizeof d);
    OK(n && qt_lee_sps(d, n, &b) && b.an_vis == 1126 && b.al_vis == 2436 && b.rango_completo && !b.espera_orden, "SPS de iPhone arreglado");
}

int main(int argc, char **argv)
{
    const char *video = argc > 1 ? argv[1] : inventado();
    qt_formato f;
    int i;
    srand(7);
    memset(&f, 0, sizeof f);
    OK(qt_lee_sps(SPS_800, sizeof SPS_800, &f) == 1 && f.an_vis == 800 && f.al_vis == 480 && f.perfil == 66, "SPS: %ux%u", f.an_vis, f.al_vis);
    arreglos();
    corte(video, 0); corte(video, 1);
    if (video && strcmp(video, "-")) {
        paseo(video, "", 800, 800, 0, 0);
        paseo(video, "", 1440, 900, 1, 1);
        paseo(video, "", 800, 800, 700, 0);
        paseo(video, "raro", 800, 800, 5000, 0);
        paseo(video, "espera", 800, 800, 0, 0);
        paseo(video, "hevc", 800, 800, 0, 0);
        {   /* captura de la conversacion entera para estropearla */
            iphone_sim *ip = iph_abre(video, ""); static uint8_t todo[400000]; unsigned n = 0; int k;
            yo_t y; qt_cb cb = CB0; qt_sesion s; memset(&y, 0, sizeof y); y.ip = ip; cb.u = &y; cb.imagen = nada_im; qt_inicia(&s, &cb, 800, 800, 0);
            cb.formato = NULL;
            while (n + 70000 < sizeof todo && (k = iph_lee(ip, todo + n, 65000)) > 0) { qt_recibe(&s, todo + n, (unsigned)k); n += (unsigned)k; qt_pide(&s); }
            basura(todo, n, 400); qt_libera(&s); iph_cierra(ip);
        }
    }
    for (i = 2; i < argc; i++) {
        FILE *a = fopen(argv[i], "rb"); static uint8_t b[200000]; unsigned n;
        if (!a) continue;
        n = (unsigned)fread(b, 1, sizeof b, a); fclose(a);
        if (n > 8) basura(b, n, 300);
    }
    printf("%d comprobaciones, %d fallos\n", hechas, fallos);
    return fallos != 0;
}
