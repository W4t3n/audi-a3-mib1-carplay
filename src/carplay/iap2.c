/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - iap2.c  (ver iap2.h)
 * Implementación propia; protocolo de nbt-android-auto (cp_iap2.c,
 * GPL-3.0-only, (C) 2026 Valentin Radu) y xcertplay. */
#include "iap2.h"

#ifdef MIB1_MMI
#include "mini_libc.h"
#else
#include <stdlib.h>
#include <string.h>
#endif

#define INCAP   140000u
#define CSMCAP  70000u

struct iap2 {
    iap2_io io;
    iap2_on_msg on_msg;
    void *user;
    unsigned char in[INCAP];
    unsigned inn;
    unsigned sent_seq, last_rx, synced, failed;
    unsigned peer_window, peer_maxlen;
    unsigned char csm[CSMCAP];     /* reensamblado de la sesión de control */
    unsigned csmn;
    unsigned char frame[70000];
};

static void put16(unsigned char *p, unsigned v){ p[0]=(unsigned char)(v>>8); p[1]=(unsigned char)v; }
static unsigned get16(const unsigned char *p){ return ((unsigned)p[0]<<8)|p[1]; }

unsigned char iap2_csum(const unsigned char *b, unsigned n)
{
    unsigned s = 0, i;
    for (i = 0; i < n; i++) s += b[i];
    return (unsigned char)(0x100 - (s & 0xff));
}

unsigned iap2_link_build(unsigned control, unsigned seq, unsigned ack, unsigned session,
                         const unsigned char *p, unsigned n, unsigned char *out)
{
    unsigned len = 9 + (n ? n + 1 : 0);
    out[0] = 0xff; out[1] = 0x5a;
    put16(out + 2, len);
    out[4] = (unsigned char)control;
    out[5] = (unsigned char)seq;
    out[6] = (unsigned char)ack;
    out[7] = (unsigned char)session;
    out[8] = iap2_csum(out, 8);
    if (n) { memcpy(out + 9, p, n); out[9 + n] = iap2_csum(p, n); }
    return len;
}

unsigned iap2_csm_build(unsigned id, const unsigned char *params, unsigned n, unsigned char *out)
{
    out[0] = 0x40; out[1] = 0x40;
    put16(out + 2, n + 6);
    put16(out + 4, id);
    if (n) memcpy(out + 6, params, n);
    return n + 6;
}

unsigned iap2_prm(unsigned char *b, unsigned at, unsigned id, const void *data, unsigned n)
{
    put16(b + at, n + 4);
    put16(b + at + 2, id);
    if (n) memcpy(b + at + 4, data, n);
    return at + 4 + n;
}
unsigned iap2_prm_str(unsigned char *b, unsigned at, unsigned id, const char *s)
{ return iap2_prm(b, at, id, s, (unsigned)strlen(s) + 1); }
unsigned iap2_prm_u8(unsigned char *b, unsigned at, unsigned id, unsigned v)
{ unsigned char x = (unsigned char)v; return iap2_prm(b, at, id, &x, 1); }
unsigned iap2_prm_u16(unsigned char *b, unsigned at, unsigned id, unsigned v)
{ unsigned char x[2]; put16(x, v); return iap2_prm(b, at, id, x, 2); }
unsigned iap2_prm_u16s(unsigned char *b, unsigned at, unsigned id, const unsigned short *v, unsigned count)
{
    unsigned char x[256]; unsigned i;
    if (count > 128) count = 128;
    for (i = 0; i < count; i++) put16(x + 2 * i, v[i]);
    return iap2_prm(b, at, id, x, 2 * count);
}

const unsigned char *iap2_prm_find(const unsigned char *p, unsigned n, unsigned id, unsigned *len)
{
    unsigned at = 0;
    while (at + 4 <= n) {
        unsigned l = get16(p + at), i = get16(p + at + 2);
        if (l < 4 || at + l > n) return NULL;
        if (i == id) { *len = l - 4; return p + at + 4; }
        at += l;
    }
    return NULL;
}

iap2 *iap2_new(const iap2_io *io, iap2_on_msg cb, void *user)
{
    iap2 *l = (iap2 *)malloc(sizeof(*l));
    if (!l) return NULL;
    memset(l, 0, sizeof(*l));
    l->io = *io; l->on_msg = cb; l->user = user;
    l->peer_window = 4; l->peer_maxlen = 65535;
    l->sent_seq = 99;        /* secuencia inicial, como la referencia */
    return l;
}
void iap2_free(iap2 *l) { free(l); }
int iap2_synced(const iap2 *l) { return l && l->synced && !l->failed; }

static long long now(iap2 *l) { return l->io.now_ms(l->io.ctx); }

static int link_send(iap2 *l, unsigned control, unsigned seq, unsigned session,
                     const unsigned char *p, unsigned n)
{
    unsigned len = iap2_link_build(control, seq, l->last_rx, session, p, n, l->frame);
    return l->io.write(l->io.ctx, l->frame, len);
}

