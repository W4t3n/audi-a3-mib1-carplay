/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - prueba de iAP2 en PC con un iPhone de mentira:
 * framing, y marcador -> SYN -> mensaje de control -> respuesta. */
#include "iap2.h"
#include <stdio.h>
#include <string.h>

static int fallos = 0;
#define OK(c, m) do { if (c) printf("  ok   %s\n", m); else { printf("  FALLO %s\n", m); fallos++; } } while (0)

static unsigned g16(const unsigned char *p){return (p[0]<<8)|p[1];}

struct peer {
    unsigned char q[100000]; unsigned qh, qt;
    long long clock;
    unsigned char in[100000]; unsigned inn;
    int saw_marker, saw_syn;
    unsigned pseq;
};
static void enq(struct peer *p, const unsigned char *b, unsigned n){ memcpy(p->q+p->qt,b,n); p->qt+=n; }

static int pw(void *ctx, const unsigned char *d, unsigned n)
{
    struct peer *p = ctx;
    memcpy(p->in + p->inn, d, n); p->inn += n;
    for (;;) {
        unsigned skip = 0, len, control, session, pn;
        while (skip+1 < p->inn && !(p->in[skip]==0xff && p->in[skip+1]==0x5a)) {
            if (p->in[skip]==0xff && skip+6<=p->inn && p->in[skip+1]==0x55) { p->saw_marker=1; skip+=6; continue; }
            skip++;
        }
        if (skip) { memmove(p->in, p->in+skip, p->inn-skip); p->inn-=skip; }
        if (p->inn < 9) break;
        len = g16(p->in+2);
        if (p->inn < len) break;
        control = p->in[4]; session = p->in[7];
        pn = len > 9 ? len - 10 : 0;
        if (control & 0x80) {                 /* nuestro SYN -> SYN del iPhone */
            static const unsigned char par[19] = {1,4,0xff,0xff,0,0,0,0,0,0,10,0,2,11,2,1,12,1,2};
            unsigned char f[64]; unsigned fl;
            p->saw_syn = 1;
            fl = iap2_link_build(0x80, p->pseq++, p->in[5], 0, par, 19, f);
            enq(p, f, fl);
        } else if ((control & 0x40) && session == IAP2_CONTROL && pn >= 6) {
            /* mensaje de control recibido: respondemos id+1 con un parámetro */
            const unsigned char *csm = p->in + 9;
            unsigned id = g16(csm + 4);
            unsigned char par[64]; unsigned pl2; unsigned char m[128]; unsigned ml;
            unsigned char f[256]; unsigned fl;
            pl2 = iap2_prm_str(par, 0, 0x0000, "pong");
            ml = iap2_csm_build(id + 1, par, pl2, m);
            fl = iap2_link_build(0x40, p->pseq++, p->in[5], IAP2_CONTROL, m, ml, f);
            enq(p, f, fl);
        }
        memmove(p->in, p->in+len, p->inn-len); p->inn-=len;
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

static unsigned got_id;
static char got_str[32];
static void on_msg(void *user, unsigned id, const unsigned char *params, unsigned n)
{
    unsigned len = 0; const unsigned char *v;
    (void)user; got_id = id;
    v = iap2_prm_find(params, n, 0x0000, &len);
    if (v && len <= sizeof got_str) memcpy(got_str, v, len);
}

int main(void)
{
    printf("== iap2 framing ==\n");
    {
        unsigned char f[64]; unsigned n; unsigned s;
        unsigned char pl[2] = {0x12, 0x34};
        n = iap2_link_build(0x40, 7, 3, IAP2_CONTROL, pl, 2, f);
        OK(n == 12, "link: 9 + payload + csum");
        OK(f[0]==0xff && f[1]==0x5a, "link: marca FF 5A");
        OK(g16(f+2)==12 && f[4]==0x40 && f[5]==7 && f[6]==3 && f[7]==IAP2_CONTROL, "link: campos");
        s = (f[0]+f[1]+f[2]+f[3]+f[4]+f[5]+f[6]+f[7]+f[8]) & 0xff;
        OK(s == 0, "link: checksum de cabecera cuadra a 0");
        OK(((pl[0]+pl[1]+f[11]) & 0xff) == 0, "link: checksum de payload cuadra a 0");
    }
    {
        unsigned char m[32]; unsigned n;
        unsigned char par[8]; unsigned pn = iap2_prm_u16(par, 0, 0x1234, 0xbeef);
        n = iap2_csm_build(0x1D01, par, pn, m);
        OK(m[0]==0x40 && m[1]==0x40, "csm: 40 40");
        OK(g16(m+2)==pn+6 && g16(m+4)==0x1D01, "csm: longitud e id");
        OK(pn==6 && g16(m+6)==6 && g16(m+8)==0x1234, "prm: longitud e id del parámetro (4+2)");
        {
            unsigned l=0; const unsigned char *v = iap2_prm_find(m+6, pn, 0x1234, &l);
            OK(v && l==2 && g16(v)==0xbeef, "prm_find recupera el valor");
        }
    }

    printf("== iap2 enlace: marcador + SYN + control (iPhone de mentira) ==\n");
    {
        static struct peer p; iap2_io io; iap2 *l; int i;
        unsigned char par[16]; unsigned pn;
        memset(&p, 0, sizeof p);
        io.write=pw; io.read=pr; io.now_ms=pnow; io.ctx=&p;
        l = iap2_new(&io, on_msg, NULL);
        OK(l != NULL, "iap2_new");
        OK(iap2_start(l, 5000) == 0, "start: marcador + SYN y sincroniza");
        OK(p.saw_marker && p.saw_syn, "el iPhone vio marcador y SYN");
        OK(iap2_synced(l), "synced");

        pn = iap2_prm_str(par, 0, 0x0000, "ping");
        OK(iap2_send(l, 0x1D00, par, pn) == 0, "envía mensaje de control 1D00");
        for (i = 0; i < 10 && got_id == 0; i++) iap2_poll(l, 300);
        OK(got_id == 0x1D01, "recibe respuesta 1D01");
        OK(strcmp(got_str, "pong") == 0, "parámetro de la respuesta");
        iap2_free(l);
    }

    printf("\n%s (%d fallos)\n", fallos ? "HAY FALLOS" : "TODO OK", fallos);
    return fallos ? 1 : 0;
}
