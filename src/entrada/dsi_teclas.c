/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - dsi_teclas: ver dsi_teclas.h */
#include "dsi_teclas.h"
#include "../carlink/ckl_proto.h"

enum { M_INIT = 0, M_ANNOUNCE = 1, M_SET_FEATURE = 2, M_CALL = 6, M_ALIVE = 7, M_EXIT = 8, M_DROP = 10,
       M_STUB_FAILED = 11, M_CREATE_RRSTUB = 12, M_RRSTUB_CREATED = 13, M_PING = 14, M_REJECT = 17 };
enum { L_ASYNC_EXCEPTION = 0, L_NOTIF_LISTA = 12, L_NOTIF_UNO = 13, L_ENCODER = 19, L_TECLA = 21 };
enum { ATR_TECLA = 1, ATR_ENCODER = 2 };
#define REVISION      5          /* aceptada en el coche (ronda 14); con la 4 el RCC cierra la conexion (ronda 13) */
#define EPOCA         1
#define PROXY         1u
#define STUB_RESP     0x1001u
#define MAX_CLICS     10         /* tope de ordenes por aviso */

const dsit_servicio DSIT_TECLADO = {
    { 0xbe,0xff,0x9a,0x63,0xa8,0xc2,0x50,0x3f,0x89,0x09,0xdd,0x71,0x57,0xfd,0xa6,0xdc },
    { 0x5f,0xf7,0x91,0x8a,0xab,0xb4,0x54,0x5e,0x96,0x61,0xbd,0xbe,0xef,0x14,0x2e,0xd1 }, L_NOTIF_UNO, 2, { ATR_TECLA, ATR_ENCODER, 0, 0 } };
const dsit_servicio DSIT_COCHE = {
    { 0xb4,0x2d,0xba,0xdf,0xa9,0xfa,0x56,0x90,0xa9,0x89,0xec,0xb9,0x09,0xb1,0x85,0x55 },
    { 0xbe,0x2f,0x07,0x09,0x0d,0x19,0x56,0x02,0x8c,0x96,0x36,0x66,0x4d,0xb9,0xba,0xa5 }, 6, 1, { 6, 0, 0, 0 } };

/* --- escribir y leer en big-endian --- */
typedef struct { uint8_t b[64]; unsigned n; } msj;
static void p8(msj *m, unsigned v)  { m->b[m->n++] = (uint8_t)v; }
static void p16(msj *m, unsigned v) { p8(m, v >> 8); p8(m, v); }
static void p32(msj *m, uint32_t v) { p16(m, v >> 16); p16(m, v & 0xffff); }
static void puuid(msj *m, const uint8_t *u) { int i; for (i = 0; i < 16; i++) p8(m, u[i]); }
static unsigned l16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }
static uint32_t l32(const uint8_t *p) { return (uint32_t)l16(p) << 16 | l16(p + 2); }

static int falla(dsit *d, const char *por) { d->estado = DSIT_ERROR; d->error = por; return -1; }

static void abre(msj *m, unsigned tipo) { m->n = 0; p32(m, 0); p8(m, tipo); }

/* pone la longitud y lo manda todo de una vez */
static int manda(dsit *d, msj *m)
{
    unsigned l = m->n - 4;
    m->b[2] = (uint8_t)(l >> 8); m->b[3] = (uint8_t)l;
    if (d->cb.traza) d->cb.traza(d->cb.user, '>', m->b + 4, l);
    return d->cb.envia(d->cb.user, m->b, m->n) ? falla(d, "no se pudo enviar") : 0;
}

static int pide_avisos(dsit *d)
{
    msj m;
    int i;
    if (d->con_lista && d->serv == &DSIT_TECLADO) {
        abre(&m, M_CALL); p16(&m, d->stub); p16(&m, L_NOTIF_LISTA);
        p8(&m, 0);                                            /* la lista existe (no es null) */
        p32(&m, 2); p32(&m, ATR_TECLA); p32(&m, ATR_ENCODER);
        return manda(d, &m);
    }
    for (i = 0; i < d->serv->natr; i++) {
        abre(&m, M_CALL); p16(&m, d->stub); p16(&m, d->serv->met_uno); p32(&m, (uint32_t)d->serv->atr[i]);
        if (manda(d, &m)) return -1;
    }
    return 0;
}

static int pide_servicio(dsit *d)
{
    msj m;
    abre(&m, M_CREATE_RRSTUB);
    p16(&m, (unsigned)d->agente); p16(&m, PROXY);
    puuid(&m, d->serv->uuid);  p32(&m, 0);                    /* instancia 0, la que usa el menu */
    puuid(&m, d->serv->resp); p32(&m, (uint32_t)(0x8000u | (unsigned)d->agente) << 16 | PROXY);
    p16(&m, STUB_RESP);
    d->estado = DSIT_PIDIENDO;
    return manda(d, &m);
}

/* una llamada del RCC a nuestro stub: updateKey(panel, tecla, estado, validez), updateEncoder(panel, mando, clics, validez) */
static int llamada(dsit *d, const uint8_t *p, unsigned n)
{
    dsit_evento e;
    unsigned met;
    if (n < 4 || l16(p) != STUB_RESP) return 0;
    met = l16(p + 2); p += 4; n -= 4;
    if (met == L_ASYNC_EXCEPTION) return falla(d, "el servicio contesta con un error (asyncException)");
    d->avisos++;
    if (d->serv != &DSIT_TECLADO) { if (d->cb.aviso) d->cb.aviso(d->cb.user, met, p, n); return 0; }
    if ((met != L_TECLA && met != L_ENCODER) || n < 16) return 0;
    e.giro    = met == L_ENCODER;
    e.panel   = (int)l32(p);
    e.tecla   = (int)l32(p + 4);
    e.valor   = (int)l32(p + 8);
    e.validez = (int)l32(p + (n / 4 - 1) * 4);                /* siempre es el ultimo */
    e.inicial = (e.validez & 0x80) != 0;
    d->cb.evento(d->cb.user, &e);
    return 0;
}

