/* SPDX-License-Identifier: GPL-3.0-or-later
 * libusbdi.so.2 de mentira (PC) con un iPhone enchufado (iphone_sim.c por los canales bulk). Imita lo visto
 * en el coche: entra como iPod (configuracion 2, un aviso por interfaz, la del mando cogida por la MMI), se va
 * y vuelve; el modo pantalla (configuracion 5, FF/2A) solo aparece tras la orden 0x40/0x52/0/2.
 * Aborta si el programa rompe alguna regla aprendida en el coche.
 * SIM_IPHONE_H264=<video, %u = ancho pedido>   SIM_IPHONE=<modo de iphone_sim>
 * SIM_USB_QUITA=<ms>: se desenchufa y vuelve 1,5 s despues    SIM_USB=nada | sordo (no obedece la orden) | sin2a
 * Reglas vistas en el coche (ronda 17): select_interface da EPERM si no es la interfaz del attach; cambiar de
 * configuracion no se avisa a quien ya estaba conectado, pero una conexion nueva recibe un aviso por interfaz.
 * SIM_LOCKDOWN=<puerto>: el canal de gestion (FF/FE) lo atiende tests/sim/falso_lockdown.py, una conexion por cada vez
 *   que entra el movil. Sin confianza (lo dice el), el iPhone saluda una vez, se calla y a los 7,5 s se va; despues
 *   ya no vuelve a saludar (visto en el coche, rondas 18 y 19).
 *   SIM_QUEMADO=1: ya venia asi. SIM_REINICIA=<ms>: el usuario lo reinicia y vuelve a saludar
 *   SIM_ARREGLA=config|reinicio: que lo cura sin tocar el cable (elegir otra vez la configuracion o usbd_reset_device)
 * SIM_USB_RARO=<n>: la lectura n de pantalla acaba con el estado raro de la ronda 21; SIM_USB_PIERDE=<n>: y ademas se pierden sus datos
 * SIM_USB_ATT=estricto: solo admite el attach de una interfaz que haya anunciado
 * SIM_USB_ORDEN=nada: solo obedece sin la bandera OUT         SIM_USB_OCUPADO=<n>: n veces "ocupado" al elegir configuracion */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <poll.h>