static int send_syn(iap2 *l)
{
    static const unsigned char wired[19] =
        {1, 4, 0xff, 0xff, 0, 0, 0, 0, 0, 0, 10, 0, 2, 11, 2, 1, 12, 1, 2};
    return link_send(l, 0x80, l->sent_seq, 0, wired, 19);
}

int iap2_start(iap2 *l, unsigned ms)
{
    static const unsigned char marker[6] = {0xff, 0x55, 0x02, 0x00, 0xee, 0x10};
    long long until;
    if (l->io.write(l->io.ctx, marker, 6)) return -1;
    if (send_syn(l)) return -1;
    until = now(l) + ms;
    while (!l->synced && !l->failed && now(l) < until)
        if (iap2_poll(l, 200) < 0) return -1;
    return (l->synced && !l->failed) ? 0 : -1;
}

/* entrega los mensajes de control completos que haya en el buffer de reensamblado */
static void csm_dispatch(iap2 *l)
{
    while (l->csmn >= 4) {
        unsigned mlen = get16(l->csm + 2);
        unsigned id;
        if (mlen < 6 || mlen > CSMCAP) { l->csmn = 0; return; }   /* desincronizado */
        if (l->csmn < mlen) return;
        id = get16(l->csm + 4);
        if (l->on_msg) l->on_msg(l->user, id, l->csm + 6, mlen - 6);
        memmove(l->csm, l->csm + mlen, l->csmn - mlen);
        l->csmn -= mlen;
    }
}

int iap2_poll(iap2 *l, unsigned ms)
{
    long long until = now(l) + ms;
    int did = 0;
    for (;;) {
        unsigned skip = 0, len, control, seq, session, pn;
        const unsigned char *pl;
        unsigned got = 0;
        long long left;

        /* salta hasta un paquete FF 5A; consume el marcador FF 55 .. (6 bytes) */
        while (skip + 1 < l->inn && !(l->in[skip] == 0xff && l->in[skip + 1] == 0x5a)) {
            if (l->in[skip] == 0xff && skip + 6 <= l->inn && l->in[skip + 1] == 0x55) { skip += 6; continue; }
            skip++;
        }
        if (skip) { memmove(l->in, l->in + skip, l->inn - skip); l->inn -= skip; }

        if (l->inn >= 9 && iap2_csum(l->in, 8) == l->in[8]) {
            len = get16(l->in + 2);
            if (len < 9) { memmove(l->in, l->in + 1, --l->inn); continue; }
            if (l->inn >= len) {
                control = l->in[4]; seq = l->in[5]; session = l->in[7];
                pl = l->in + 9; pn = len > 9 ? len - 10 : 0;
                if (len > 9 && iap2_csum(pl, pn) != pl[pn]) {
                    /* checksum de payload malo: lo ignoramos */
                } else if (control & 0x10) {
                    l->failed = 1; return -1;
                } else {
                    if (control & 0x80) {       /* SYN del iPhone: sincroniza y SE LE RESPONDE CON UN ACK */
                        if (pn >= 10) { l->peer_window = pl[1] ? pl[1] : 1; l->peer_maxlen = get16(pl + 2); }
                        l->last_rx = seq; l->synced = 1;
                        link_send(l, 0x40, l->sent_seq, 0, NULL, 0);   /* ACK del SYN (lo que despierta al iPhone) */
                    } else if ((control & 0x40) && session == IAP2_CONTROL && pn) {
                        l->last_rx = seq;
                        if (l->csmn + pn <= CSMCAP) { memcpy(l->csm + l->csmn, pl, pn); l->csmn += pn; }
                        csm_dispatch(l);
                    } else if (pn) {
                        l->last_rx = seq;
                    }
                }
                memmove(l->in, l->in + len, l->inn - len); l->inn -= len;
                did = 1;
                continue;
            }
        } else if (l->inn >= 9) {
            memmove(l->in, l->in + 1, --l->inn);       /* cabecera mala: avanza un byte */
            continue;
        }

        if (did) return 1;
        left = until - now(l);
        if (left <= 0) return 0;
        if (l->io.read(l->io.ctx, l->in + l->inn, (unsigned)(sizeof(l->in) - l->inn),
                       (unsigned)(left > 500 ? 500 : left), &got))
            return -1;
        if (got) l->inn += got;
    }
}

int iap2_send(iap2 *l, unsigned id, const unsigned char *params, unsigned n)
{
    unsigned char msg[CSMCAP];
    unsigned mlen, off = 0, chunk;
    if (!l || l->failed || n + 6 > CSMCAP) return -1;
    mlen = iap2_csm_build(id, params, n, msg);
    chunk = l->peer_maxlen > 10 ? l->peer_maxlen - 10 : 1000;
    while (off < mlen) {
        unsigned k = mlen - off < chunk ? mlen - off : chunk;
        l->sent_seq = (l->sent_seq + 1) & 0xff;
        if (link_send(l, 0x40, l->sent_seq, IAP2_CONTROL, msg + off, k)) return -1;
        off += k;
    }
    return 0;
}
