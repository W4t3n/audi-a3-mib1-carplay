/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - carplay_usb_qnx.c
 * Abre el "Apple USB Multiplexor" (ff/fe/02) de la CONFIGURACION 6 del iPhone, que
 * es la de CarPlay nativo (multiplexor + CDC-NCM), confirmada en el coche (N3, 28-12):
 *   config 6, interfaz 1 (ff/fe/02): bulk OUT 0x04, bulk IN 0x85.
 * Sobre ese canal corre lockdown (src/pareja) y, tras confiar, el servicio carkit e iAP2.
 *
 * Reutiliza las primitivas probadas en el coche de usbdi_qnx.h y sigue la misma danza de
 * attach + orden 0x52 + reconexion que iphone_qnx.c (espejo), pero anclada en la config 6
 * (que NO tiene interfaz de pantalla, por eso hace falta una variante). */
#include "usbdi_qnx.h"
#include "carplay_usb_qnx.h"

#define VID_APPLE 0x05ac
#define SUB_MUX   0xfe       /* Apple USB Multiplexor */
#define CLS_CDC_DATA 0x0a    /* CDC Data (la interfaz de datos NCM) */
#define CFG_CARPLAY 6
#define TAM 4096u            /* igual que el espejo */
#define TAMN 16384u          /* NTB de entrada: la referencia fija 16384 */

static u8 *(*l_dev)(void *, void **), *(*l_cfg)(void *, int, void **), *(*l_ifc)(void *, int, int, int, void **);
static int (*l_svend)(void *, u32, u16, u16, u16, u16, void *, u32), (*l_reset)(void *), (*l_limpia)(void *);
static char *(*l_string)(void *, int, int);                 /* usbd_string: cadena ASCII por índice */
static u8 *(*l_parse)(void *, void *, int, int, void **);   /* usbd_parse_descriptors */
static int (*l_sint)(void *, u32, void *, u32);             /* usbd_setup_interrupt */

/* interfaz de control NCM (para leer la notificación "red conectada") */
static void *DNC, *pint, *urb_int, *buf_int;

typedef struct { int cfg, iface, alt; } sitio_t;
static canal_t MUX;
static void *D;
static sitio_t s_mux;
static const char *g_fallo;

/* canal de datos NCM (config 6): su aparato, su sitio, su MAC y estado */
static canal_t NCM;
static void *DN;
static sitio_t s_ncm;
static int s_ncm_ctrl = -1;             /* interfaz de control NCM (clase 02/0d) = datos-1 */
static unsigned char g_mac[6];
static int g_mac_ok;
static int g_ncm_listo;