static int mensaje(dsit *d, const uint8_t *p, unsigned n)
{
    msj m;
    if (d->cb.traza) d->cb.traza(d->cb.user, '<', p, n);
    switch (p[0]) {
    case M_ANNOUNCE:
        if (d->estado != DSIT_SALUDANDO) return 0;
        abre(&m, M_SET_FEATURE); p8(&m, 1);
        if (manda(d, &m)) return -1;
        d->estado = DSIT_SALUDADO;
        return d->meta >= DSIT_HASTA_SERVICIO ? pide_servicio(d) : 0;
    case M_RRSTUB_CREATED:
        if (d->estado != DSIT_PIDIENDO || n < 5 || l16(p + 1) != PROXY) return 0;
        d->stub = l16(p + 3);
        abre(&m, M_ALIVE); p16(&m, d->stub);
        if (manda(d, &m)) return -1;
        d->estado = DSIT_CON_SERVICIO;
        if (d->meta < DSIT_HASTA_AVISOS) return 0;
        if (pide_avisos(d)) return -1;
        d->estado = DSIT_ESCUCHANDO;
        return 0;
    case M_CALL:        return llamada(d, p + 1, n - 1);
    case M_PING:        abre(&m, M_PING); return manda(d, &m);
    case M_STUB_FAILED: return falla(d, "el RCC no da el servicio (STUB_FAILED)");
    case M_REJECT:      return falla(d, "el RCC rechaza la conexion (REJECT)");
    case M_DROP:        return falla(d, "el RCC descarta la conexion (DROP)");
    case M_EXIT:        return falla(d, "el RCC se despide (EXIT)");
    default:            return 0;                             /* p. ej. PROXY_ALIVE de nuestro stub */
    }
}

void dsit_inicia(dsit *d, const dsit_cb *cb, int agente, dsit_meta meta, int con_lista)
{
    d->cb = *cb; d->serv = &DSIT_TECLADO; d->agente = agente; d->meta = meta; d->con_lista = con_lista;
    d->revision = REVISION; d->epoca = EPOCA;
    d->estado = DSIT_PARADO; d->stub = 0; d->error = 0; d->avisos = 0; d->lleno = 0;
}

int dsit_empieza(dsit *d)
{
    msj m;
    abre(&m, M_INIT); p8(&m, (unsigned)d->revision); p16(&m, (unsigned)d->agente); p16(&m, (unsigned)d->epoca);
    d->estado = DSIT_SALUDANDO;
    return manda(d, &m);
}

int dsit_recibe(dsit *d, const uint8_t *b, unsigned n)
{
    unsigned i;
    if (d->estado == DSIT_ERROR) return -1;
    for (i = 0; i < n; i++) {
        uint32_t l;
        d->buf[d->lleno++] = b[i];
        if (d->lleno < 4) continue;
        l = l32(d->buf);
        if (l > sizeof d->buf - 4) return falla(d, "trama demasiado larga");
        if (d->lleno < 4 + l) continue;
        d->lleno = 0;
        if (l && mensaje(d, d->buf + 4, l)) return -1;
    }
    return 0;
}

const char *dsit_nombre_tecla(int t)
{
    switch (t) {
    case DSIT_T_RULETA:  return "RULETA";
    case DSIT_T_VOLUMEN: return "VOLUMEN";
    case DSIT_T_TUN:     return "TUN";
    case DSIT_T_BACK:    return "BACK";
    case DSIT_T_MENU:    return "MENU";
    case DSIT_T_PREV:    return "ANTERIOR";
    case DSIT_T_NEXT:    return "SIGUIENTE";
    case 8: case 9: case 11: case 12: return "ESQUINA";
    default:             return "?";
    }
}

int dsit_a_carplay(dsit_mapa *m, const dsit_evento *e, uint32_t *orden)
{
    int v = e->valor;
    if (e->inicial) return 0;
    if (e->giro) {
        if (e->tecla != DSIT_T_RULETA || !v) return 0;        /* el volumen lo sigue llevando Audi */
        *orden = v > 0 ? CKL_CMD_RIGHT : CKL_CMD_LEFT;
        if (v > MAX_CLICS || v < -MAX_CLICS) return MAX_CLICS;
        return v > 0 ? v : -v;
    }
    switch (e->tecla) {
    case DSIT_T_RULETA:
        if ((v == DSIT_PULSADA || v == DSIT_DOBLE) && !m->pulsada) { m->pulsada = 1; *orden = CKL_CMD_SELECT_DOWN; return 1; }
        if (v == DSIT_SOLTADA && m->pulsada)                       { m->pulsada = 0; *orden = CKL_CMD_SELECT_UP;   return 1; }
        return 0;
    case DSIT_T_BACK: *orden = CKL_CMD_BACK; return v == DSIT_PULSADA || v == DSIT_DOBLE;
    case DSIT_T_MENU: *orden = CKL_CMD_HOME; return v == DSIT_LARGA;
    default: return 0;
    }
}