#include <sys/socket.h>
#include "iphone_sim.h"
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
typedef struct { u32 vendor, device, dclass, subclass, protocol; } ident_t;
typedef struct { u8 path, devno; u16 gen; ident_t id; u32 config, iface, alt; } inst_t;
typedef struct { u32 n; void (*in)(void *, inst_t *); void (*out)(void *, inst_t *); void *e; } funcs_t;
typedef struct { const char *path; u16 a, b; u32 fl; int argc; char **argv; u32 ev; ident_t *id; funcs_t *f; u16 w; u8 p; u8 r[13]; } parm_t;
typedef struct { u32 fl, st, nb; u8 *buf; u32 len; volatile int vuelo, aborta; int vend; u16 pet, tipo, val, ind; } urb_t;
static u8 DEV[18] = { 18, 1, 0x10, 2, 0, 0, 0, 64, 0xac, 5, 0xa8, 0x12, 1, 0x18, 1, 2, 3, 4 };
static u8 CFG[6][9], IFQ[9] = { 9, 4, 2, 0, 2, 0xff, 0x2a, 0xff, 0 }, IFM[9] = { 9, 4, 1, 0, 2, 0xff, 0xfe, 2, 0 }, IFP[9] = { 9, 4, 0, 0, 3, 6, 1, 1, 0 };
static u8 E5[7] = { 7, 5, 0x05, 2, 0, 2, 0 }, E86[7] = { 7, 5, 0x86, 2, 0, 2, 0 }, E4[7] = { 7, 5, 0x04, 2, 0, 2, 0 }, E85[7] = { 7, 5, 0x85, 2, 0, 2, 0 };
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static iphone_sim *S; static funcs_t *F; static void *Co; static inst_t I;
static volatile int anunciada, attach_if;
static int ifaces(int c) { return c == 5 ? 5 : c == 2 ? 3 : c == 4 ? 3 : c == 3 ? 2 : 1; }
static volatile int puesto, pantalla, abierto, cfg, ifc, pipes, ocupado = -1, control; static urb_t *en[256];
/* cada interfaz se abre por separado; un canal es de la interfaz con la que se abrio */
typedef struct { int iface, elegida, canales; } abre_t;
static int gest = -1, quemado; static volatile int confia;
static void mal(const char *t) { fprintf(stderr, "SIM USB: %s\n", t); abort(); }
static int modo(const char *s) { return getenv("SIM_USB") && !strcmp(getenv("SIM_USB"), s); }
static void entra(int c)
{
    int i; I.devno++; I.config = c; I.id = (ident_t){ 0x5ac, 0x12a8, c == 2 ? 1 : 6, 1, 0 }; puesto = 1; cfg = c;
    for (i = 0; i < (c == 2 ? 3 : 1); i++) { I.iface = i; if (i == 2) I.id.dclass = 3; F->in(Co, &I); }
}
static void sale(void) { int i, n = ifaces(cfg); if (gest >= 0) { shutdown(gest, 2); } confia = 0; puesto = 0; cfg = ifc = 0; for (i = 0; i < n; i++) { I.iface = i; F->out(Co, &I); } }
static void *vida(void *x)
{
    int q = getenv("SIM_USB_QUITA") ? atoi(getenv("SIM_USB_QUITA")) : 0; (void)x;
    usleep(300000); entra(2); usleep(200000); sale(); usleep(250000); entra(1);
    if (getenv("SIM_QUEMADO")) quemado = 1;
    if (getenv("SIM_REINICIA")) { usleep(atoi(getenv("SIM_REINICIA")) * 1000); pantalla = quemado = 0; if (puesto) sale(); usleep(1500000); entra(1); }
    if (q) { usleep(q * 1000); pantalla = 0; sale(); usleep(1500000); entra(2); }
    return NULL;
}
static void *reentra(void *x) { usleep(150000); if (puesto) { sale(); usleep(300000); anunciada = 0; pantalla = x != NULL; entra(2); } return NULL; }
static int conectado;
static void *cuenta(void *x)      /* a una conexion nueva: lo que hay enchufado ahora */
{
    static const ident_t C5[5] = { { 0x5ac, 0x12a8, 6, 1, 1 }, { 0x5ac, 0x12a8, 0xff, 0xfe, 2 }, { 0x5ac, 0x12a8, 0xff, 0x2a, 0xff }, { 0x5ac, 0x12a8, 2, 0xd, 0 }, { 0x5ac, 0x12a8, 0xa, 0, 1 } };
    int i; inst_t t = I; (void)x; usleep(20000);
    if (puesto) for (i = 0; i < ifaces(cfg); i++) { t.config = cfg; t.iface = i; if (cfg == 5) { t.id = C5[i]; if (i == 2) anunciada = 1; } F->in(Co, &t); }
    return NULL;
}
/* mensajes del falso lockdownd: por otra conexion, una linea "1"/"0" segun haya o no una sesion de confianza */
static int marca(int p)
{
    struct sockaddr_in a = { 0 }; int s = socket(AF_INET, SOCK_STREAM, 0); a.sin_family = AF_INET; a.sin_port = htons(p); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s, (void *)&a, sizeof a)) mal("no hay falso_lockdown"); return s;
}
static void *oye_confianza(void *x) { int s = marca(atoi(getenv("SIM_LOCKDOWN")) + 1); char c; (void)x; while (read(s, &c, 1) == 1) confia = c == '1'; return NULL; }
static void *se_harta(void *x) { long yo = (long)x; usleep(7500000); if (puesto && !confia && I.devno == yo) { quemado = 1; pantalla = 0; sale(); usleep(4000000); entra(1); } return NULL; }
static void *vuelve(void *x) { (void)x; usleep(20000); sale(); usleep(600000); entra(1); return NULL; }
int usbd_connect(parm_t *p, void **c)
{
    static int k; pthread_t t; conectado = 1; *c = &F; if (p->a != 0x110 || p->b != 0x101) mal("version");
    if (!k && getenv("SIM_LOCKDOWN")) { pthread_create(&t, NULL, oye_confianza, NULL); usleep(100000); }
    if (!k++) { F = p->f; Co = *c; if (!modo("nada")) pthread_create(&t, NULL, vida, NULL); } else if (k > 2 && (k & 1)) { pthread_create(&t, NULL, cuenta, NULL); pthread_detach(t); }
    return 0;
}
int usbd_attach(void *c, inst_t *i, unsigned x, void **d)
{
    (void)c; (void)x; if (i->id.vendor != 0x5ac) mal("no es suyo");     if (!puesto || i->devno != I.devno) return 19;
    if (cfg == 2 && i->iface == 2) return 16;
    if ((int)i->iface >= ifaces(cfg)) return 19;
    if (getenv("SIM_USB_ATT") && i->iface && !anunciada) return 22;
    if (cfg == 5 && i->iface == 2 && ((i->id.dclass & 255) != 0xff || (i->id.subclass & 255) != 0x2a || i->config != 5)) return 22;
    { abre_t *a = calloc(1, sizeof *a); a->iface = i->iface; *d = a; abierto++; attach_if = i->iface; } return 0;
}
int usbd_detach(void *d) { abre_t *a = d; if (a->canales || control) mal("soltado con canales abiertos"); free(a); abierto--; return 0; }
u8 *usbd_device_descriptor(void *d, void **n) { (void)d; (void)n; DEV[17] = pantalla ? 5 : 4; return DEV; }
u8 *usbd_configuration_descriptor(void *d, int c, void **n) { (void)d; (void)n; if (c < 1 || c > DEV[17]) return NULL; CFG[c][0] = 9; CFG[c][4] = c == 5 ? 3 : 1; CFG[c][5] = c; return CFG[c]; }
u8 *usbd_interface_descriptor(void *d, int c, int i, int a, void **n) { (void)d; (void)n; if (a || c < 1 || c > DEV[17]) return NULL; return i == 0 ? IFP : i == 1 && c >= 3 ? IFM : i == 2 && c == 5 && !modo("sin2a") ? IFQ : NULL; }
u8 *usbd_endpoint_descriptor(void *d, int c, int i, int a, int e, void **n) { (void)d; (void)n; if (a) return NULL; return c == 5 && i == 2 ? (e == 5 ? E5 : e == 0x86 ? E86 : NULL) : i == 1 ? (e == 4 ? E4 : e == 0x85 ? E85 : NULL) : NULL; }
static int cura(const char *q) { const char *a = getenv("SIM_ARREGLA"); return a && !strcmp(a, q); }
int usbd_reset_device(void *d) { (void)d; if (pipes || control) mal("reinicia con canales abiertos"); if (cura("reinicio")) quemado = 0; pantalla = 0; pthread_t t; pthread_create(&t, NULL, vuelve, NULL); pthread_detach(t); return 0; }
int usbd_select_config(void *d, int c) { (void)d; if (cura("config") && cfg == 5 && c == 5) quemado = 0; if (pipes) mal("cambia de configuracion con canales abiertos"); if (ocupado < 0) ocupado = getenv("SIM_USB_OCUPADO") ? atoi(getenv("SIM_USB_OCUPADO")) : 0; if (ocupado) { ocupado--; return 16; } if (c > DEV[17]) mal("configuracion que no existe"); cfg = c; ifc = 0; return 0; }
int usbd_select_interface(void *d, int i, int a) { abre_t *x = d; if (i != x->iface) return 1; if (cfg != 5 || (i != 2 && i != 1) || a) return 22; x->elegida = 1; if (i == 2) ifc = 1; return 0; }
typedef struct { u8 *ep; abre_t *a; } canal_sim;
#define EP(p) (((canal_sim *)(p))->ep)
int usbd_reset_pipe(void *p) { if (en[EP(p)[2]]) mal("limpia un canal en uso"); return 0; }
int usbd_open_pipe(void *d, u8 *e, void **p)
{
    canal_sim *c = calloc(1, sizeof *c); c->ep = e; c->a = d; *p = c;
    if (e == DEV) { control++; return 0; }
    if (e == E86) { pthread_mutex_lock(&m); if (S) { if (iph_mal(S)) mal(iph_mal(S)); iph_cierra(S); }
        S = iph_abre(getenv("SIM_IPHONE_H264"), quemado ? "mudo" : getenv("SIM_LOCKDOWN") && !confia ? "sin_confianza" : getenv("SIM_IPHONE")); pthread_mutex_unlock(&m);
        if (getenv("SIM_LOCKDOWN") && !confia && !quemado) { pthread_t t; pthread_create(&t, NULL, se_harta, (void *)(long)I.devno); pthread_detach(t); } }
    if (e == E85) { if (!getenv("SIM_LOCKDOWN")) gest = -1; else { if (gest >= 0) close(gest); gest = marca(atoi(getenv("SIM_LOCKDOWN"))); } }
    pipes++; c->a->canales++; return 0;
}
int usbd_close_pipe(void *p) { canal_sim *c = p; if (c->ep == DEV) { control--; return 0; } if (en[c->ep[2]]) mal("canal cerrado con una transferencia a medias"); pipes--; c->a->canales--; return 0; }
int usbd_abort_pipe(void *p) { urb_t *u = en[EP(p)[2]]; if (u) u->aborta = 1; return 0; }
static int conectado; static void listo(void) { if (!conectado) { fprintf(stderr, "SIM USB: memoria pedida antes de usbd_connect (en el coche, senal 11)\n"); abort(); } }
void *usbd_alloc_urb(void *l) { (void)l; listo(); return calloc(1, sizeof(urb_t)); }
void *usbd_alloc(unsigned n) { listo(); return malloc(n); }
int usbd_setup_bulk(urb_t *u, u32 fl, void *b, u32 n) { if (u->vuelo) mal("URB reutilizada antes de terminar"); u->fl = fl; u->buf = b; u->len = n; u->vend = 0; return 0; }
int usbd_setup_vendor(urb_t *u, u32 fl, u16 pet, u16 tipo, u16 val, u16 ind, void *b, u32 n) { if (u->vuelo) mal("URB en uso"); if (!b) mal("orden con direccion nula"); if (n) mal("orden con datos"); u->fl = fl; u->pet = pet; u->tipo = tipo; u->val = val; u->ind = ind; u->vend = 1; return 0; }
int usbd_urb_status(urb_t *u, u32 *s, u32 *n) { if (u->vuelo) mal("estado leido antes de terminar"); *s = u->st; *n = u->nb; return 0; }
typedef struct { urb_t *u; u8 *ep; void (*f)(void *, void *, void *); void *h; u32 t; } ped_t;
static void *hilo(void *x)
{
    ped_t p = *(ped_t *)x; urb_t *u = p.u; long t = 0; int k = 0; free(x);
    u->st = 0x04000000u; u->nb = 0;
    if (p.ep == E5) { usleep(300); pthread_mutex_lock(&m); if (puesto) iph_recibe(S, u->buf, u->len); if (iph_mal(S)) mal(iph_mal(S)); pthread_mutex_unlock(&m); u->st = puesto ? 0x01000000u : 0x02000000u; u->nb = puesto ? u->len : 0; }
    else if (p.ep == E4) {
        usleep(200); if (!(u->len & 511)) mal("envio de gestion multiplo de 512 sin cierre");
        k = gest >= 0 && puesto ? (int)send(gest, u->buf, u->len, MSG_NOSIGNAL) : -1; u->st = k < 0 && !puesto ? 0x02000000u : 0x01000000u; u->nb = u->len; }
    else for (; t < (long)p.t; t++) {
        if (u->aborta) { u->st = 0x08000000u; break; }
        if (!puesto) { u->st = 0x02000000u; break; }
        if (p.ep == E85) { struct pollfd q = { gest, POLLIN, 0 }; k = gest >= 0 && poll(&q, 1, 0) == 1 ? (int)recv(gest, u->buf, u->len, MSG_DONTWAIT) : 0; }
        else { pthread_mutex_lock(&m); k = iph_lee(S, u->buf, u->len); pthread_mutex_unlock(&m); }
        if (k > 0) { static int nl; const char *ra = getenv("SIM_USB_RARO"), *pi = getenv("SIM_USB_PIERDE"); usleep(800); u->st = 0x01000000u; u->nb = k;
            if (p.ep == E86) { nl++; if ((ra && nl == atoi(ra)) || (pi && nl == atoi(pi))) u->st = 0x00fffc19u; if (pi && nl == atoi(pi)) memset(u->buf, 0x5a, k); } break; }
        usleep(1000);
    }
    en[p.ep[2]] = NULL;
    u->vuelo = 0; p.f(u, NULL, p.h); return NULL;
}
int usbd_io(urb_t *u, void *can, void *f, void *h, u32 t)
{
    u8 *ep = EP(can); pthread_t th; ped_t *p; urb_t **e = &en[ep[2]];
    if (u->vend) {
        if (ep != DEV) mal("orden por un canal que no es el 0"); if (f) mal("las ordenes solo van en sincrono"); if (u->tipo != 0x40) mal("tipo de orden");
        u->st = 0x01000000u; u->nb = 0;
        if (getenv("SIM_USB_ORDEN") && u->fl != 0) { u->st = 0x02000000u; return 5; }
        if (u->pet == 0x52 && !u->val) { if (pipes) mal("cambia de modo con canales abiertos"); if (!u->ind && cfg == 5) return 0; /* en el coche: dice que si y no hace nada */ if (!modo("sordo")) { pthread_create(&th, NULL, reentra, u->ind == 2 ? &I : NULL); pthread_detach(th); } }
        else if (u->pet != 0x40 || u->val != 0x6400 || u->ind != 0x6400) mal("orden desconocida");
        return 0;
    }
    if (!f) mal("sin aviso de final"); if (*e) mal("dos transferencias a la vez en un canal"); if (cfg != 5 || !((canal_sim *)can)->a->elegida) return 2;
    if ((ep[2] >> 7) != ((u->fl & 1) != 0) || !(u->fl & 4)) mal("banderas");
    p = malloc(sizeof *p); *p = (ped_t){ u, ep, f, h, t }; u->vuelo = 1; u->aborta = 0; *e = u; pthread_create(&th, NULL, hilo, p); pthread_detach(th); return 0;
}
