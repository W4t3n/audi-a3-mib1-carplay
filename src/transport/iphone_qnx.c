/* SPDX-License-Identifier: GPL-3.0-or-later -- ver iphone_qnx.h y las reglas de usbdi_qnx.h
 *
 * El iPhone avisa una vez por interfaz, y al enchufarlo entra y sale solo un par de veces (la MMI le
 * cambia la configuracion). Por eso los avisos solo se apuntan; lo que manda es si responde.
 *
 * Visto en el coche (ronda 17): el iPhone obedece la orden 0x52 y usbd_select_config(5) funciona, pero
 * usbd_select_interface da EPERM (1) si no es la interfaz con la que se ha hecho usbd_attach: hay que
 * abrir el aparato POR la interfaz del modo pantalla. Al cambiar de configuracion la MMI no avisa de las
 * interfaces nuevas a quien ya estaba conectado; a una conexion nueva si se las cuenta. */
#include "usbdi_qnx.h"
#include "iphone_qnx.h"

#define VID_APPLE    0x05ac
#define TAM_IN       4096u               /* una sola pieza para el controlador USB: con mas, un mensaje corto puede perder el siguiente */
#define TAM_OUT      4096u
#define ACTIVA       2u                  /* indice de la orden 0x52 */
#define NORMAL       0u
#define MAX_ORDENES  3

static u8 *(*l_dev)(void *, void **), *(*l_cfg)(void *, int, void **), *(*l_ifc)(void *, int, int, int, void **);
static int (*l_reset)(void *);
static int (*l_svend)(void *, u32, u16, u16, u16, u16, void *, u32), (*l_limpia)(void *);

/* El aparato se abre dos veces a la vez, una por cada interfaz, como hacen los programas de la MMI: primero la
 * de gestion (FF/FE: confianza) y despues la de pantalla (FF/2A). */
typedef struct { int cfg, iface, alt, prot, sub; } sitio_t;
static canal_t C, G;                     /* pantalla y gestion */
static void *D, *DG;                     /* aparato abierto por cada una */
static sitio_t s_pan, s_ges;             /* donde estan */
static const char *g_fallo;
static int g_forzar;                     /* elegir otra vez la configuracion aunque ya sea la activa */

/* lo escriben los avisos (en otro hilo) */
static void *volatile g_conn; static instancia_t g_inst;                 /* por donde abrirlo en general */
static void *volatile g_pconn; static instancia_t g_pinst; static volatile int g_phay;   /* la interfaz de pantalla, si la anuncian */
static void *volatile g_gconn; static instancia_t g_ginst; static volatile int g_ghay;   /* la de gestion, si la anuncian en ese modo */
static volatile int g_hay, g_version, g_salidas, g_alguna, g_salidas_al_abrir;