static void *volatile g_conn; static instancia_t g_inst;
static volatile int g_hay, g_version, g_salidas, g_salidas_al_abrir, g_alguna;
static long g_t_ini; static volatile long g_t_primera;
static long ms_(void) { struct timespec t; clock_gettime(0, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }

static void entra(void *conn, instancia_t *i)
{
    if ((i->ident.vendor & 0xffff) != VID_APPLE) return;
    di("USB: ENTRA iPhone cfg %d", (int)i->config, 0);
    di(" interfaz %d\n", (int)i->iface, 0);
    if (!g_hay || !i->iface || i->devno != g_inst.devno || i->path != g_inst.path) { g_inst = *i; g_conn = conn; }
    if (!g_alguna) g_t_primera = ms_();
    __sync_synchronize();
    g_version++; g_hay = g_alguna = 1;
}
static void sale(void *conn, instancia_t *i)
{
    (void)conn;
    if ((i->ident.vendor & 0xffff) != VID_APPLE) return;
    g_salidas++;
    if (i->devno == g_inst.devno && i->path == g_inst.path) g_hay = 0;
}
static funcs_t funcs = { 3, entra, sale, NULL };

int cpusb_inicia(void (*log)(const char *))
{
    void *h;
    g_usb_log = log; g_t_ini = ms_();
    h = usb_carga();
    if (!h) return 0;
    *(void **)&l_dev = dlsym(h, "usbd_device_descriptor");
    *(void **)&l_cfg = dlsym(h, "usbd_configuration_descriptor");
    *(void **)&l_ifc = dlsym(h, "usbd_interface_descriptor");
    *(void **)&l_svend = dlsym(h, "usbd_setup_vendor");
    *(void **)&l_reset = dlsym(h, "usbd_reset_device");
    *(void **)&l_limpia = dlsym(h, "usbd_reset_pipe");
    *(void **)&l_string = dlsym(h, "usbd_string");
    *(void **)&l_parse = dlsym(h, "usbd_parse_descriptors");
    *(void **)&l_sint = dlsym(h, "usbd_setup_interrupt");
    if (!l_dev || !l_cfg || !l_ifc || !l_svend) { di("USB: faltan funciones\n", 0, 0); return 0; }
    if (!usb_buses(&funcs) || !canal_memoria(&MUX, TAM, TAM)) return 0;
    if (!canal_memoria(&NCM, TAMN, TAMN)) return 0;
    di("USB: listo (CarPlay)\n", 0, 0);
    return 1;
}
const char *cpusb_fallo(void) { return g_fallo ? g_fallo : "?"; }

/* orden de control del fabricante sin datos (0x52 modo normal), por el canal 0 */
static int orden(void *dev, u16 pet, u16 valor, u16 indice)
{
    static void *urb, *nada;
    void *nodo = NULL, *pipe = NULL;
    u8 *d = l_dev(dev, &nodo);
    int r;
    if (!urb) { urb = L.aurb(NULL); nada = L.alloc(64); }
    if (!d || !urb || !nada) return -1;
    r = L.openp(dev, d, &pipe);
    if (r || !pipe) { di("USB: canal de control -> %d\n", r, 0); return -1; }
    r = l_svend(urb, URB_OUT, pet, 0x40, valor, indice, nada, 0);
    if (!r) r = L.io(urb, pipe, NULL, NULL, 2000);
    di("USB: orden 0x%x indice %d\n", pet, indice);
    L.closep(pipe);
    return r;
}

/* Pide el modo CarPlay EXACTAMENTE como usb_abre (que revelo la config 6 en N3):
 * peticion de proveedor 0x52, IN, tipo 0xc0, valor 0, indice 4, leyendo 1 byte. */
static int pide_carplay(void *dev)
{
    static void *urb, *buf;
    void *nodo = NULL, *pipe = NULL;
    u8 *d = l_dev(dev, &nodo);
    u32 est = 0, nb = 0;
    int r;
    if (!urb) { urb = L.aurb(NULL); buf = L.alloc(8); }
    if (!d || !urb || !buf) return -1;
    r = L.openp(dev, d, &pipe);
    if (r || !pipe) { di("USB: canal de control -> %d\n", r, 0); return -1; }
    r = l_svend(urb, URB_IN | URB_CORTA_OK, 0x52, 0xc0, 0, 4, buf, 1);
    if (!r) r = L.io(urb, pipe, NULL, NULL, 2000);
    L.ust(urb, &est, &nb);
    di("USB: 0x52 (CarPlay) estado 0x%x", (int)est, 0);
    di(" bytes %d\n", (int)nb, 0);
    L.closep(pipe);
    return r;
}

/* localiza la interfaz ff/SUB en la configuracion dada y sus dos endpoints bulk */
static int busca(void *dev, int sub, int cfg, sitio_t *s, u8 **ein, u8 **eout)
{
    void *nodo = NULL;
    u8 *d = l_dev(dev, &nodo), *c, *i, *e;
    int nc = d ? d[17] : 0, k, j, l, a;
    for (k = 1; k <= nc && k < 9; k++) {
        c = l_cfg(dev, k, &nodo);
        if (!c || (cfg && c[5] != cfg)) continue;
        for (j = 0; j < 8; j++) for (l = 0; l < 4; l++) {
            i = l_ifc(dev, c[5], j, l, &nodo);
            if (!i) break;
            if (i[5] != 0xff || i[6] != sub) continue;
            *ein = *eout = NULL;
            for (a = 1; a < 32; a++) {
                e = (a & 15) ? L.ep(dev, c[5], j, l, (a & 16) ? 0x80 | (a & 15) : a, &nodo) : NULL;
                if (!e || (e[3] & 3) != 2) continue;
                if (e[2] & 0x80) { if (!*ein) *ein = e; } else if (!*eout) *eout = e;
            }
            if (!*ein || !*eout) continue;
            s->cfg = c[5]; s->iface = j; s->alt = l;
            return nc;
        }
    }
    return 0;
}

/* abre el aparato POR la interfaz del multiplexor y la activa */
static void *abre_por(const sitio_t *s)
{
    instancia_t mia;
    void *dev = NULL;
    int r, a;
    memcpy(&mia, &g_inst, sizeof mia);
    mia.config = (u32)s->cfg; mia.iface = (u32)s->iface; mia.alternate = (u32)s->alt;
    mia.ident.dclass = 0xff; mia.ident.subclass = SUB_MUX; mia.ident.protocol = 2;
    r = L.att(g_conn, &mia, 0, &dev);
    di("USB: attach por la interfaz %d -> %d\n", s->iface, r);
    if (r || !dev) return NULL;
    a = L.selif(dev, s->iface, s->alt);
    di("USB: select_interface(%d) -> %d\n", s->iface, a);
    if (a && s->alt) { L.det(dev); return NULL; }
    return dev;
}

int cpusb_abre(void)
{
    static int ordenes, intentos; static long t_vista; static int vista = -1;
    instancia_t mia;
    u8 *ein = NULL, *eout = NULL;
    void *dev = NULL;
    int r, k;

    if (MUX.colgado) { g_fallo = "una transferencia USB se ha quedado colgada"; return -1; }
    if (D) return 1;
    if (g_version != vista) { vista = g_version; t_vista = ms_(); }
    if (!g_hay) return 0;
    if (ms_() - t_vista < (ordenes ? 150 : 1500)) return 0;

    g_salidas_al_abrir = g_salidas;
    memcpy(&mia, &g_inst, sizeof mia);
    r = L.att(g_conn, &mia, 0, &dev);
    if (r || !dev) {
        usleep(300000);
        if (++intentos > 20) { g_fallo = "no puedo abrir el iPhone (lo tiene la MMI)"; return -1; }
        return 0;
    }
    /* ¿esta ya el multiplexor de la config 6? */
    if (!busca(dev, SUB_MUX, CFG_CARPLAY, &s_mux, &ein, &eout)) {
        u8 *d = l_dev(dev, &(void *){ NULL });
        di("USB: %d configuraciones, sin multiplexor en la 6; pido 0x52\n", d ? d[17] : 0, 0);
        if (ordenes >= 4) { L.det(dev); g_fallo = "el iPhone no expone la config 6 (CarPlay)"; return -1; }
        ordenes++;
        pide_carplay(dev);               /* IN, indice 4: revela la config 6 (como usb_abre en N3) */
        L.det(dev);
        return 0;
    }
    di("USB: multiplexor en config %d, interfaz %d\n", s_mux.cfg, s_mux.iface);
    /* selecciona la config 6 si no es la activa */
    if ((int)mia.config != s_mux.cfg) {
        r = L.selcfg(dev, s_mux.cfg);
        di("USB: select_config(%d) -> %d\n", s_mux.cfg, r);
        if (!r) g_inst.config = (u32)s_mux.cfg;
        L.det(dev);
        /* reconectar: a una conexion nueva le cuentan las interfaces de la config nueva */
        usb_buses(&funcs);
        for (k = 0; k < 20 && !g_hay; k++) usleep(50000);
        return 0;
    }
    L.det(dev);
    D = abre_por(&s_mux);
    if (D && (!busca(D, SUB_MUX, CFG_CARPLAY, &s_mux, &ein, &eout) || !canal_abre(&MUX, D, ein, eout))) { L.det(D); D = NULL; }
    if (!D) {
        usleep(200000);
        if (++intentos > 12) { g_fallo = "no puedo abrir el multiplexor de la config 6"; return -1; }
        return 0;
    }
    ordenes = intentos = 0;
    di("USB: multiplexor de CarPlay abierto\n", 0, 0);
    return 1;
}

/* ---- Enlace de red CDC-NCM de la config 6 (paso N6) -------------------------------
 * La función NCM del iPhone: interfaz de control (clase 02/0d) e interfaz de datos
 * (clase 0a). CarPlay corre IPv6 link-local sobre ella. Antes de usar los pipes bulk hay
 * que: pedir los parámetros NTB, elegir el formato NTB de 16 bits (si no, el iPhone manda
 * bloques "ncmx"/"ncxr" que no son NTB16) y fijar el tamaño de entrada. La MAC es la del
 * descriptor funcional iMACAddress. Hechos del protocolo tomados de la referencia GPL
 * jayjay3071/nbt-android-auto (cp_usb.c / cp_ncm.c), con implementación propia. */

/* petición de clase a la interfaz de control NCM (bmRequestType 0x21 OUT / 0xa1 IN). */
static int ncm_ctrl_req(void *dev, int in, u16 req, u16 val, u16 idx, void *buf, u16 len)
{
    static void *urb;
    void *nodo = NULL, *pipe = NULL;
    u8 *d = l_dev(dev, &nodo);
    u32 est = 0, nb = 0;
    int r;
    if (!urb) urb = L.aurb(NULL);
    if (!d || !urb) return -1;
    r = L.openp(dev, d, &pipe);
    if (r || !pipe) return -1;
    r = l_svend(urb, in ? (URB_IN | URB_CORTA_OK) : URB_OUT, req, in ? 0xa1 : 0x21, val, idx, buf, len);
    if (!r) r = L.io(urb, pipe, NULL, NULL, 2000);
    L.ust(urb, &est, &nb);
    L.closep(pipe);
    if (r) return -1;
    return in ? (int)nb : 0;
}

/* lee un descriptor de cadena (UTF-16LE) a ASCII. Devuelve longitud, -1 si falla. */
static int lee_string(void *dev, int idx, char *out, int max)
{
    static void *urb, *buf;
    void *nodo = NULL, *pipe = NULL;
    u8 *d = l_dev(dev, &nodo), *b;
    u32 est = 0, nb = 0;
    int r, i, n;
    if (!urb) { urb = L.aurb(NULL); buf = L.alloc(256); }
    if (!d || !urb || !buf || idx <= 0) return -1;
    r = L.openp(dev, d, &pipe);
    if (r || !pipe) return -1;
    r = l_svend(urb, URB_IN | URB_CORTA_OK, 0x06, 0x80, (u16)(0x0300 | idx), 0x0409, buf, 255);
    if (!r) r = L.io(urb, pipe, NULL, NULL, 2000);
    L.ust(urb, &est, &nb);
    L.closep(pipe);
    if (r || nb < 2) return -1;
    b = buf; n = b[0]; if (n > (int)nb) n = (int)nb;
    for (i = 0; 2 + 2 * i < n && i < max - 1; i++) out[i] = (char)b[2 + 2 * i];
    out[i] = 0;
    return i;
}

static int hexv(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Lee la MAC (iMACAddress) como la referencia: del nodo del interfaz de control NCM se
 * recorren los descriptores CS_INTERFACE (0x24); el funcional Ethernet (subtipo 0x0f) da el
 * índice de cadena iMACAddress, que se lee con usbd_string. Si no se puede, MAC de reserva. */
static void lee_mac(void *dev)
{
    void *ifc_node = NULL, *node = NULL;
    u8 *d;
    const char *s = NULL;
    int k, i, n = 0;
    g_mac_ok = 0;
    if (l_parse && l_string && l_ifc(dev, s_ncm.cfg, s_ncm_ctrl, 0, &ifc_node)) {
        for (k = 0; (d = l_parse(dev, ifc_node, 0x24, k, &node)) != NULL; k++) {
            if (d[0] < 4 || d[2] != 0x0f || !d[3]) continue;     /* funcional Ethernet -> iMACAddress */
            di("USB: NCM iMACAddress indice %d\n", d[3], 0);
            s = l_string(dev, d[3], 0);
            break;
        }
    }
    if (s) { while (s[n]) n++; }
    if (s && n >= 12) {
        for (i = 0; i < 6; i++) {
            int a = hexv(s[2 * i]), b = hexv(s[2 * i + 1]);
            if (a < 0 || b < 0) { g_mac_ok = 0; break; }
            g_mac[i] = (unsigned char)((a << 4) | b);
            g_mac_ok = 1;
        }
    }
    if (!g_mac_ok) {
        g_mac[0] = 0x02; g_mac[1] = 0x4e; g_mac[2] = 0x42;
        g_mac[3] = 0x54; g_mac[4] = 0x00; g_mac[5] = 0x09;   /* reserva: AVISAMOS */
        di("USB: NCM SIN iMACAddress, uso MAC de reserva\n", 0, 0);
    }
    di("USB: NCM MAC %02x", g_mac[0], 0); di(":%02x", g_mac[1], 0); di(":%02x", g_mac[2], 0);
    di(":%02x", g_mac[3], 0); di(":%02x", g_mac[4], 0); di(":%02x\n", g_mac[5], 0);
}

/* Localiza la interfaz de datos CDC (clase 0x0a) de la config 6 y sus dos endpoints bulk. */
static int busca_ncm(void *dev, int cfg, sitio_t *s, u8 **ein, u8 **eout)
{
    void *nodo = NULL;
    u8 *c, *i, *e;
    int j, l, a;
    c = l_cfg(dev, cfg, &nodo);
    if (!c) return 0;
    for (j = 0; j < 12; j++) for (l = 0; l < 4; l++) {
        i = l_ifc(dev, cfg, j, l, &nodo);
        if (!i) break;
        if (i[5] != CLS_CDC_DATA) continue;
        *ein = *eout = NULL;
        for (a = 1; a < 32; a++) {
            e = (a & 15) ? L.ep(dev, cfg, j, l, (a & 16) ? 0x80 | (a & 15) : a, &nodo) : NULL;
            if (!e || (e[3] & 3) != 2) continue;
            if (e[2] & 0x80) { if (!*ein) *ein = e; } else if (!*eout) *eout = e;
        }
        if (!*ein || !*eout) continue;       /* la alt 0 de NCM no tiene bulk: seguimos */
        s->cfg = cfg; s->iface = j; s->alt = l;
        return 1;
    }
    return 0;
}

/* attach a una interfaz NCM (control o datos) y la activa (alt elegido). El ident se toma
 * del descriptor real (leído con el multiplexor ya abierto), como hizo abre_por con el mux. */
static void *abre_ncm(const sitio_t *s)
{
    instancia_t mia;
    void *dev = NULL, *nodo = NULL;
    u8 *i = (D ? l_ifc(D, s->cfg, s->iface, s->alt, &nodo) : NULL);
    int r, a;
    memcpy(&mia, &g_inst, sizeof mia);
    mia.config = (u32)s->cfg; mia.iface = (u32)s->iface; mia.alternate = (u32)s->alt;
    mia.ident.dclass = i ? i[5] : CLS_CDC_DATA; mia.ident.subclass = i ? i[6] : 0; mia.ident.protocol = i ? i[7] : 0;
    r = L.att(g_conn, &mia, 0, &dev);
    di("USB: NCM attach interfaz %d -> %d\n", s->iface, r);
    if (r || !dev) return NULL;
    a = L.selif(dev, s->iface, s->alt);
    di("USB: NCM select_interface(%d) -> %d\n", s->iface, a);
    if (a && s->alt) { L.det(dev); return NULL; }
    return dev;
}

/* Abre el endpoint de interrupción de la interfaz de control NCM, para leer la notificación
 * "NetworkConnection" (red conectada). La referencia lo hace; puede ser lo que active el
 * endpoint de datos del iPhone. Se ATTACHEA la iface de control y NO se suelta (soltarla
 * mataba el multiplexor). */
static void ncm_notif_abre(void)
{
    void *nodo = NULL;
    u8 *e = NULL, *ee;
    int a;
    if (DNC || !l_sint) return;
    DNC = abre_ncm(&(sitio_t){ CFG_CARPLAY, s_ncm_ctrl, 0 });
    if (!DNC) { di("USB: NCM sin attach de control (sin notificaciones)\n", 0, 0); return; }
    for (a = 1; a < 32; a++) {
        ee = L.ep(DNC, CFG_CARPLAY, s_ncm_ctrl, 0, (a & 16) ? 0x80 | (a & 15) : a, &nodo);
        if (ee && (ee[3] & 3) == 3 && (ee[2] & 0x80)) { e = ee; break; }   /* interrupt IN */
    }
    if (!e) { di("USB: NCM control sin endpoint de interrupcion\n", 0, 0); return; }
    if (L.openp(DNC, e, &pint) || !pint) { di("USB: NCM no abre interrupcion\n", 0, 0); pint = NULL; return; }
    urb_int = L.aurb(NULL); buf_int = L.alloc(64);
    di("USB: NCM interrupcion EP %02x abierta\n", e[2], 0);
}

/* Notificaciones de la interfaz de control. Hasta que entra la primera trama se lee como en la prueba que
 * conectó (síncrona, 60 ms por vuelta); después, una lectura que se queda esperando y no frena el vídeo. */
static trans_t t_int; static int g_int_suelta;
static void notif_dice(void)
{
    static int n;
    u32 est = 0, nb = 0;
    u8 *b = buf_int;
    L.ust(urb_int, &est, &nb);
    if (nb >= 4 && n++ < 10) { di("USB: NCM aviso %02x", b[1], 0); di(" valor %d\n", b[2], 0); }      /* 00 = red conectada (valor 1) */
}
int cpusb_ncm_notif(void)
{
    if (!pint || !urb_int || !buf_int) return 0;
    if (!g_int_suelta) {
        if (l_sint(urb_int, URB_IN | URB_CORTA_OK, buf_int, 64) || L.io(urb_int, pint, NULL, NULL, 60)) return 0;
        notif_dice();
        return 1;
    }
    if (t_int.vuelo) { if (!t_int.fin) return 0; t_int.vuelo = 0; notif_dice(); }
    if (l_sint(urb_int, URB_IN | URB_CORTA_OK, buf_int, 64)) return 0;
    t_int.fin = 0; t_int.vuelo = 1;
    if (L.io(urb_int, pint, termina, &t_int, 5000)) t_int.vuelo = 0;
    return 0;
}
void cpusb_ncm_viva(void) { g_int_suelta = 1; }

/* Trae el enlace NCM: hay que tener ya abierto el multiplexor (config 6 activa).
 * 1 = enlace NCM listo, 0 = aún no, -1 = fallo.
 * IMPORTANTE (lección del coche 28-12): NO se hace attach/detach de la interfaz de control
 * (iface 3); eso dejaba muerto el pipe del multiplexor (usbd_io -> 19 ENODEV en bucle) y el
 * iPhone dejaba de hablar. Hacemos TODO sobre la interfaz de DATOS (iface 4): peticiones de
 * clase por su canal 0 (EP0 es del dispositivo, el índice apunta a la iface de control), en
 * alt 0 (como cdc_ncm de Linux), y luego pasamos a alt 1 y abrimos los pipes bulk. */
int cpusb_ncm_abre(void)
{
    static int intentos;
    u8 *ein = NULL, *eout = NULL, par[28], v16[4];
    int a, n;

    if (g_ncm_listo) return 1;
    if (!D) return 0;                         /* primero el multiplexor */
    /* localizamos la interfaz de datos (clase 0a) y su alt con bulk, leyendo con el mux (solo lectura) */
    if (!busca_ncm(D, CFG_CARPLAY, &s_ncm, &ein, &eout)) {
        if (++intentos > 8) { g_fallo = "no encuentro la interfaz de datos NCM en la config 6"; return -1; }
        usleep(100000);
        return 0;
    }
    s_ncm_ctrl = s_ncm.iface - 1;             /* control = datos-1 (índice de las peticiones de clase) */
    di("USB: NCM datos iface %d alt %d\n", s_ncm.iface, s_ncm.alt);
    di("USB: NCM control iface %d\n", s_ncm_ctrl, 0);

    /* Preparación NCM por EP0 SOBRE EL HANDLE DEL MULTIPLEXOR (D), como la referencia
     * (ncm_parameters(mux_dev)): GET_NTB_PARAMETERS (0x80), formato de 16 bits (0x84, valor 0),
     * SET_NTB_INPUT_SIZE (0x86, 16384). El índice apunta a la iface de control. */
    n = ncm_ctrl_req(D, 1, 0x80, 0, (u16)s_ncm_ctrl, par, sizeof par);
    di("USB: NCM parametros %d bytes\n", n, 0);
    di("USB: NCM formato 16b -> %d\n", ncm_ctrl_req(D, 0, 0x84, 0, (u16)s_ncm_ctrl, NULL, 0), 0);
    v16[0] = 0x00; v16[1] = 0x40; v16[2] = 0; v16[3] = 0;       /* 16384 LE */
    di("USB: NCM tam entrada 16384 -> %d\n", ncm_ctrl_req(D, 0, 0x86, 0, (u16)s_ncm_ctrl, v16, 4), 0);
    lee_mac(D);

    /* attach a la interfaz de DATOS en su alt con endpoints y abrir los pipes bulk */
    DN = abre_ncm(&s_ncm);                    /* abre_ncm hace attach + select_interface(alt) */
    (void)a;
    if (!DN || !busca_ncm(DN, CFG_CARPLAY, &s_ncm, &ein, &eout) || !canal_abre(&NCM, DN, ein, eout)) {
        if (DN) L.det(DN);
        DN = NULL;
        if (++intentos > 12) { g_fallo = "no puedo abrir los pipes bulk de NCM"; return -1; }
        usleep(150000);
        return 0;
    }
    /* diagnóstico de los endpoints (para descartar que el OUT esté mal descrito) */
    if (eout) { di("USB: NCM OUT attr %02x", eout[3], 0); di(" maxpkt %d\n", eout[4] | (eout[5] << 8), 0); }
    if (ein)  { di("USB: NCM IN  attr %02x", ein[3], 0);  di(" maxpkt %d\n", ein[4] | (ein[5] << 8), 0); }
    /* el endpoint de salida puede quedar "atascado" (STALL) tras elegir la alt: lo limpiamos
     * antes de usarlo. En el coche se vio OUT fallando (0x6000000) mientras IN leía bien. */
    if (l_limpia && NCM.pout) { int z = l_limpia(NCM.pout); di("USB: NCM reset pipe OUT -> %d\n", z, 0); }
    /* notificaciones de la interfaz de control (red conectada): como la referencia */
    ncm_notif_abre();
    g_ncm_listo = 1;
    intentos = 0;
    di("USB: enlace NCM abierto (OUT %02x, IN %02x)\n", eout ? eout[2] : 0, ein ? ein[2] : 0);
    return 1;
}

const unsigned char *cpusb_ncm_mac(void) { return g_mac; }
int cpusb_ncm_hay(void) { return g_ncm_listo; }
int cpusb_ncm_lee(unsigned char *d, unsigned n, int timeout) { return DN ? canal_lee(&NCM, d, n, timeout) : -1; }
int cpusb_ncm_escribe(const unsigned char *d, unsigned n)
{
    int r, i;
    if (!DN) return -1;
    /* Mientras el iPhone no ha subido su lado no recoge nada y la escritura caduca (0x6000000): entonces, un solo
     * intento corto. lwIP repite lo que haga falta. */
    for (i = 0; i < (g_int_suelta ? 3 : 1); i++) {
        r = canal_escribe(&NCM, d, n, g_int_suelta ? 1000 : 300);
        if (!r) return 0;
        if (NCM.colgado) return -1;
        if (l_limpia && NCM.pout) l_limpia(NCM.pout);
        usleep(10000);
    }
    return r;
}

int cpusb_lee(void *yo, uint8_t *d, unsigned n, int timeout) { (void)yo; return D ? canal_lee(&MUX, d, n, timeout) : -1; }
int cpusb_escribe(void *yo, const uint8_t *d, unsigned n)
{
    int r = -1, i;
    (void)yo;
    if (!D) return -1;
    /* El estado de error 0x02xxxxxx es transitorio (como lo trata la referencia): se espera
     * un poco y se reintenta la MISMA escritura (0 bytes enviados, no hay nada a medias). */
    /* 0x2000005 = el iPhone no ha contestado. Con 6 intentos no bastaba: cuatro conexiones seguidas perdidas en el
     * coche (29-12). Se insiste hasta unos 4 s, y se para si el iPhone ya no esta. */
    for (i = 0; i < 70; i++) {
        r = canal_escribe(&MUX, d, n, 2000);
        if (!r) return 0;
        if (MUX.colgado || !g_hay) return -1;
        usleep(i < 10 ? 20000 : 50000);
    }
    di("USB: escritura sigue fallando tras reintentos\n", 0, 0);
    return r;
}
unsigned cpusb_ahora(void) { return (unsigned)ms_(); }
int cpusb_hay(void) { return g_hay; }

void cpusb_suelta(int normal)
{
    if (pint && t_int.vuelo && !espera(&t_int, 1)) { L.aborta(pint); if (!espera(&t_int, 3000)) { D = NULL; return; } }
    if (pint) { L.closep(pint); pint = NULL; }
    if (DNC) { L.det(DNC); DNC = NULL; }
    if (DN) { canal_cierra(&NCM); L.det(DN); DN = NULL; g_ncm_listo = 0; }
    if (!D) return;
    if (!canal_cierra(&MUX)) { D = NULL; return; }
    if (normal) orden(D, 0x52, 0, 0);     /* volver al modo normal */
    L.det(D);
    D = NULL;
    di("USB: multiplexor cerrado\n", 0, 0);
}
