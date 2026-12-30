/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - red.h sobre la API raw de lwIP (NO_SYS, un solo bucle). */
#include "mini_libc.h"
#include "lwip/tcp.h"
#include "lwip/udp.h"
#include "red.h"

struct red_tcp { struct tcp_pcb *p; const red_cb *cb; void *u; unsigned char *cola; unsigned n, cap; int cerrar; red_dir quien; red_tcp *sig; };
struct red_oye { struct tcp_pcb *p; void (*llega)(void *, red_tcp *); void *u; };
struct red_udp { struct udp_pcb *p; void (*datos)(void *, const unsigned char *, unsigned, const red_dir *); void *u; };
static red_tcp *g_todas;

typedef char cabe_la_ip[sizeof(ip_addr_t) <= 32 ? 1 : -1];
static void pon_dir(red_dir *d, const ip_addr_t *ip, unsigned short puerto) { memset(d, 0, sizeof *d); memcpy(d->ip, ip, sizeof *ip); d->puerto = puerto; }

static void bombea(red_tcp *c)
{
    unsigned hecho = 0;
    if (!c->p) return;
    while (hecho < c->n) {
        unsigned k = c->n - hecho, hay = tcp_sndbuf(c->p);
        if (!hay) break;
        if (k > hay) k = hay;
        if (k > 8 * TCP_MSS) k = 8 * TCP_MSS;
        if (tcp_write(c->p, c->cola + hecho, (u16_t)k, TCP_WRITE_FLAG_COPY) != ERR_OK) break;
        hecho += k;
    }
    if (hecho) { memmove(c->cola, c->cola + hecho, c->n - hecho); c->n -= hecho; }
    tcp_output(c->p);
}
static void suelta_pcb(red_tcp *c)
{
    if (!c->p) return;
    tcp_arg(c->p, NULL); tcp_recv(c->p, NULL); tcp_sent(c->p, NULL); tcp_err(c->p, NULL);
    if (tcp_close(c->p) != ERR_OK) tcp_abort(c->p);
    c->p = NULL;
}
static void avisa_fin(red_tcp *c)
{
    const red_cb *cb = c->cb;
    c->cb = NULL; c->cerrar = 1;
    if (cb && cb->fin) cb->fin(c->u);
}
static err_t al_recibir(void *a, struct tcp_pcb *p, struct pbuf *b, err_t e)
{
    red_tcp *c = (red_tcp *)a;
    struct pbuf *q;
    (void)e;
    if (!b) { if (c) avisa_fin(c); return ERR_OK; }
    for (q = b; q; q = q->next) if (c && c->cb && !c->cerrar) c->cb->datos(c->u, (const unsigned char *)q->payload, q->len);
    tcp_recved(p, b->tot_len);
    pbuf_free(b);
    return ERR_OK;
}
static err_t al_enviar(void *a, struct tcp_pcb *p, u16_t n) { (void)p; (void)n; if (a) bombea((red_tcp *)a); return ERR_OK; }
static void al_error(void *a, err_t e) { red_tcp *c = (red_tcp *)a; (void)e; if (c) { c->p = NULL; avisa_fin(c); } }     /* lwIP ya ha soltado el pcb */

static err_t al_llegar(void *a, struct tcp_pcb *p, err_t e)
{
    red_oye *o = (red_oye *)a;
    red_tcp *c;
    if (e != ERR_OK || !p || !o) return ERR_VAL;
    c = (red_tcp *)calloc(1, sizeof *c);
    if (!c) { tcp_abort(p); return ERR_ABRT; }
    c->p = p; c->sig = g_todas; g_todas = c;
    pon_dir(&c->quien, &p->remote_ip, p->remote_port);
    tcp_nagle_disable(p);
    tcp_arg(p, c); tcp_recv(p, al_recibir); tcp_sent(p, al_enviar); tcp_err(p, al_error);
    o->llega(o->u, c);
    return ERR_OK;
}

red_oye *red_escucha(unsigned short puerto, unsigned short *real, void (*llega)(void *, red_tcp *), void *u)
{
    red_oye *o = (red_oye *)calloc(1, sizeof *o);
    struct tcp_pcb *p = tcp_new_ip_type(IPADDR_TYPE_V6), *l;
    if (!o || !p) { free(o); if (p) tcp_abort(p); return NULL; }
    ip_set_option(p, SOF_REUSEADDR);
    if (tcp_bind(p, IP6_ADDR_ANY, puerto) != ERR_OK || !(l = tcp_listen(p))) { tcp_abort(p); free(o); return NULL; }
    o->p = l; o->llega = llega; o->u = u;
    if (real) *real = l->local_port;
    tcp_arg(l, o); tcp_accept(l, al_llegar);
    return o;
}
void red_no_escucha(red_oye *o) { if (o) { tcp_arg(o->p, NULL); tcp_close(o->p); free(o); } }
void red_pon(red_tcp *c, const red_cb *cb, void *u) { c->cb = cb; c->u = u; }
void red_quien(const red_tcp *c, red_dir *d) { *d = c->quien; }

int red_manda(red_tcp *c, const unsigned char *d, unsigned n)
{
    if (!c || !c->p || c->cerrar) return -1;
    if (c->n + n > c->cap) {
        unsigned cap = c->n + n + 4096;
        unsigned char *q = (unsigned char *)realloc(c->cola, cap);
        if (!q) return -1;
        c->cola = q; c->cap = cap;
    }
    memcpy(c->cola + c->n, d, n); c->n += n;
    bombea(c);
    return 0;
}
void red_cierra(red_tcp *c) { if (c) { c->cb = NULL; c->cerrar = 1; } }

void red_atiende(void)
{
    red_tcp **q = &g_todas, *c;
    while ((c = *q)) {
        if (c->n && c->p) bombea(c);
        if (c->cerrar && (!c->n || !c->p)) { *q = c->sig; suelta_pcb(c); free(c->cola); free(c); }
        else q = &c->sig;
    }
}

static void al_udp(void *a, struct udp_pcb *p, struct pbuf *b, const ip_addr_t *de, u16_t puerto)
{
    static unsigned char t[2048];
    red_udp *s = (red_udp *)a;
    red_dir d;
    unsigned n = pbuf_copy_partial(b, t, sizeof t, 0);
    (void)p;
    pon_dir(&d, de, puerto);
    pbuf_free(b);
    if (s->datos) s->datos(s->u, t, n, &d);
}
red_udp *red_udp_abre(unsigned short *real, void (*datos)(void *, const unsigned char *, unsigned, const red_dir *), void *u)
{
    red_udp *s = (red_udp *)calloc(1, sizeof *s);
    struct udp_pcb *p = udp_new_ip_type(IPADDR_TYPE_V6);
    if (!s || !p || udp_bind(p, IP6_ADDR_ANY, 0) != ERR_OK) { if (p) udp_remove(p); free(s); return NULL; }
    s->p = p; s->datos = datos; s->u = u;
    if (real) *real = p->local_port;
    udp_recv(p, al_udp, s);
    return s;
}
void red_udp_manda(red_udp *s, const unsigned char *d, unsigned n, const red_dir *a)
{
    struct pbuf *b;
    ip_addr_t ip;
    if (!s || !(b = pbuf_alloc(PBUF_TRANSPORT, (u16_t)n, PBUF_RAM))) return;
    memcpy(&ip, a->ip, sizeof ip);
    pbuf_take(b, d, (u16_t)n);
    udp_sendto(s->p, b, &ip, a->puerto);
    pbuf_free(b);
}
void red_udp_cierra(red_udp *s) { if (s) { udp_remove(s->p); free(s); } }
