/* SPDX-License-Identifier: GPL-3.0-or-later
 * libusbdi.so.2 de mentira (PC) con un Carlinkit enchufado: por los canales bulk contesta el adaptador
 * de mentira de src/mib1. Aborta si el programa rompe alguna regla aprendida en el coche.
 * SIM_USB_MENU=<fichero.sim>   SIM_USB_QUITA=<ms>: se desenchufa a los <ms> y vuelve 1 s despues
 * SIM_USB=otro: solo hay un pendrive   SIM_USB=mudo: el adaptador no manda nada */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../../src/mib1/adaptador_sim.h"
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
typedef struct { u32 vendor, device, dclass, subclass, protocol; } ident_t;
typedef struct { u8 path, devno; u16 gen; ident_t id; u32 config, iface, alt; } inst_t;
typedef struct { u32 n; void (*in)(void *, inst_t *); void (*out)(void *, inst_t *); void *e; } funcs_t;
typedef struct { const char *path; u16 a, b; u32 fl; int argc; char **argv; u32 ev; ident_t *id; funcs_t *f; u16 w; u8 p; u8 r[13]; } parm_t;
typedef struct { u32 fl, st, nb; u8 *buf; u32 len; volatile int vuelo, aborta; } urb_t;
static u8 E1[7] = { 7, 5, 0x01, 2, 0, 2, 0 }, E2[7] = { 7, 5, 0x81, 2, 0, 2, 0 };
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static sim_adaptador *S; static ckl_transport T; static funcs_t *F; static inst_t I;
static volatile int puesto, abierto, cfg_ok, if_ok, pipes; static urb_t *en_in, *en_out;
static void mal(const char *t) { fprintf(stderr, "SIM USB: %s\n", t); abort(); }
static int modo(const char *s) { return getenv("SIM_USB") && !strcmp(getenv("SIM_USB"), s); }
static void nuevo(void) { const char *e; if (S) sim_cierra(S); S = sim_abre(getenv("SIM_USB_MENU"), &e); if (!S) mal(e); sim_transporte(S, &T); }
static void *vida(void *c)
{
    int q = getenv("SIM_USB_QUITA") ? atoi(getenv("SIM_USB_QUITA")) : 0;
    memset(&I, 0, sizeof I); I.devno = 3; I.id = modo("otro") ? (ident_t){ 0x930, 0x6544, 8, 6, 0x50 } : (ident_t){ 0x1314, 0x1520, 0xff, 0, 0 };
    usleep(300000); nuevo(); puesto = 1; F->in(c, &I);
    if (q) { usleep(q * 1000); pthread_mutex_lock(&m); puesto = cfg_ok = if_ok = 0; nuevo(); pthread_mutex_unlock(&m); usleep(30000); F->out(c, &I); usleep(1000000); I.devno = 4; puesto = 1; F->in(c, &I); }
    return NULL;
}
static int conectado;
int usbd_connect(parm_t *p, void **c) { static int k; conectado = 1; pthread_t t; *c = &F; F = p->f; if (p->a != 0x110 || p->b != 0x101) mal("version"); if (!k++) pthread_create(&t, NULL, vida, *c); return 0; }
int usbd_attach(void *c, inst_t *i, unsigned x, void **d) { (void)c; (void)x; if (i->id.vendor != 0x1314) mal("abre un aparato que no es suyo"); if (abierto) mal("abierto dos veces"); if (!puesto) return 19; abierto = 1; *d = &I; return 0; }
int usbd_detach(void *d) { (void)d; if (pipes) mal("soltado con canales abiertos"); abierto = 0; return 0; }
u8 *usbd_endpoint_descriptor(void *d, int c, int i, int a, int e, void **n) { (void)d; (void)n; return c != 1 || i || a ? NULL : e == 1 ? E1 : e == 0x81 ? E2 : NULL; }
int usbd_select_config(void *d, int c) { (void)d; cfg_ok = c == 1; if_ok = 0; return 0; }
int usbd_select_interface(void *d, int i, int a) { (void)d; if_ok = cfg_ok && !i && !a; return 0; }
int usbd_open_pipe(void *d, u8 *e, void **p) { (void)d; *p = e; pipes++; return 0; }
int usbd_close_pipe(void *p) { if ((p == E2 ? en_in : en_out)) mal("canal cerrado con una transferencia a medias"); pipes--; return 0; }
int usbd_abort_pipe(void *p) { urb_t *u = p == E2 ? en_in : en_out; if (u) u->aborta = 1; return 0; }
static int conectado; static void listo(void) { if (!conectado) { fprintf(stderr, "SIM USB: memoria pedida antes de usbd_connect (en el coche, senal 11)\n"); abort(); } }
void *usbd_alloc_urb(void *l) { (void)l; listo(); return calloc(1, sizeof(urb_t)); }
void *usbd_alloc(unsigned n) { listo(); return malloc(n); }
int usbd_setup_bulk(urb_t *u, u32 fl, void *b, u32 n) { if (u->vuelo) mal("URB reutilizada antes de terminar"); u->fl = fl; u->buf = b; u->len = n; return 0; }
int usbd_urb_status(urb_t *u, u32 *s, u32 *n) { if (u->vuelo) mal("estado leido antes de terminar"); *s = u->st; *n = u->nb; return 0; }
typedef struct { urb_t *u; u8 *ep; void (*f)(void *, void *, void *); void *h; u32 t; } ped_t;
static void *hilo(void *x)
{
    ped_t p = *(ped_t *)x; urb_t *u = p.u; long t = 0; int k = 0; free(x);
    u->st = 0x04000000u; u->nb = 0;
    if (p.ep == E1) { usleep(500); pthread_mutex_lock(&m); k = puesto ? T.write(T.ctx, u->buf, u->len, 0) : -1; pthread_mutex_unlock(&m); u->st = k ? 0x02000000u : 0x01000000u; u->nb = k ? 0 : u->len; }
    else for (; t < (long)p.t; t += 5) {
        if (u->aborta) { u->st = 0x08000000u; break; }
        if (!puesto) { u->st = 0x02000000u; break; }
        if (modo("mudo")) { usleep(5000); continue; }
        pthread_mutex_lock(&m); k = puesto ? T.read(T.ctx, u->buf, u->len, 5) : 0; pthread_mutex_unlock(&m);
        if (k > 0) { u->st = 0x01000000u; u->nb = k; break; }
        usleep(200);
    }
    if (p.ep == E2) en_in = NULL; else en_out = NULL;
    u->vuelo = 0; p.f(u, p.ep, p.h); return NULL;
}
int usbd_io(urb_t *u, u8 *ep, void *f, void *h, u32 t)
{
    pthread_t th; ped_t *p; urb_t **e = ep == E2 ? &en_in : &en_out;
    if (!f) mal("sin aviso de final"); if (*e) mal("dos transferencias a la vez en un canal"); if (!cfg_ok || !if_ok) return 2;
    if ((ep == E2) != ((u->fl & 1) != 0) || !(u->fl & 4)) mal("banderas");
    p = malloc(sizeof *p); *p = (ped_t){ u, ep, f, h, t }; u->vuelo = 1; u->aborta = 0; *e = u; pthread_create(&th, NULL, hilo, p); pthread_detach(th); return 0;
}
