/* SPDX-License-Identifier: GPL-3.0-or-later -- ver ckl_transport_qnx.h y las reglas de usbdi_qnx.h */
#include "usbdi_qnx.h"
#include "ckl_transport_qnx.h"

#define TAM_IN       49152u              /* el packet_max que se pide al adaptador en OPEN */
#define TAM_OUT      16384u

struct ckl_qnx {
    /* lo escriben los avisos de la libreria */
    void *volatile conn; instancia_t inst; volatile int hay, version;
    /* adaptador abierto */
    void *dev;
    canal_t c;
};
static ckl_qnx *Q;                       /* los avisos no llevan contexto */

static void entra(void *conn, instancia_t *i)
{
    if ((i->ident.vendor & 0xffff) != CKL_USB_VID) return;
    Q->c.cortado = 1;                    /* lo que hubiera abierto era de antes */
    Q->inst = *i; Q->conn = conn;
    __sync_synchronize();
    Q->version++; Q->hay = 1;
}
static void sale(void *conn, instancia_t *i)
{
    (void)conn;
    if ((i->ident.vendor & 0xffff) == CKL_USB_VID && i->path == Q->inst.path && i->devno == Q->inst.devno) { Q->hay = 0; Q->c.cortado = 1; }
}

static int escribe(void *c, const uint8_t *d, size_t n, int timeout) { return canal_escribe(&((ckl_qnx *)c)->c, d, (u32)n, timeout); }
static int lee(void *c, uint8_t *d, size_t n, int timeout) { return canal_lee(&((ckl_qnx *)c)->c, d, (u32)n, timeout); }

ckl_qnx *ckl_qnx_inicia(void (*log)(const char *))
{
    static funcs_t funcs = { 3, entra, sale, NULL };
    static ckl_qnx uno;
    Q = &uno;
    memset(Q, 0, sizeof *Q);
    g_usb_log = log;
    /* en este orden: la memoria la prepara usbd_connect */
    return usb_carga() && usb_buses(&funcs) && canal_memoria(&Q->c, TAM_IN, TAM_OUT) ? Q : NULL;
}

int ckl_qnx_abre(ckl_qnx *q, ckl_transport *t)
{
    void *nodo = NULL;
    u8 *ein = NULL, *eout = NULL;
    instancia_t mia;
    int a, r, v;
    if (q->c.colgado || !q->hay) return 0;
    v = q->version;
    __sync_synchronize();
    mia = q->inst;
    di("USB: adaptador %04x:%04x\n", (int)(mia.ident.vendor & 0xffff), (int)(mia.ident.device & 0xffff));
    r = L.att(q->conn, &mia, 0, &q->dev);
    if (r || !q->dev) { di("USB: usbd_attach -> %d\n", r, 0); q->hay = 0; return 0; }
    for (a = 1; a < 32; a++) {
        u8 *e = (a & 15) ? L.ep(q->dev, 1, 0, 0, (a & 16) ? 0x80 | (a & 15) : a, &nodo) : NULL;
        if (!e || (e[3] & 3) != 2) continue;
        if (e[2] & 0x80) { if (!ein) ein = e; } else if (!eout) eout = e;
    }
    if (!ein || !eout) { di("USB: no encuentro los dos canales bulk\n", 0, 0); goto mal; }
    r = L.selcfg(q->dev, 1); a = L.selif(q->dev, 0, 0);
    if (r || a) { di("USB: select_config -> %d, select_interface -> %d\n", r, a); goto mal; }
    if (!canal_abre(&q->c, q->dev, ein, eout)) goto mal;
    if (!q->hay || q->version != v) q->c.cortado = 1;      /* se ha ido mientras se abria */
    t->ctx = q; t->write = escribe; t->read = lee;
    return 1;
mal:
    L.det(q->dev); q->dev = NULL;
    if (q->version == v) q->hay = 0;     /* no insistir hasta que lo desenchufen y vuelva */
    return 0;
}

void ckl_qnx_cierra(ckl_qnx *q)
{
    if (!q->dev) return;
    if (!canal_cierra(&q->c)) return;
    L.det(q->dev);
    q->dev = NULL;
    di("USB: adaptador cerrado\n", 0, 0);
}