static int g_otro, g_otro_base; static long g_t_ini; static volatile long g_t_primera;
static long ms(void) { struct timespec t; clock_gettime(0, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }

static void entra(void *conn, instancia_t *i)
{
    if ((i->ident.vendor & 0xffff) != VID_APPLE) return;
    di("USB: ENTRA iPhone, aparato %d, configuracion %d", i->devno, (int)i->config);
    di(", interfaz %d clase %02x\n", (int)i->iface, (int)i->ident.dclass);
    /* un aviso por interfaz: mejor abrirlo por la 0, que la del mando (HID) la coge la MMI */
    if (!g_hay || !i->iface || i->devno != g_inst.devno || i->path != g_inst.path) { g_inst = *i; g_conn = conn; }
    if ((i->ident.dclass & 0xff) == 0xff && (i->ident.subclass & 0xff) == 0x2a) { g_pinst = *i; g_pconn = conn; g_phay = 1; }
    if ((i->ident.dclass & 0xff) == 0xff && (i->ident.subclass & 0xff) == 0xfe && i->config >= 5) { g_ginst = *i; g_gconn = conn; g_ghay = 1; }
    if (!g_alguna) g_t_primera = ms();
    __sync_synchronize();
    g_version++; g_hay = g_alguna = 1;
}
static void sale(void *conn, instancia_t *i)
{
    (void)conn;
    if ((i->ident.vendor & 0xffff) != VID_APPLE) return;
    di("USB: SALE  iPhone, aparato %d, interfaz %d\n", i->devno, (int)i->iface);
    g_salidas++;
    if (i->devno == g_inst.devno && i->path == g_inst.path) g_hay = g_phay = g_ghay = 0;
}

static funcs_t funcs = { 3, entra, sale, NULL };
int iph_inicia(void (*log)(const char *))
{
    void *h;
    g_usb_log = log; g_t_ini = ms();
    h = usb_carga();
    if (!h) return 0;
    *(void **)&l_dev = dlsym(h, "usbd_device_descriptor"); *(void **)&l_cfg = dlsym(h, "usbd_configuration_descriptor");
    *(void **)&l_ifc = dlsym(h, "usbd_interface_descriptor"); *(void **)&l_svend = dlsym(h, "usbd_setup_vendor");
    *(void **)&l_limpia = dlsym(h, "usbd_reset_pipe");
    *(void **)&l_reset = dlsym(h, "usbd_reset_device");      /* si falta, se pasa sin el */
    if (!l_dev || !l_cfg || !l_ifc || !l_svend || !l_limpia) { di("USB: faltan funciones de descriptores\n", 0, 0); return 0; }
    if (!usb_buses(&funcs) || !canal_memoria(&C, TAM_IN, TAM_OUT) || !canal_memoria(&G, TAM_IN, TAM_OUT)) return 0;     /* en este orden: la memoria la prepara usbd_connect */
    di("USB: listo\n", 0, 0);
    return 1;
}

const char *iph_fallo(void) { return g_fallo ? g_fallo : "?"; }
int iph_hay(void) { return g_hay; }
int iph_visto(void) { return g_alguna; }

/* orden de control del fabricante, sin datos, por el canal 0 (sincrona) */
static u32 g_bandera = URB_OUT;           /* la que usa la propia libreria en ordenes sin datos; si falla se prueba la otra */
static int orden(void *dev, u16 pet, u16 valor, u16 indice)
{
    static void *urb, *nada;
    void *nodo = NULL, *pipe = NULL;
    u8 *d = l_dev(dev, &nodo);
    u32 est = 0, nb = 0;
    int r;
    if (!urb) { urb = L.aurb(NULL); nada = L.alloc(64); }
    if (!d || !urb || !nada) return -1;
    r = L.openp(dev, d, &pipe);
    if (r || !pipe) { di("USB: canal de control -> %d\n", r, 0); return -1; }
    r = l_svend(urb, g_bandera, pet, 0x40, valor, indice, nada, 0);
    if (!r) r = L.io(urb, pipe, NULL, NULL, 2000);
    L.ust(urb, &est, &nb);
    di("USB: orden 0x%x indice 0x%x", pet, indice);
    di(" -> %d, estado 0x%x", r, (int)est);
    di(" (bandera %d)\n", (int)g_bandera, 0);
    L.closep(pipe);
    return r;
}

/* busca una interfaz del fabricante (FF/sub) con sus dos canales; cfg = 0: en cualquier configuracion */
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
            s->cfg = c[5]; s->iface = j; s->alt = l; s->prot = i[7]; s->sub = sub;
            return nc;
        }
    }
    return 0;
}

