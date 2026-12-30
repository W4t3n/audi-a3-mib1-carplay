/* SPDX-License-Identifier: GPL-3.0-or-later -- ver mux_apple.h */
#include <string.h>
#include <stdio.h>
#include "mux_apple.h"
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

#define P_VERSION 0u
#define P_CONTROL 1u
#define P_SETUP   2u
#define P_TCP     6u
#define FIN 0x01
#define SYN 0x02
#define RST 0x04
#define ACK 0x10
#define VENTANA (32u * 1024)          /* siempre cabe en dat[] */
#define CARGA   3000u                 /* datos por paquete nuestro: un solo envio USB */

static void p32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static void p16(u8 *p, u32 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static u32 r32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }
static u32 r16(const u8 *p) { return ((u32)p[0] << 8) | p[1]; }
static void nota(mux_t *m, const char *f, int a, int b)
{
    char t[128];
    if (!m->cb.nota) return;
    snprintf(t, sizeof t, f, a, b);
    m->cb.nota(t);
}

static int paquete(mux_t *m, u32 proto, const u8 *cab, unsigned nc, const u8 *d, unsigned n)
{
    u8 b[16 + 20 + CARGA + 8];
    unsigned c = m->version >= 2 ? 16 : 8;
    if (nc + n > sizeof b - 16) return -1;
    p32(b, proto); p32(b + 4, c + nc + n);
    if (c == 16) {
        if (proto == P_SETUP) { m->tx = 0; m->rx = 0xffff; }
        p32(b + 8, 0xfeedfaceu); p16(b + 12, m->tx); p16(b + 14, m->rx);
        m->tx++;
    }
    if (nc) memcpy(b + c, cab, nc);
    if (n) memcpy(b + c + nc, d, n);
    if (m->cb.escribe(m->cb.yo, b, c + nc + n)) { m->roto = 1; return -1; }
    return 0;
}

static int tcp(mux_t *m, u32 mio, u32 suyo, u32 seq, u32 ack, int que, const u8 *d, unsigned n)
{
    u8 h[20];
    memset(h, 0, sizeof h);
    p16(h, mio); p16(h + 2, suyo); p32(h + 4, seq); p32(h + 8, ack);
    h[12] = 0x50; h[13] = (u8)que; p16(h + 14, VENTANA >> 8);
    return paquete(m, P_TCP, h, 20, d, n);
}
static int responde(mux_t *m, int que) { return tcp(m, m->mio, m->suyo, m->seq, m->ack, que, NULL, 0); }

static void llega_tcp(mux_t *m, const u8 *p, unsigned n)
{
    u32 mio, suyo, seq, ack, sobra;
    int que;
    unsigned h, k;
    if (n < 20) return;
    suyo = r16(p); mio = r16(p + 2); seq = r32(p + 4); ack = r32(p + 8); h = (unsigned)(p[12] >> 4) * 4; que = p[13];
    if (h < 20 || h > n) return;
    k = n - h;
    if (m->estado == MUX_CERRADA || mio != m->mio || suyo != m->suyo) {
        if (!(que & RST)) tcp(m, mio, suyo, 0, seq, RST, NULL, 0);
        return;
    }
    m->su_ack = ack; m->su_ventana = r16(p + 14) << 8;
    if (m->estado == MUX_LLAMANDO) {
        if ((que & (SYN | ACK)) == (SYN | ACK)) { m->seq++; m->ack = seq + 1; m->estado = MUX_ABIERTA; responde(m, ACK); }
        else { m->rechazada = 1; m->estado = MUX_CERRADA; }
        return;
    }
    if (que & RST) { m->estado = MUX_CERRADA; return; }
    if (k) {
        sobra = m->ack - seq;                    /* bytes ya recibidos (repeticion) */
        if (sobra <= k && m->ndat + (k - sobra) <= sizeof m->dat) {
            memcpy(m->dat + m->ndat, p + h + sobra, k - sobra);
            m->ndat += k - sobra; m->ack += k - sobra;
        } else if (sobra > k && sobra < 0x80000000u) k = 0;               /* todo repetido */
        else nota(m, "GESTION: datos fuera de orden (%d bytes), se piden otra vez\n", (int)k, 0);
        responde(m, ACK);
    }
    if ((que & FIN) && seq + (n - h) == m->ack) { m->ack++; responde(m, ACK); m->estado = MUX_CERRADA; }
}

