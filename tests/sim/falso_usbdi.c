/* SPDX-License-Identifier: GPL-3.0-or-later
 * libusbdi.so.2 de mentira (PC): un movil PTP. Estados y banderas como la libreria real:
 * "bien" = 0x01000000, IN=1, OUT=2, SHORT_XFER_OK=4. SIM_USB: "" normal | carrera (la MMI cambia la configuracion a la vez) | mudo | largo | pen (pendrive)
 * Como la real: sin usbd_select_config + usbd_select_interface la transferencia da ENOENT (2). */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
typedef struct { u32 vendor, device, dclass, subclass, protocol; } ident_t;
typedef struct { u8 path, devno; u16 gen; ident_t id; u32 config, iface, alt; } inst_t;
typedef struct { u32 n; void (*in)(void *, inst_t *); void (*out)(void *, inst_t *); void *e; } funcs_t;
typedef struct { const char *path; u16 a, b; u32 fl; int argc; char **argv; u32 ev; ident_t *id; funcs_t *f; u16 w; u8 p; u8 r[13]; } parm_t;
typedef struct { u32 fl, st, nb; u8 *buf; u32 len; } urb_t;
static u8 D[18] = { 18, 1, 0, 2, 0, 0, 0, 64, 0xac, 5, 0xa8, 0x12, 1, 0x18, 1, 2, 3, 1 };
static u8 CF[9] = { 9, 2, 39, 0, 1, 1, 0, 0xc0, 250 }, IF[9] = { 9, 4, 0, 0, 3, 6, 1, 1, 0 };
static u8 E1[7] = { 7, 5, 2, 2, 0, 2, 0 }, E2[7] = { 7, 5, 0x81, 2, 0, 2, 0 }, E3[7] = { 7, 5, 0x83, 3, 64, 0, 10 };
static int cfg_ok, if_ok, sel; static u8 resp[4096];
static int pen(void) { return getenv("SIM_USB") && !strcmp(getenv("SIM_USB"), "pen"); }
int usbd_select_config(void *d, int c) { (void)d; cfg_ok = c == 1; if_ok = 0; return 0; }
int usbd_select_interface(void *d, int i, int a) { (void)d; (void)a; if_ok = cfg_ok && i == 0; if (getenv("SIM_USB") && !strcmp(getenv("SIM_USB"), "carrera") && !sel++) if_ok = 0; return 0; } static u32 rl[3]; static int rn, ri, ordenes; static funcs_t *F;
static void *entra(void *c) { inst_t i; memset(&i, 0, sizeof i); i.devno = 1; i.id = (ident_t){ 0x5ac, 0x12a8, 6, 1, 1 }; i.config = 1; if (pen()) { i.id = (ident_t){ 0x930, 0x6544, 8, 6, 0x50 }; IF[5] = 8; IF[6] = 6; IF[7] = 0x50; } usleep(200000); F->in(c, &i); return NULL; }
static int conectado;
int usbd_connect(parm_t *p, void **c) { static int k; conectado = 1; pthread_t t; *c = &F; F = p->f; if (!k++) pthread_create(&t, NULL, entra, *c); return 0; }
int usbd_disconnect(void *c) { (void)c; return 0; }
int usbd_attach(void *c, inst_t *i, unsigned x, void **d) { (void)c; (void)i; (void)x; *d = D; return 0; }
int usbd_detach(void *d) { (void)d; return 0; }
u8 *usbd_device_descriptor(void *d, void **n) { (void)d; (void)n; return D; }
u8 *usbd_configuration_descriptor(void *d, int v, void **n) { (void)d; (void)n; return v == 1 ? CF : NULL; }
u8 *usbd_interface_descriptor(void *d, int c, int i, int a, void **n) { (void)d; (void)c; (void)n; return i || a ? NULL : IF; }
u8 *usbd_endpoint_descriptor(void *d, int c, int i, int a, int e, void **n) { (void)d; (void)c; (void)i; (void)a; (void)n; return e == 2 ? E1 : e == 0x81 ? E2 : e == 0x83 ? E3 : NULL; }
char *usbd_string(void *d, int i, int l) { (void)d; (void)l; return i == 3 ? "0123456789ABCDEF" : i == 1 ? "Falso Inc." : "Movil"; }
int usbd_open_pipe(void *d, u8 *e, void **p) { (void)d; *p = e; return 0; }
static volatile int vuelo;
int usbd_close_pipe(void *p) { (void)p; if (vuelo) { fprintf(stderr, "SIM: pipe cerrado con una transferencia a medias\n"); abort(); } return 0; }
int usbd_abort_pipe(void *p) { (void)p; return 0; }
static int conectado; static void listo(void) { if (!conectado) { fprintf(stderr, "SIM USB: memoria pedida antes de usbd_connect (en el coche, senal 11)\n"); abort(); } }
void *usbd_alloc_urb(void *l) { (void)l; listo(); return calloc(1, sizeof(urb_t)); }
void *usbd_alloc(unsigned n) { listo(); return malloc(n); }
int usbd_setup_bulk(urb_t *u, u32 fl, void *b, u32 n) { u->fl = fl; u->buf = b; u->len = n; return 0; }
static u32 cad(u8 *p, const char *s) { u32 n = strlen(s) + 1, i; p[0] = n; for (i = 0; i < n; i++) { p[1 + 2 * i] = s[i]; p[2 + 2 * i] = 0; } return 1 + 2 * n; }
static void prepara(void)
{ u8 *p = resp + 12; u32 k, i, ops = getenv("SIM_USB") && !strcmp(getenv("SIM_USB"), "largo") ? 1200 : 20; memset(resp, 0, sizeof resp);
  p[0] = 100; p[2] = 6; p += 8; p += cad(p, "microsoft.com: 1.0;"); p += 2;
  for (k = 0; k < 5; k++) { u32 c = k ? 3 : ops; p[0] = c; p[1] = c >> 8; p += 4; for (i = 0; i < c; i++) p += 2; }
  p += cad(p, "Falso Inc."); p += cad(p, "Movil"); p += cad(p, "18.1"); p += cad(p, "SERIE");
  rl[0] = p - resp; resp[0] = rl[0]; resp[1] = rl[0] >> 8; resp[4] = 2; resp[6] = 1; resp[7] = 0x10; rl[1] = 12; rn = 2; ri = 0; }