/* abre el aparato POR esa interfaz (la configuracion ya esta elegida) y la activa */
static void *abre_por(const sitio_t *s, int anunciada, const instancia_t *anuncio, void *conn)
{
    instancia_t mia;
    void *dev = NULL;
    int r, a;
    memcpy(&mia, anunciada ? anuncio : &g_inst, sizeof mia);
    if (!anunciada) {                                    /* el aviso que nos habrian dado */
        conn = g_conn;
        mia.config = (u32)s->cfg; mia.iface = (u32)s->iface; mia.alternate = (u32)s->alt;
        mia.ident.dclass = 0xff; mia.ident.subclass = (u32)s->sub; mia.ident.protocol = (u32)s->prot;
    }
    r = L.att(conn, &mia, 0, &dev);
    di("USB: attach por la interfaz %d -> %d\n", s->iface, r);
    if (r || !dev) return NULL;
    a = L.selif(dev, s->iface, s->alt);
    di("USB: select_interface(%d) -> %d\n", s->iface, a);
    if (a && s->alt) { L.det(dev); return NULL; }        /* la alternativa 0 ya es la activa: si solo falla esto, se prueba igual */
    return dev;
}

/* no hacer caso al que hay enchufado hasta que lo quiten. Al empezar (de_entrada) solo cuenta el que ya estaba */
void iph_espera_otro(int de_entrada) { g_otro = de_entrada ? 2 : 1; g_otro_base = g_salidas; }
int iph_sigue(void) { return g_hay && g_salidas == g_salidas_al_abrir; }

int iph_gestion(void)
{
    static int ordenes, version_pedida = -1, intentos;
    static long t_pedida;
    static int vista; static long t_vista;
    instancia_t mia;
    u8 *ein = NULL, *eout = NULL;
    int r, k, v, nc;

    if (C.colgado || G.colgado) { g_fallo = "una transferencia USB se ha quedado colgada"; return -1; }
    if (DG) return 1;
    if (g_otro) {
        if (g_salidas != g_otro_base || (g_otro == 2 && g_hay && g_t_primera - g_t_ini > 1000)) g_otro = 0;
        else return 0;
    }
    if (g_version != vista) { vista = g_version; t_vista = ms(); }
    if (!g_hay) return 0;
    /* recien enchufado: dejar que se asiente. Despues de pedirle el modo pantalla hay que ir
     * deprisa, antes de que la MMI vuelva a cogerlo como iPod */
    if (ms() - t_vista < (ordenes ? 150 : 1500)) return 0;
    if (ordenes && g_version == version_pedida) {        /* todavia no ha vuelto */
        if (ms() - t_pedida < 6000) return 0;
    }
    v = g_version;
    __sync_synchronize();
    g_salidas_al_abrir = g_salidas;
    memcpy(&mia, &g_inst, sizeof mia);
    r = L.att(g_conn, &mia, 0, &D);
    if (r || !D) {
        di("USB: usbd_attach -> %d (configuracion %d)\n", r, (int)mia.config);
        D = NULL;
        usleep(300000);
        if (++intentos > 20) { g_fallo = "no puedo abrir el iPhone (lo tiene la MMI)"; return -1; }
        return 0;
    }
    nc = busca(D, 0x2a, 0, &s_pan, &ein, &eout);
    if (!nc) {
        u8 *d = l_dev(D, &(void *){ NULL });
        di("USB: %d configuraciones, ninguna con el modo pantalla\n", d ? d[17] : 0, 0);
        if (ordenes >= MAX_ORDENES) { L.det(D); D = NULL; g_fallo = "el iPhone no activa el modo pantalla"; return -1; }
        ordenes++; version_pedida = v; t_pedida = ms();
        /* el movil se va y vuelve con una configuracion mas; si la orden ha ido mal, probar antes la otra bandera */
        if (orden(D, 0x52, 0, ACTIVA)) { g_bandera ^= URB_OUT; t_pedida -= 3500; }
        L.det(D); D = NULL;
        return 0;
    }
    di("USB: modo pantalla en la configuracion %d, interfaz %d", s_pan.cfg, s_pan.iface);
    di(" (alternativa %d) de %d configuraciones\n", s_pan.alt, nc);
    if (!busca(D, 0xfe, s_pan.cfg, &s_ges, &ein, &eout)) { L.det(D); D = NULL; g_fallo = "el iPhone no tiene canal de gestion"; return -1; }
    r = 0;
    if ((int)mia.config != s_pan.cfg || g_forzar) {
        r = L.selcfg(D, s_pan.cfg);
        di("USB: select_config(%d) -> %d", s_pan.cfg, r);
        di(" (abierto por la interfaz %d; via %d)\n", (int)mia.iface, intentos & 1);
        g_forzar = 0;
        if (!r) g_inst.config = (u32)s_pan.cfg;
    }
    L.det(D); D = NULL;
    if (!r) {
        if (intentos & 1) {                              /* conectarse otra vez: a los nuevos les cuentan lo que hay */
            g_phay = g_ghay = 0;
            usb_buses(&funcs);
            for (k = 0; k < 20 && !g_ghay; k++) usleep(50000);
        }
        DG = abre_por(&s_ges, g_ghay, &g_ginst, g_gconn);
    }
    if (DG && (!busca(DG, 0xfe, s_pan.cfg, &s_ges, &ein, &eout) || !canal_abre(&G, DG, ein, eout))) { L.det(DG); DG = NULL; }
    if (!DG) {
        usleep(200000);
        if (++intentos > 12) { g_fallo = "no puedo abrir el canal de gestion"; return -1; }
        return 0;
    }
    ordenes = intentos = 0;
    return 1;
}
void iph_otra_vez(void) { g_forzar = 1; }

