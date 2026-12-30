/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - usbmux.c  (ver usbmux.h)
 * Implementación propia; protocolo de nbt-android-auto (cp_lockdown.c,
 * GPL-3.0-only, (C) 2026 Valentin Radu) y LIVI / xcertplay. */
#include "usbmux.h"

#ifdef MIB1_MMI
#include "mini_libc.h"
#else
#include <stdlib.h>
#include <string.h>
#endif

#define RXCAP   70000u
#define DATACAP 65536u
#define NCONN   3

struct mux_tcp {
    mux *m;
    unsigned sport, dport;
    unsigned tseq, tack;
    int connected, closed;       /* closed: 0 abierto, 1 FIN, 2 reset/fallo */
    unsigned char data[DATACAP];
    unsigned datan;
    int used;
};

struct mux {
    mux_io io;
    unsigned char rx[RXCAP];
    unsigned rxn;
    unsigned seq, ack, next_port;
    struct mux_tcp conn[NCONN];
};

/* ---- big-endian ---- */
static void put32(unsigned char *p, unsigned v)
{ p[0]=(unsigned char)(v>>24); p[1]=(unsigned char)(v>>16); p[2]=(unsigned char)(v>>8); p[3]=(unsigned char)v; }
static void put16(unsigned char *p, unsigned v)
{ p[0]=(unsigned char)(v>>8); p[1]=(unsigned char)v; }
static unsigned get32(const unsigned char *p)
{ return ((unsigned)p[0]<<24)|((unsigned)p[1]<<16)|((unsigned)p[2]<<8)|p[3]; }
static unsigned get16(const unsigned char *p)
{ return ((unsigned)p[0]<<8)|p[1]; }

unsigned mux_frame_build(unsigned protocol, unsigned seq, unsigned ack,
                         const unsigned char *payload, unsigned n, unsigned char *out)
{
    put32(out, protocol);
    put32(out + 4, MUX_HDR + n);
    put32(out + 8, 0xfeedfaceu);
    put16(out + 12, seq & 0xffff);
    put16(out + 14, ack & 0xffff);
    if (n) memcpy(out + MUX_HDR, payload, n);
    return MUX_HDR + n;
}

unsigned mux_tcp_seg_build(unsigned sport, unsigned dport, unsigned seq, unsigned ack,
                           unsigned flags, unsigned window,
                           const unsigned char *payload, unsigned n, unsigned char *out)
{
    memset(out, 0, MUX_TCP_HDR);
    put16(out, sport);
    put16(out + 2, dport);
    put32(out + 4, seq);
    put32(out + 8, ack);
    out[12] = 0x50;                 /* data offset = 5 palabras */
    out[13] = (unsigned char)flags;
    put16(out + 14, window);
    if (n) memcpy(out + MUX_TCP_HDR, payload, n);
    return MUX_TCP_HDR + n;
}

mux *mux_new(const mux_io *io)
{
    mux *m = (mux *)malloc(sizeof(*m));
    if (!m) return NULL;
    memset(m, 0, sizeof(*m));
    m->io = *io;
    return m;
}

void mux_free(mux *m) { free(m); }

static long long now(mux *m) { return m->io.now_ms(m->io.ctx); }

static int mux_send(mux *m, unsigned protocol, const unsigned char *payload, unsigned n)
{
    unsigned char f[MUX_HDR + 16384];
    unsigned len;
    if (n > 16384) return -1;
    len = mux_frame_build(protocol, m->seq, m->ack, payload, n, f);
    if (m->io.write(m->io.ctx, f, len)) return -1;
    m->seq = (m->seq + 1) & 0xffff;
    return 0;
}

/* Un frame entero en f dentro de ms: 1 = frame, 0 = nada, -1 = fallo. */
static int mux_frame(mux *m, unsigned char *f, unsigned *n, unsigned ms)
{
    const long long until = now(m) + ms;
    unsigned char b[16384];
    for (;;) {
        unsigned got = 0;
        long long left;
        if (m->rxn >= 8) {
            unsigned len = get32(m->rx + 4);
            if (len < 8 || len > RXCAP) return -1;
            if (m->rxn >= len) {
                memcpy(f, m->rx, len);
                *n = len;
                memmove(m->rx, m->rx + len, m->rxn - len);
                m->rxn -= len;
                if (len >= 16) m->ack = get16(f + 12);
                return 1;
            }
        }
        left = until - now(m);
        if (left <= 0) return 0;
        if (m->io.read(m->io.ctx, b, sizeof(b), (unsigned)(left > 1000 ? 1000 : left), &got))
            return -1;
        if (!got) continue;
        if (got > RXCAP - m->rxn) return -1;
        memcpy(m->rx + m->rxn, b, got);
        m->rxn += got;
    }
}

int mux_handshake(mux *m, unsigned ms)
{
    unsigned char v[20];
    unsigned char f[RXCAP];
    unsigned n;
    long long until = now(m) + ms;
    memset(v, 0, sizeof(v));
    put32(v + 4, 20);               /* length */
    put32(v + 8, 2);                /* version 2 */
    if (m->io.write(m->io.ctx, v, 20)) return -1;   /* frame crudo, sin feedface */
    for (;;) {
        int r = mux_frame(m, f, &n, (unsigned)(until - now(m) > 0 ? until - now(m) : 1));
        if (r < 0) return -1;
        if (r == 0) return -1;      /* sin respuesta de versión */
        if (get32(f) == 0 && n == 20) break;
        if (now(m) >= until) return -1;
    }
    v[0] = 7;                        /* setup */
    return mux_send(m, 2, v, 1);
}