/* lee lo que haya (espera como mucho ms) y reparte los paquetes completos */
static int bombea(mux_t *m, int ms)
{
    int r;
    u32 proto, l, c;
    if (m->roto) return -1;
    if (m->nent >= sizeof m->ent) { m->roto = 1; return -1; }
    r = m->cb.lee(m->cb.yo, m->ent + m->nent, sizeof m->ent - m->nent, ms);
    if (r < 0) { m->roto = 1; return -1; }
    m->nent += (unsigned)r;
    while (m->nent >= 8) {
        proto = r32(m->ent); l = r32(m->ent + 4); c = m->version >= 2 ? 16 : 8;
        if (l < c || l > sizeof m->ent || proto > 16) {
            nota(m, "GESTION: cabecera rara (%d, %d)\n", (int)proto, (int)l);
            m->nent = 0;
            break;
        }
        if (m->nent < l) break;
        if (c == 16) m->rx = (u16)r16(m->ent + 14);      /* lo mismo que hace usbmuxd */
        if (proto == P_VERSION && l >= c + 12) {
            m->version = (int)r32(m->ent + c);
            nota(m, "GESTION: el iPhone contesta, version %d.%d\n", m->version, (int)r32(m->ent + c + 4));
            if (m->version >= 2) paquete(m, P_SETUP, (const u8 *)"\x07", 1, NULL, 0);
        } else if (proto == P_TCP) llega_tcp(m, m->ent + c, l - c);
        else if (proto == P_CONTROL && l > c) nota(m, "GESTION: aviso del iPhone, tipo %d, %d bytes\n", m->ent[c], (int)(l - c));
        memmove(m->ent, m->ent + l, m->nent - l);
        m->nent -= l;
        if (m->roto) return -1;
    }
    return r;
}

void mux_prepara(mux_t *m, const mux_cb *cb)
{
    memset(m, 0, sizeof *m);
    memcpy(&m->cb, cb, sizeof *cb);
    m->puerto_sig = 1;
}

int mux_saluda(mux_t *m, int ms)
{
    u8 v[12];
    u32 t0 = m->cb.ahora();
    memset(v, 0, sizeof v);
    v[3] = 2;
    if (paquete(m, P_VERSION, v, 12, NULL, 0)) return -1;
    while (!m->version) {
        if (bombea(m, 20) < 0) return -1;
        if (m->cb.ahora() - t0 > (u32)ms) return 0;
    }
    return m->roto ? -1 : 1;
}

void mux_supon(mux_t *m)
{
    m->version = 2;
    m->puerto_sig = (u16)(m->cb.ahora() | 0x4000u);      /* que no coincida con una conexion de antes */
    paquete(m, P_SETUP, (const u8 *)"\x07", 1, NULL, 0);
}

int mux_llama(mux_t *m, uint16_t puerto, int ms)
{
    u32 t0 = m->cb.ahora();
    if (m->roto) return -1;
    mux_cuelga(m);
    m->mio = m->puerto_sig++; if (!m->puerto_sig) m->puerto_sig = 1;
    m->suyo = puerto; m->seq = m->ack = m->su_ack = m->su_ventana = 0; m->rechazada = 0; m->ndat = 0;
    m->estado = MUX_LLAMANDO;
    if (responde(m, SYN)) return -1;
    while (m->estado == MUX_LLAMANDO) {
        if (bombea(m, 20) < 0) return -1;
        if (m->cb.ahora() - t0 > (u32)ms) { mux_cuelga(m); return 0; }
    }
    return m->estado == MUX_ABIERTA;
}

int mux_manda(mux_t *m, const uint8_t *d, unsigned n)
{
    u32 t0 = m->cb.ahora(), k, hueco;
    while (n) {
        if (m->estado != MUX_ABIERTA || m->roto) return -1;
        hueco = m->su_ventana - (m->seq - m->su_ack);
        if (hueco > 0x80000000u) hueco = 0;
        k = n > CARGA ? CARGA : n;
        if (k > hueco) k = hueco;
        if (!k) {
            if (bombea(m, 10) < 0 || m->cb.ahora() - t0 > 10000) return -1;
            continue;
        }
        if (((16 + 20 + k) & 511) == 0) k--;              /* multiplo justo de 512: haria falta un envio vacio detras */
        if (!k) { if (bombea(m, 10) < 0) return -1; continue; }
        if (tcp(m, m->mio, m->suyo, m->seq, m->ack, ACK, d, k)) return -1;
        m->seq += k; d += k; n -= k;
    }
    return 0;
}

int mux_recibe(mux_t *m, uint8_t *d, unsigned n, int ms)
{
    u32 t0 = m->cb.ahora();
    while (!m->ndat) {
        if (m->estado != MUX_ABIERTA) return -1;
        if (bombea(m, ms > 20 ? 20 : ms) < 0) return -1;
        if (!m->ndat && m->cb.ahora() - t0 >= (u32)ms) return m->estado == MUX_ABIERTA ? 0 : -1;
    }
    if (n > m->ndat) n = m->ndat;
    memcpy(d, m->dat, n);
    memmove(m->dat, m->dat + n, m->ndat - n);
    m->ndat -= n;
    return (int)n;
}

int mux_atiende(mux_t *m) { return bombea(m, 0) < 0 ? -1 : 0; }

void mux_cuelga(mux_t *m)
{
    if (m->estado != MUX_CERRADA && !m->roto) responde(m, RST);
    m->estado = MUX_CERRADA;
    m->ndat = 0;
}
