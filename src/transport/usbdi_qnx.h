/* SPDX-License-Identifier: GPL-3.0-or-later
 * Lo comun a los transportes USB de la MMI (libusbdi.so.2 de QNX 6.5). Se incluye en un solo .c cada vez.
 * Firmas y banderas: las comprobadas en el coche con usb_abre; las ordenes de control
 * (usbd_setup_vendor) segun la documentacion publica de QNX: solo funcionan en modo sincrono.
 *
 * Reglas aprendidas en el coche:
 *  - sin usbd_select_config + usbd_select_interface la primera transferencia da ENOENT
 *  - en bulk, usbd_io vuelve enseguida; el final llega por una llamada en otro hilo
 *  - nunca cerrar un pipe con una transferencia a medias (pudo ser lo que reinicio la MMI)
 *  - usbd_alloc y usbd_alloc_urb solo DESPUES de usbd_connect: es quien prepara la memoria. Antes, senal 11 (ronda 16)
 *  - una lectura puede acabar con un estado que no es ninguno de los conocidos y aun asi traer datos (ronda 21)
 *  - ordenes sin datos: la propia libreria usa la bandera OUT; la direccion no puede ser cualquiera (la traduce) */
#ifndef USBDI_QNX_H
#define USBDI_QNX_H
#include "mini_libc.h"
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

typedef struct { u32 vendor, device, dclass, subclass, protocol; } ident_t;
typedef struct { u8 path, devno; u16 generation; ident_t ident; u32 config, iface, alternate; } instancia_t;
typedef struct { u32 nentries; void (*entra)(void *, instancia_t *); void (*sale)(void *, instancia_t *); void *evento; } funcs_t;
typedef struct {
    const char *path; u16 vusb, vusbd; u32 flags; int argc; char **argv;
    u32 evtbufsz; ident_t *ident; funcs_t *funcs; u16 connect_wait; u8 evtprio, reserved[13];
} parm_t;

#define URB_IN       1u
#define URB_OUT      2u
#define URB_CORTA_OK 4u
#define ST_BIEN      0x01000000u
#define ST_TIEMPO    0x04000000u
#define ESPERA_IN    5000u

static struct {
    int (*con)(parm_t *, void **), (*att)(void *, instancia_t *, unsigned, void **), (*det)(void *);
    u8 *(*ep)(void *, int, int, int, int, void **);
    int (*selcfg)(void *, int), (*selif)(void *, int, int);
    int (*openp)(void *, u8 *, void **), (*closep)(void *), (*aborta)(void *);
    void *(*aurb)(void *), *(*alloc)(unsigned);
    int (*sbulk)(void *, u32, void *, u32), (*io)(void *, void *, void (*)(void *, void *, void *), void *, u32), (*ust)(void *, u32 *, u32 *);
} L;

typedef struct { void *urb; volatile int fin; int vuelo; } trans_t;

/* un par de canales bulk abiertos */
typedef struct {
    void *pin, *pout;
    volatile int cortado;            /* el aparato se ha ido: no intentar nada mas */
    int colgado, errores, seguidos;
    u32 lecturas, vacias;            /* terminadas con datos y por tiempo */
    trans_t in, out;
    u8 *bin[2], *bout; int cual;
    u32 tam_in, tam_out;
    const u8 *resto; u32 nresto;
} canal_t;

static void (*g_usb_log)(const char *);
static void di(const char *f, int a, int b)
{
    char t[160];
    snprintf(t, sizeof t, f, a, b);
    if (g_usb_log) g_usb_log(t);
}

static void *usb_carga(void)
{
    void *h = dlopen("libusbdi.so.2", RTLD_NOW);
    if (!h) { di("USB: no carga libusbdi.so.2\n", 0, 0); return NULL; }
#define F(v, n) *(void **)&L.v = dlsym(h, n); if (!L.v) { di("USB: falta " n "\n", 0, 0); return NULL; }
    F(con, "usbd_connect") F(att, "usbd_attach") F(det, "usbd_detach") F(ep, "usbd_endpoint_descriptor")
    F(selcfg, "usbd_select_config") F(selif, "usbd_select_interface") F(openp, "usbd_open_pipe") F(closep, "usbd_close_pipe")
    F(aborta, "usbd_abort_pipe") F(aurb, "usbd_alloc_urb") F(alloc, "usbd_alloc") F(sbulk, "usbd_setup_bulk") F(io, "usbd_io") F(ust, "usbd_urb_status")
#undef F
    return h;
}

/* se conecta a los dos buses; devuelve en cuantos lo ha conseguido */
static int usb_buses(funcs_t *f)
{
    static const char *buses[2] = { "/dev/io-usb/io-usb", "/dev/io-usb/io-usb1" };
    static void *bus[2];
    parm_t p;
    int b, r, ok = 0;
    for (b = 0; b < 2; b++) {
        memset(&p, 0, sizeof p);
        p.path = buses[b]; p.vusb = 0x110; p.vusbd = 0x101; p.funcs = f; p.connect_wait = 2;
        r = L.con(&p, &bus[b]);
        di("USB: bus %d -> %d\n", b, r);
        if (!r) ok++;
    }
    return ok;
}

static int canal_memoria(canal_t *c, u32 tam_in, u32 tam_out)
{
    c->tam_in = tam_in; c->tam_out = tam_out;
    c->in.urb = L.aurb(NULL); c->out.urb = L.aurb(NULL);
    c->bin[0] = (u8 *)L.alloc(tam_in); c->bin[1] = (u8 *)L.alloc(tam_in); c->bout = (u8 *)L.alloc(tam_out);
    if (c->in.urb && c->out.urb && c->bin[0] && c->bin[1] && c->bout) return 1;
    di("USB: sin memoria\n", 0, 0);
    return 0;
}

