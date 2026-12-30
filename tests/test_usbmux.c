/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - prueba de usbmux en PC con un iPhone de mentira.
 * Comprueba el framing exacto y el saludo + conexión TCP + eco. */
#include "usbmux.h"
#include <stdio.h>
#include <string.h>

static int fallos = 0;
#define OK(c, m) do { if (c) printf("  ok   %s\n", m); else { printf("  FALLO %s\n", m); fallos++; } } while (0)

/* ---------- iPhone de mentira: implementa mux_io ---------- */
static void p32(unsigned char *p, unsigned v){p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v;}
static void p16(unsigned char *p, unsigned v){p[0]=v>>8;p[1]=v;}
static unsigned g32(const unsigned char *p){return (p[0]<<24)|(p[1]<<16)|(p[2]<<8)|p[3];}
static unsigned g16(const unsigned char *p){return (p[0]<<8)|p[1];}

struct peer {
    unsigned char q[200000];   /* cola hacia nuestro mux */
    unsigned qh, qt;
    long long clock;
    unsigned mseq;             /* seq del mux del iPhone */
    unsigned pseq;             /* seq del TCP del iPhone */
    unsigned our_port;         /* nuestro sport, aprendido del SYN */
    unsigned dport;            /* puerto destino (p.ej. 62078) */
    int saw_version, saw_setup, saw_syn;
};

static void enq(struct peer *p, const unsigned char *b, unsigned n)
{ memcpy(p->q + p->qt, b, n); p->qt += n; }

/* envuelve un segmento TCP en un frame mux y lo encola */
static void peer_tcp(struct peer *p, unsigned flags, const unsigned char *pl, unsigned n)
{
    unsigned char seg[20 + 256], f[16 + 20 + 256];
    unsigned sl = mux_tcp_seg_build(p->dport, p->our_port, p->pseq, 0, flags, 512, pl, n, seg);
    unsigned fl = mux_frame_build(MUX_TCP_PROTO, p->mseq++, 0, seg, sl, f);
    enq(p, f, fl);
}

static int pw(void *ctx, const unsigned char *d, unsigned n)
{
    struct peer *p = ctx;
    unsigned proto = g32(d), len = g32(d + 4);
    if (proto == 0 && n == 20) {                 /* saludo de versión */
        unsigned char v[20]; memset(v, 0, 20); p32(v + 4, 20); p32(v + 8, 2);
        enq(p, v, 20); p->saw_version = 1; return 0;
    }
    if (proto == 2) { p->saw_setup = 1; return 0; }   /* setup */
    if (proto == MUX_TCP_PROTO && len >= 16 + 20) {
        const unsigned char *t = d + 16;
        unsigned flags = t[13], payn = n - 16 - ((t[12] >> 4) * 4u);
        p->our_port = g16(t);                    /* nuestro sport */
        if (flags & TCP_SYN) {                   /* SYN -> SYN|ACK */
            p->saw_syn = 1; p->pseq = 100;
            peer_tcp(p, TCP_SYN | TCP_ACK, NULL, 0);
            p->pseq = 101;                       /* el SYN consume 1 */
        } else if (payn > 0) {                   /* datos -> los devolvemos (eco) */
            peer_tcp(p, TCP_ACK, t + ((t[12] >> 4) * 4u), payn);
            p->pseq += payn;
        }
        return 0;
    }
    return 0;
}

static int pr(void *ctx, unsigned char *buf, unsigned cap, unsigned ms, unsigned *got)
{
    struct peer *p = ctx;
    unsigned avail = p->qt - p->qh, k;
    if (avail == 0) { p->clock += ms; *got = 0; return 0; }   /* nada: pasa el tiempo */
    k = avail < cap ? avail : cap;
    memcpy(buf, p->q + p->qh, k); p->qh += k; p->clock += 1; *got = k;
    return 0;
}

static long long pnow(void *ctx) { return ((struct peer *)ctx)->clock; }

int main(void)
{
    printf("== usbmux framing ==\n");
    {
        unsigned char f[64]; unsigned n;
        unsigned char pl[3] = {0xaa, 0xbb, 0xcc};
        n = mux_frame_build(6, 0x1234, 0x5678, pl, 3, f);
        OK(n == 19, "frame: longitud 16+3");
        OK(g32(f) == 6 && g32(f + 4) == 19, "frame: protocolo y length");
        OK(g32(f + 8) == 0xfeedfaceu, "frame: magic 0xfeedface");
        OK(g16(f + 12) == 0x1234 && g16(f + 14) == 0x5678, "frame: seq y ack 16-bit");
        OK(f[16]==0xaa && f[18]==0xcc, "frame: payload");
    }
    {
        unsigned char t[64]; unsigned n;
        n = mux_tcp_seg_build(0xf001, 62078, 1, 101, TCP_ACK, 512, NULL, 0, t);
        OK(n == 20, "tcp: cabecera de 20 bytes");
        OK(g16(t)==0xf001 && g16(t+2)==62078, "tcp: puertos");
        OK(g32(t+4)==1 && g32(t+8)==101, "tcp: seq y ack");
        OK(t[12]==0x50, "tcp: data offset 0x50");
        OK(t[13]==TCP_ACK && g16(t+14)==512, "tcp: flags y ventana");
    }

    printf("== usbmux saludo + conexion + eco (iPhone de mentira) ==\n");
    {
        static struct peer p;
        mux_io io;
        mux *m;
        mux_tcp *c;
        unsigned char buf[32];
        int r;
        memset(&p, 0, sizeof p);
        io.write = pw; io.read = pr; io.now_ms = pnow; io.ctx = &p;
        m = mux_new(&io);
        OK(m != NULL, "mux_new");
        OK(mux_handshake(m, 5000) == 0, "handshake version 2");
        OK(p.saw_version && p.saw_setup, "el iPhone vio version + setup");

        c = mux_tcp_open(m, 62078, 5000);
        OK(c != NULL, "conexion TCP a lockdown (62078)");
        OK(p.saw_syn, "el iPhone vio el SYN");

        r = mux_tcp_write(c, (const unsigned char *)"HOLA", 4);
        OK(r == 0, "escritura TCP");
        r = mux_tcp_read(c, buf, 4, 5000);
        OK(r == 0 && memcmp(buf, "HOLA", 4) == 0, "eco recibido por TCP");

        mux_tcp_close(c);
        OK(mux_tcp_is_closed(c), "cierre");
        mux_free(m);
    }

    printf("\n%s (%d fallos)\n", fallos ? "HAY FALLOS" : "TODO OK", fallos);
    return fallos ? 1 : 0;
}
