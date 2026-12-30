/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - prueba de lockdown sobre el multiplexor (ld_exchange) en PC,
 * con un iPhone de mentira que responde a QueryType. */
#include "usbmux.h"
#include "lockdown.h"
#include "ld_io.h"
#include <stdio.h>
#include <string.h>

static int fallos = 0;
#define OK(c, m) do { if (c) printf("  ok   %s\n", m); else { printf("  FALLO %s\n", m); fallos++; } } while (0)

static unsigned g16(const unsigned char *p){return (p[0]<<8)|p[1];}
static unsigned g32(const unsigned char *p){return (p[0]<<24)|(p[1]<<16)|(p[2]<<8)|p[3];}

static const char RESP[] =
    "<?xml version=\"1.0\"?><plist version=\"1.0\"><dict>"
    "<key>Request</key><string>QueryType</string>"
    "<key>Type</key><string>com.apple.mobile.lockdown</string>"
    "</dict></plist>";

struct peer {
    unsigned char q[200000]; unsigned qh, qt;
    long long clock; unsigned mseq, pseq, our_port, dport;
};
static void enq(struct peer *p, const unsigned char *b, unsigned n){ memcpy(p->q+p->qt,b,n); p->qt+=n; }
static void peer_tcp(struct peer *p, unsigned flags, const unsigned char *pl, unsigned n)
{
    unsigned char seg[20+4096], f[16+20+4096];
    unsigned sl = mux_tcp_seg_build(p->dport, p->our_port, p->pseq, 0, flags, 512, pl, n, seg);
    unsigned fl = mux_frame_build(MUX_TCP_PROTO, p->mseq++, 0, seg, sl, f);
    enq(p, f, fl);
}
static int pw(void *ctx, const unsigned char *d, unsigned n)
{
    struct peer *p = ctx;
    unsigned proto = g32(d), len = g32(d+4);
    if (proto == 0 && n == 20) { unsigned char v[20]; memset(v,0,20); v[7]=20; v[11]=2; enq(p,v,20); return 0; }
    if (proto == 2) return 0;
    if (proto == MUX_TCP_PROTO && len >= 16+20) {
        const unsigned char *t = d + 16;
        unsigned flags = t[13], hl = (t[12]>>4)*4u, payn = n - 16 - hl;
        p->our_port = g16(t);
        if (flags & TCP_SYN) { p->pseq = 100; peer_tcp(p, TCP_SYN|TCP_ACK, NULL, 0); p->pseq = 101; }
        else if (payn > 0) {
            /* nos llegó [len][xml] de lockdown: respondemos con RESP enmarcado igual */
            unsigned char out[4 + sizeof(RESP)];
            unsigned rl = (unsigned)strlen(RESP);
            out[0]=rl>>24; out[1]=rl>>16; out[2]=rl>>8; out[3]=rl;
            memcpy(out+4, RESP, rl);
            peer_tcp(p, TCP_ACK, out, 4+rl);
            p->pseq += 4+rl;
        }
        return 0;
    }
    return 0;
}
static int pr(void *ctx, unsigned char *buf, unsigned cap, unsigned ms, unsigned *got)
{
    struct peer *p = ctx; unsigned avail = p->qt - p->qh, k;
    if (!avail) { p->clock += ms; *got = 0; return 0; }
    k = avail < cap ? avail : cap; memcpy(buf, p->q+p->qh, k); p->qh += k; p->clock += 1; *got = k; return 0;
}
static long long pnow(void *ctx){ return ((struct peer*)ctx)->clock; }

int main(void)
{
    static struct peer p;
    mux_io io; mux *m; mux_tcp *c; plist *req, *resp = NULL;
    printf("== lockdown sobre usbmux (ld_exchange) ==\n");
    memset(&p, 0, sizeof p);
    io.write=pw; io.read=pr; io.now_ms=pnow; io.ctx=&p;
    m = mux_new(&io);
    OK(m && mux_handshake(m, 5000) == 0, "handshake");
    c = mux_tcp_open(m, 62078, 5000);
    OK(c != NULL, "conexion a lockdown 62078");

    req = ld_query_type(NULL);
    OK(ld_exchange(c, req, &resp, 5000) == 0, "ld_exchange QueryType");
    OK(resp && ld_error(resp) == NULL, "respuesta sin error");
    OK(resp && ld_request(resp) && strcmp(ld_request(resp), "QueryType") == 0, "Request=QueryType");
    {
        const char *ty = resp ? pl_as_string(pl_dict_get(resp, "Type")) : NULL;
        OK(ty && strcmp(ty, "com.apple.mobile.lockdown") == 0, "Type=com.apple.mobile.lockdown");
    }
    pl_free(req); pl_free(resp); mux_tcp_close(c); mux_free(m);

    printf("\n%s (%d fallos)\n", fallos ? "HAY FALLOS" : "TODO OK", fallos);
    return fallos ? 1 : 0;
}