static void termina(void *urb, void *pipe, void *h) { (void)urb; (void)pipe; __sync_synchronize(); ((trans_t *)h)->fin = 1; }

static int espera(trans_t *t, int ms)
{
    while (!t->fin && ms > 0) { usleep(1000); ms--; }
    __sync_synchronize();
    if (t->fin) t->vuelo = 0;
    return t->fin;
}

static int lanza(trans_t *t, void *pipe, u32 flags, void *buf, u32 len, u32 tiempo)
{
    int r = L.sbulk(t->urb, flags, buf, len);
    if (r) { di("USB: usbd_setup_bulk -> %d\n", r, 0); return r; }
    t->fin = 0; t->vuelo = 1;
    r = L.io(t->urb, pipe, termina, t, tiempo);
    if (r) { static int cnt; t->vuelo = 0; if (cnt++ < 25) di("USB: usbd_io -> %d\n", r, 0); }
    return r;
}

/* espera a que acabe lo que este en marcha; si no acaba ni abortandolo, no se toca nada mas */
static void para(canal_t *c, trans_t *t, void *pipe)
{
    if (!t->vuelo) return;
    if (espera(t, 1)) return;
    L.aborta(pipe);
    if (!espera(t, 3000)) { c->colgado = 1; di("USB: una transferencia no termina; dejo el aparato abierto\n", 0, 0); }
}

static int canal_abre(canal_t *c, void *dev, u8 *ein, u8 *eout)
{
    int r;
    c->pin = c->pout = NULL;
    r = L.openp(dev, eout, &c->pout);
    if (r || !c->pout) { di("USB: usbd_open_pipe %02x -> %d\n", eout[2], r); return 0; }
    r = L.openp(dev, ein, &c->pin);
    if (r || !c->pin) { di("USB: usbd_open_pipe %02x -> %d\n", ein[2], r); L.closep(c->pout); return 0; }
    c->nresto = 0; c->errores = c->seguidos = 0; c->cortado = 0;
    c->in.fin = c->in.vuelo = c->out.fin = c->out.vuelo = 0;
    di("USB: abierto, canales %02x y %02x\n", ein[2], eout[2]);
    return 1;
}
static int canal_cierra(canal_t *c)      /* 1 si ha quedado bien cerrado */
{
    para(c, &c->out, c->pout);
    para(c, &c->in, c->pin);
    if (c->colgado) return 0;
    L.closep(c->pin); L.closep(c->pout);
    return 1;
}

/* tolera=1: si la transferencia se COMPLETA pero el estado no es ST_BIEN, se da por enviada
 * igualmente (la referencia ignora el estado en las escrituras; la lección de la ronda 21 con
 * las lecturas vale también aquí: un estado raro no significa que no se enviara). Solo se falla
 * si la transferencia no llega a completarse (timeout/abort) o fallan setup/io. */
static int canal_escribe2(canal_t *c, const u8 *d, u32 n, int timeout, int tolera)
{
    if (c->colgado || c->cortado) return -1;
    while (n) {
        u32 k = n > c->tam_out ? c->tam_out : n, est = 0, nb = 0;
        memcpy(c->bout, d, k);
        if (lanza(&c->out, c->pout, URB_OUT | URB_CORTA_OK, c->bout, k, (u32)timeout)) return -1;
        if (!espera(&c->out, timeout + 500)) { para(c, &c->out, c->pout); return -1; }
        L.ust(c->out.urb, &est, &nb);
        if (!(est & ST_BIEN)) {
            static int cnt;
            if (cnt++ < 25) di("USB: envio con estado 0x%x, %d bytes\n", (int)est, (int)nb);
            if (!tolera) return -1;      /* el mux conserva su comportamiento; NCM tolera */
        }
        d += k; n -= k;
    }
    return 0;
}
static int canal_escribe(canal_t *c, const u8 *d, u32 n, int timeout) { return canal_escribe2(c, d, n, timeout, 0); }

static int canal_pide(canal_t *c) { return lanza(&c->in, c->pin, URB_IN | URB_CORTA_OK, c->bin[c->cual], c->tam_in, ESPERA_IN); }

static int canal_lee(canal_t *c, u8 *d, u32 n, int timeout)
{
    u32 est = 0, nb = 0;
    if (c->nresto) goto entrega;
    if (c->colgado || c->cortado) return -1;
    if (!c->in.vuelo && !c->in.fin && canal_pide(c)) return -1;
    if (!espera(&c->in, timeout)) return 0;
    L.ust(c->in.urb, &est, &nb);
    c->in.fin = 0;
    c->resto = c->bin[c->cual];
    c->nresto = nb > c->tam_in ? c->tam_in : nb;
    if (!(est & (ST_BIEN | ST_TIEMPO))) {
        /* si trae datos se aprovechan: quien lee sabe si estan bien (ronda 21: estado 0xfffc19 con el buffer lleno;
         * tirarlos rompio la sesion) */
        if (c->errores < 40) di("USB: lectura con estado 0x%x, %d bytes\n", (int)est, (int)nb);
        c->errores++;
        if (++c->seguidos >= 5) { c->nresto = 0; return -1; }
    } else if (nb) { c->seguidos = 0; c->lecturas++; } else c->vacias++;
    c->cual ^= 1;                        /* seguir recibiendo mientras se reparte lo que ha llegado */
    if (canal_pide(c)) return -1;
    if (!c->nresto) return 0;
entrega:
    if (n > c->nresto) n = c->nresto;
    memcpy(d, c->resto, n);
    c->resto += n; c->nresto -= n;
    return (int)n;
}
#endif