static int io_real(urb_t *u, u8 *ep, void *f, void *h, u32 t)
{ static u32 off; (void)f; (void)h; (void)t; u->nb = 0; u->st = 0; if (!cfg_ok || !if_ok) return 2; u->st = 0x02000004u;
  if (pen()) { static int f; static u8 etq[4]; if (ep[2] == 2) { if (!(u->fl & 2) || u->len != 31 || memcmp(u->buf, "USBC", 4) || u->buf[15] != 0x12) return 0; f = 1; u->nb = 31; memcpy(etq, u->buf + 4, 4); }
    else if (!(u->fl & 1)) return 0; else if (f == 1) { memset(u->buf, 0, 36); memcpy(u->buf + 8, "FALSO   PENDRIVE        ", 24); u->nb = 36; f = 2; } else { memset(u->buf, 0, 13); memcpy(u->buf, "USBS", 4); memcpy(u->buf + 4, etq, 4); u->nb = 13; }
    u->st = 0x01000000u; return 0; }
  if (ep[2] == 2) { if (!(u->fl & 2) || (u->fl & 1)) return 0; ordenes++; if (u->len != 12 || u->buf[4] != 1 || u->buf[6] != 1 || u->buf[7] != 0x10 || u->buf[8]) return 0;
    if (ordenes > 1) return 0; prepara(); off = 0; u->nb = 12; u->st = 0x01000000u; return 0; }
  if (!(u->fl & 1) || (u->fl & 2)) return 0;
  if (ri >= rn || (getenv("SIM_USB") && !strcmp(getenv("SIM_USB"), "mudo"))) { usleep(100000); u->st = 0x04000000u; return 0; }
  if (ri == 0) { u32 q = rl[0] - off; if (q > u->len) q = u->len; memcpy(u->buf, resp + off, q); off += q; u->nb = q; if (off >= rl[0]) ri++; }
  else { memset(u->buf, 0, 12); u->buf[0] = 12; u->buf[4] = 3; u->buf[6] = 1; u->buf[7] = 0x20; u->nb = 12; ri++; }
  u->st = (u->nb < u->len && !(u->fl & 4)) ? 0x02000009u : 0x01000000u; return 0; }
int usbd_urb_status(urb_t *u, u32 *s, u32 *n) { if (s) *s = u->st; if (n) *n = u->nb;
  return !(u->st & 0xff000000u) ? 16 : (u->st & 0x04000000u) ? 260 : (u->st & 0x08000000u) ? 4 : (u->st & 0x02000000u) ? 5 : 0; }

/* como la real en bulk: vuelve enseguida; el estado y el aviso llegan despues, en otro hilo */
typedef struct { urb_t *u; u8 *ep; void (*f)(void *, void *, void *); void *h; u32 t; } ped_t;
static void *hilo_io(void *x)
{ ped_t p = *(ped_t *)x; free(x); usleep(20000); io_real(p.u, p.ep, NULL, NULL, p.t); vuelo = 0; if (p.f) p.f(p.u, p.ep, p.h); return NULL; }
int usbd_io(urb_t *u, u8 *ep, void *f, void *h, u32 t)
{ pthread_t th; ped_t *p; if (!cfg_ok || !if_ok) return 2; if (vuelo) { fprintf(stderr, "SIM: URB reutilizada antes de terminar\n"); abort(); }
  p = malloc(sizeof *p); *p = (ped_t){ u, ep, f, h, t }; u->st = 0; u->nb = 0; vuelo = 1; pthread_create(&th, NULL, hilo_io, p); pthread_detach(th); return 0; }