static int tcp_send(struct mux_tcp *c, unsigned flags, const unsigned char *payload, unsigned n)
{
    unsigned char t[MUX_TCP_HDR + 16000];
    unsigned len;
    if (n > 16000) return -1;
    len = mux_tcp_seg_build(c->sport, c->dport, c->tseq, c->tack, flags, 512, payload, n, t);
    if (mux_send(c->m, MUX_TCP_PROTO, t, len)) return -1;
    c->tseq += n;
    return 0;
}

/* Procesa un frame y lo entrega a su conexión. 1 = frame, 0 = nada, -1 = fallo. */
static int tcp_poll(mux *m, unsigned ms)
{
    unsigned char f[RXCAP];
    unsigned n, k, hl, flags, port, len;
    const unsigned char *t;
    struct mux_tcp *c = NULL;
    int r = mux_frame(m, f, &n, ms);
    if (r <= 0) return r;
    if (get32(f) != MUX_TCP_PROTO || n < MUX_HDR + MUX_TCP_HDR) return 1;
    t = f + MUX_HDR;
    hl = (unsigned)(t[12] >> 4) * 4u;
    flags = t[13];
    port = get16(t + 2);            /* dport del segmento = nuestro sport */
    for (k = 0; k < NCONN; k++)
        if (m->conn[k].used && m->conn[k].sport == port && !m->conn[k].closed) c = &m->conn[k];
    if (!c || hl < MUX_TCP_HDR || MUX_HDR + hl > n) return 1;
    if (flags & TCP_RST) { c->closed = 2; return 1; }
    if ((flags & (TCP_SYN | TCP_ACK)) == (TCP_SYN | TCP_ACK)) {
        c->tseq += 1;
        c->tack = get32(t + 4) + 1;
        c->connected = 1;
        tcp_send(c, TCP_ACK, NULL, 0);
        return 1;
    }
    len = n - MUX_HDR - hl;
    if (len) {
        if (len > DATACAP - c->datan) { c->closed = 2; return 1; }
        memcpy(c->data + c->datan, t + hl, len);
        c->datan += len;
        c->tack += len;
        tcp_send(c, TCP_ACK, NULL, 0);
    }
    if (flags & TCP_FIN) { c->tack += 1; tcp_send(c, TCP_ACK, NULL, 0); c->closed = 1; }
    return 1;
}

mux_tcp *mux_tcp_open(mux *m, unsigned port, unsigned ms)
{
    struct mux_tcp *c = NULL;
    long long until;
    unsigned k;
    for (k = 0; k < NCONN; k++) if (!m->conn[k].used) { c = &m->conn[k]; break; }
    if (!c) return NULL;
    memset(c, 0, sizeof(*c));
    c->m = m; c->used = 1;
    if (!m->next_port) m->next_port = 0xf001;
    c->sport = m->next_port++;
    c->dport = port;
    if (tcp_send(c, TCP_SYN, NULL, 0)) { c->used = 0; return NULL; }
    until = now(m) + ms;
    while (!c->connected && !c->closed && now(m) < until)
        if (tcp_poll(m, 200) < 0) { c->used = 0; return NULL; }
    if (!c->connected) { c->closed = 2; c->used = 0; return NULL; }
    return c;
}

int mux_tcp_write(mux_tcp *c, const unsigned char *b, unsigned n)
{
    unsigned off = 0;
    if (!c || c->closed) return -1;
    while (off < n) {
        unsigned chunk = n - off > 16000 ? 16000 : n - off;
        if (tcp_send(c, TCP_ACK, b + off, chunk)) return -1;
        off += chunk;
    }
    return 0;
}

int mux_tcp_read(mux_tcp *c, unsigned char *out, unsigned n, unsigned ms)
{
    long long until;
    if (!c) return -1;
    until = now(c->m) + ms;
    while (c->datan < n && !c->closed && now(c->m) < until)
        if (tcp_poll(c->m, 200) < 0) return -1;
    if (c->datan < n) return -1;
    memcpy(out, c->data, n);
    memmove(c->data, c->data + n, c->datan - n);
    c->datan -= n;
    return 0;
}

int mux_tcp_read_some(mux_tcp *c, unsigned char *out, unsigned cap, unsigned ms)
{
    long long until;
    unsigned k;
    if (!c) return -1;
    until = now(c->m) + ms;
    while (c->datan == 0 && !c->closed && now(c->m) < until)
        if (tcp_poll(c->m, 200) < 0) return -1;
    if (c->datan == 0) return c->closed ? -1 : 0;
    k = c->datan < cap ? c->datan : cap;
    memcpy(out, c->data, k);
    memmove(c->data, c->data + k, c->datan - k);
    c->datan -= k;
    return (int)k;
}

void mux_tcp_close(mux_tcp *c)
{
    if (!c) return;
    if (c->connected && !c->closed) tcp_send(c, TCP_FIN | TCP_ACK, NULL, 0);
    c->closed = 1;
    c->used = 0;
}

int mux_tcp_is_closed(const mux_tcp *c) { return !c || c->closed; }
