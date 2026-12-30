/* SPDX-License-Identifier: GPL-3.0-or-later
 * Pruebas de dsi_teclas: bytes exactos que salen, trozos, errores y traduccion a CarPlay. */
#include <stdio.h>
#include <string.h>
#include "ckl_proto.h"
#include "dsi_teclas.h"

static int g_fail, g_pass;
#define CHECK(c) do { if (c) g_pass++; else { g_fail++; \
    fprintf(stderr, "FALLO %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint8_t g_out[512];
static unsigned g_n, g_ev;
static dsit_evento g_e;
static int envia(void *u, const uint8_t *b, unsigned n) { memcpy(g_out + g_n, b, n); g_n += n; return 0; }
static int no_envia(void *u, const uint8_t *b, unsigned n) { return -1; }
static void evento(void *u, const dsit_evento *e) { g_e = *e; g_ev++; }

static const uint8_t INIT[] = { 0,0,0,6, 0, 5, 0x01,0xf7, 0,1 };
static const uint8_t ANUNCIO[] = { 0,0,0,6, 1, 0x01,0x90, 1, 0,7 };
static const uint8_t PETICION[] = { 0,0,0,2, 2, 1,
    0,0,0,47, 12, 0x01,0xf7, 0,1, 0xbe,0xff,0x9a,0x63,0xa8,0xc2,0x50,0x3f,0x89,0x09,0xdd,0x71,0x57,0xfd,0xa6,0xdc, 0,0,0,0,
    0x5f,0xf7,0x91,0x8a,0xab,0xb4,0x54,0x5e,0x96,0x61,0xbd,0xbe,0xef,0x14,0x2e,0xd1, 0x81,0xf7,0,1, 0x10,0x01 };
static const uint8_t CREADO[] = { 0,0,0,7, 13, 0,1, 0x23,0x45, 0,9 };
static const uint8_t AVISOS[] = { 0,0,0,3, 7, 0x23,0x45,
    0,0,0,9, 6, 0x23,0x45, 0,13, 0,0,0,1,   0,0,0,9, 6, 0x23,0x45, 0,13, 0,0,0,2 };
static const uint8_t AVISOS_LISTA[] = { 0,0,0,3, 7, 0x23,0x45,
    0,0,0,18, 6, 0x23,0x45, 0,12, 0, 0,0,0,2, 0,0,0,1, 0,0,0,2 };
static const uint8_t GIRO_IZDA[] = { 0,0,0,21, 6, 0x10,0x01, 0,19, 0,0,0,1, 0,0,0,16, 0xff,0xff,0xff,0xfd, 0,0,0,1 };

#define SALE(x) CHECK(g_n == sizeof x && !memcmp(g_out, x, sizeof x)); g_n = 0
static dsit abre(dsit_meta meta, int lista)
{
    static const dsit_cb cb = { 0, envia, evento, 0 };
    dsit d;
    g_n = g_ev = 0;
    dsit_inicia(&d, &cb, DSIT_AGENTE, meta, lista);
    CHECK(dsit_empieza(&d) == 0);
    SALE(INIT);
    return d;
}

static void test_saludo_y_avisos(void)
{
    unsigned i;
    dsit d = abre(DSIT_HASTA_SALUDO, 0);
    CHECK(dsit_recibe(&d, ANUNCIO, sizeof ANUNCIO) == 0 && d.estado == DSIT_SALUDADO);
    CHECK(g_n == 6 && !memcmp(g_out, PETICION, 6));              /* solo SET_FEATURE */

    d = abre(DSIT_HASTA_SERVICIO, 0);
    dsit_recibe(&d, ANUNCIO, sizeof ANUNCIO); SALE(PETICION);
    dsit_recibe(&d, CREADO, sizeof CREADO);
    CHECK(d.estado == DSIT_CON_SERVICIO && g_n == 7);            /* solo PROXY_ALIVE */

    d = abre(DSIT_HASTA_AVISOS, 1);
    dsit_recibe(&d, ANUNCIO, sizeof ANUNCIO); SALE(PETICION);
    dsit_recibe(&d, CREADO, sizeof CREADO);   SALE(AVISOS_LISTA);

    d = abre(DSIT_HASTA_AVISOS, 0);
    for (i = 0; i < sizeof ANUNCIO; i++) dsit_recibe(&d, ANUNCIO + i, 1);
    SALE(PETICION);
    dsit_recibe(&d, CREADO, sizeof CREADO); SALE(AVISOS);
    CHECK(d.estado == DSIT_ESCUCHANDO);
    for (i = 0; i < sizeof GIRO_IZDA; i++) dsit_recibe(&d, GIRO_IZDA + i, 1);
    CHECK(g_ev == 1 && g_e.giro && g_e.tecla == DSIT_T_RULETA && g_e.valor == -3 && !g_e.inicial);
    dsit_recibe(&d, CREADO, sizeof CREADO);
    CHECK(g_n == 0);                                             /* un segundo CREATED no repite nada */
}

static void test_saludo_cambiado(void)
{
    static const dsit_cb cb = { 0, envia, evento, 0 };
    static const uint8_t otro[] = { 0,0,0,6, 0, 4, 0x01,0xfa, 0x12,0x34 };
    dsit d;
    g_n = 0;
    dsit_inicia(&d, &cb, 506, DSIT_HASTA_SALUDO, 0);
    d.revision = 4; d.epoca = 0x1234;
    dsit_empieza(&d);
    SALE(otro);
}

static void test_errores(void)
{
    static const uint8_t falla[] = { 0,0,0,3, 11, 0,1 }, larga[] = { 0,1,0,0 }, vacia[] = { 0,0,0,0 };
    static const uint8_t corta[] = { 0,0,0,9, 6, 0x10,0x01, 0,19, 0,0,0,1 };
    static const dsit_cb mal = { 0, no_envia, evento, 0 };
    dsit d = abre(DSIT_HASTA_AVISOS, 0);
    dsit_recibe(&d, ANUNCIO, sizeof ANUNCIO);
    CHECK(dsit_recibe(&d, vacia, sizeof vacia) == 0);
    CHECK(dsit_recibe(&d, falla, sizeof falla) == -1 && d.estado == DSIT_ERROR && d.error);
    CHECK(dsit_recibe(&d, ANUNCIO, sizeof ANUNCIO) == -1);
    d = abre(DSIT_HASTA_AVISOS, 0);
    CHECK(dsit_recibe(&d, corta, sizeof corta) == 0 && g_ev == 0);
    CHECK(dsit_recibe(&d, larga, sizeof larga) == -1);
    dsit_inicia(&d, &mal, DSIT_AGENTE, DSIT_HASTA_AVISOS, 0);
    CHECK(dsit_empieza(&d) == -1 && d.estado == DSIT_ERROR);
}

static int orden(dsit_mapa *m, int giro, int tecla, int valor, int validez, uint32_t *o)
{
    dsit_evento e;
    e.giro = giro; e.panel = 1; e.tecla = tecla; e.valor = valor; e.validez = validez; e.inicial = (validez & 0x80) != 0;
    *o = 0;
    return dsit_a_carplay(m, &e, o);
}

static void test_carplay(void)
{
    dsit_mapa m = { 0 };
    uint32_t o;
    CHECK(orden(&m, 1, 16, 2, 1, &o) == 2 && o == CKL_CMD_RIGHT);
    CHECK(orden(&m, 1, 16, -1, 1, &o) == 1 && o == CKL_CMD_LEFT);
    CHECK(orden(&m, 1, 16, -2147483647 - 1, 1, &o) == 10 && o == CKL_CMD_LEFT);
    CHECK(orden(&m, 1, 16, 0, 1, &o) == 0 && orden(&m, 1, 17, 3, 1, &o) == 0);
    CHECK(orden(&m, 1, 16, 5, 0x81, &o) == 0);                   /* valor inicial */
    CHECK(orden(&m, 0, 16, 0, 1, &o) == 0);                      /* soltar sin haber pulsado */
    CHECK(orden(&m, 0, 16, 1, 1, &o) == 1 && o == CKL_CMD_SELECT_DOWN);
    CHECK(orden(&m, 0, 16, 2, 1, &o) == 0 && orden(&m, 0, 16, 3, 1, &o) == 0);
    CHECK(orden(&m, 0, 16, 0, 1, &o) == 1 && o == CKL_CMD_SELECT_UP);
    CHECK(orden(&m, 0, 16, 2, 1, &o) == 1 && o == CKL_CMD_SELECT_DOWN);
    CHECK(orden(&m, 0, 13, 1, 1, &o) == 1 && o == CKL_CMD_BACK && orden(&m, 0, 13, 0, 1, &o) == 0);
    CHECK(orden(&m, 0, 78, 1, 1, &o) == 0 && orden(&m, 0, 78, 3, 1, &o) == 1 && o == CKL_CMD_HOME);
}

int main(void)
{
    test_saludo_y_avisos();
    test_saludo_cambiado();
    test_errores();
    test_carplay();
    printf("%d comprobaciones bien, %d mal\n", g_pass, g_fail);
    return g_fail != 0;
}