int iph_pantalla(void)
{
    static int intentos;
    u8 *ein = NULL, *eout = NULL;
    int r, a;
    if (D) return 1;
    if (!DG) return 0;
    D = abre_por(&s_pan, g_phay, &g_pinst, g_pconn);
    if (D && (!busca(D, 0x2a, s_pan.cfg, &s_pan, &ein, &eout) || !canal_abre(&C, D, ein, eout))) { L.det(D); D = NULL; }
    if (!D) {
        usleep(200000);
        if (++intentos > 12) { g_fallo = "no puedo abrir la interfaz de pantalla"; return -1; }
        return 0;
    }
    /* como hace QuickTime: quitar cualquier atasco de los dos canales antes de escuchar */
    r = l_limpia(C.pin); a = l_limpia(C.pout);
    di("USB: canales limpios -> %d y %d\n", r, a);
    intentos = 0;
    return 1;
}

int iph_glee(void *yo, uint8_t *d, unsigned n, int timeout) { (void)yo; return DG ? canal_lee(&G, d, n, timeout) : -1; }
int iph_gescribe(void *yo, const uint8_t *d, unsigned n) { (void)yo; return DG ? canal_escribe(&G, d, n, 2000) : -1; }
int iph_lee(uint8_t *d, unsigned n, int timeout) { return D ? canal_lee(&C, d, n, timeout) : -1; }
int iph_escribe(const uint8_t *d, unsigned n) { return D ? canal_escribe(&C, d, n, 1000) : -1; }

void iph_cuentas(unsigned *l, unsigned *v) { *l = C.lecturas; *v = C.vacias; }

void iph_empujon(void)
{
    if (!D) return;
    orden(D, 0x40, 0x6400, 0x6400);
}

void iph_cierra(void)
{
    if (!D) return;
    if (!canal_cierra(&C)) return;
    L.det(D);
    D = NULL;
    di("USB: pantalla cerrada\n", 0, 0);
}

/* como desenchufarlo y enchufarlo, sin tocar el cable. Despues sale y vuelve a entrar */
int iph_reinicia(void)
{
    int r = -1;
    iph_cierra();
    if (!DG || D || !canal_cierra(&G)) return 0;
    g_forzar = 1;
    if (l_reset) r = l_reset(DG);
    L.det(DG);
    DG = NULL;
    di("USB: reiniciar la conexion -> %d\n", r, 0);
    return !r;
}

void iph_suelta(int normal)
{
    iph_cierra();
    if (!DG || D) return;
    if (!canal_cierra(&G)) return;
    if (normal && iph_sigue()) orden(DG, 0x52, 0, NORMAL);
    L.det(DG);
    DG = NULL;
    di("USB: iPhone cerrado\n", 0, 0);
}
