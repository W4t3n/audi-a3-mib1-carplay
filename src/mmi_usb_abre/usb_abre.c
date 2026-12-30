/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - usb_abre: etapa 1 (abrir un dispositivo USB de la MMI).
 *
 * Igual que usb_lista se conecta a los dos buses USB, pero cuando aparece un
 * dispositivo lo ABRE (usbd_attach), vuelca sus descriptores completos
 * (dispositivo, configuracion, interfaces, endpoints, textos, corriente
 * maxima declarada) y lo suelta (usbd_detach).
 *
 * Por defecto NO toca los pendrives (clase 08): son de la MMI.
 *   modo "todo"  : abre tambien los pendrives (solo lee descriptores)
 *   modo "bulk"  : abre el pendrive y hace una transferencia bulk real:
 *                  SCSI INQUIRY (solo lectura) por los endpoints bulk
 *
 * Firmas de libusbdi comprobadas desensamblando la libusbdi.so.2 de esta MMI:
 *   usbd_attach(conn, instancia, extra, &dispositivo)
 *   usbd_device_descriptor(disp, &nodo)                 -> descriptor
 *   usbd_configuration_descriptor(disp, cfg, &nodo)
 *   usbd_interface_descriptor(disp, cfg, iface, alt, &nodo)
 *   usbd_endpoint_descriptor(disp, cfg, iface, alt, dir_endpoint, &nodo)
 *   usbd_string(disp, indice, idioma)                   -> texto (buffer propio)
 *   usbd_open_pipe(disp, endpoint_desc, &pipe)
 *   usbd_alloc_urb(NULL), usbd_alloc(tam), usbd_setup_bulk(urb, flags, buf, tam)
 *   usbd_io(urb, pipe, NULL=sincrono, handle, timeout_ms)
 *   usbd_urb_status(urb, &estado, &bytes)
 *
 *   modo "ptp"   : con un movil/camara (clase 06): PTP GetDeviceInfo por bulk OUT+IN
 *                  (solo lectura; no cambia la configuracion del dispositivo)
 *
 *   modo "carplay": solo aparatos Apple. Pide el modo CarPlay (peticion de proveedor 0x52,
 *                  IN, valor 0, indice 4), espera a que el iPhone vuelva a entrar y vuelca
 *                  las configuraciones nuevas. No cambia la configuracion ni para nada de la MMI.
 *
 * Uso: usb_abre <carpeta_informe> [segundos] [todo|bulk|ptp|carplay] */
#include "mini_libc.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

typedef struct { u32 vendor, device, dclass, subclass, protocol; } ident_t;
typedef struct {
    u8 path; u8 devno; u16 generation;
    ident_t ident;
    u32 config, iface, alternate;
} instancia_t;
typedef void (*aviso_t)(void *conn, instancia_t *inst);
typedef struct { u32 nentries; aviso_t insertion; aviso_t removal; void *event; } funcs_t;
typedef struct {
    const char *path; u16 vusb; u16 vusbd; u32 flags; int argc; char **argv;
    u32 evtbufsz; ident_t *ident; funcs_t *funcs; u16 connect_wait; u8 evtprio;
    u8 reserved[13];
} parm_t;

typedef int   (*connect_t)(parm_t *, void **);
typedef int   (*disconnect_t)(void *);
typedef int   (*attach_t)(void *, instancia_t *, unsigned, void **);
typedef int   (*detach_t)(void *);
typedef u8   *(*devdesc_t)(void *, void **);
typedef u8   *(*cfgdesc_t)(void *, int, void **);
typedef u8   *(*ifdesc_t)(void *, int, int, int, void **);
typedef u8   *(*epdesc_t)(void *, int, int, int, int, void **);
typedef char *(*string_t)(void *, int, int);
typedef int   (*selcfg_t)(void *, int);
typedef int   (*selif_t)(void *, int, int);
typedef int   (*openpipe_t)(void *, u8 *, void **);
typedef int   (*closepipe_t)(void *);
typedef int   (*abortpipe_t)(void *);
typedef void *(*allocurb_t)(void *);
typedef void *(*alloc_t)(unsigned);
typedef int   (*setupbulk_t)(void *, u32, void *, u32);
typedef int   (*io_t)(void *, void *, void *, void *, u32);
typedef int   (*urbstatus_t)(void *, u32 *, u32 *);
typedef int   (*setupvendor_t)(void *, u32, u32, u32, u32, u32, void *, u32);

static struct {
    connect_t con; disconnect_t dis; attach_t att; detach_t det;
    devdesc_t dev; cfgdesc_t cfg; ifdesc_t ifc; epdesc_t ep; string_t str;
    selcfg_t selcfg; selif_t selif;
    openpipe_t openp; closepipe_t closep; abortpipe_t aborta; allocurb_t aurb; alloc_t alloc;
    setupbulk_t sbulk; io_t io; urbstatus_t ust; setupvendor_t svendor;
} L;

/* Valores deducidos de como los usa la propia libreria: usbd_descriptor() llama a
 * usbd_setup_vendor() con 5 para leer (GET_DESCRIPTOR) y con 6 para escribir. */
#define URB_DIR_IN        0x0001
#define URB_DIR_OUT       0x0002
#define URB_SHORT_XFER_OK 0x0004   /* leer menos de lo pedido no es un error */

/* estado de una transferencia (usbd_urb_status). OJO: "terminada bien" es 0x01000000, no 0 */
#define ST_BIEN     0x01000000u
#define ST_ERROR    0x02000000u
#define ST_TIEMPO   0x04000000u
#define ST_ABORTADA 0x08000000u

static FILE *g_out;
static int g_seg;
static int g_ptp_ok;          /* el movil ya ha contestado: no hace falta esperar mas */
static int g_modo;            /* 0 normal, 1 todo, 2 bulk, 3 ptp, 4 carplay */
static volatile int g_avisos; /* cuenta de entradas y salidas: para esperar a que se estabilice */
static int g_pedido;          /* veces que se ha enviado la peticion 0x52 */
static int g_seg_pedido;

/* los argumentos se evaluan UNA sola vez: antes iban a printf y a fprintf, y un
 * LOG(..., cerrar_ventana()) la cerraba dos veces y bloqueaba la pantalla (22-12-2026) */
#define LOG(...) do { char log_[1200]; snprintf(log_, sizeof log_, __VA_ARGS__); printf("%s", log_); \
    if (g_out) { fprintf(g_out, "%s", log_); fflush(g_out); } } while (0)

/* ---- cola de avisos (el aviso llega en un hilo de la libreria) ---- */
#define NQ 32
static struct { void *conn; instancia_t inst; } g_q[NQ];
static volatile int g_qh, g_qt;

static void al_entrar(void *conn, instancia_t *i)
{
    int n = (g_qh + 1) % NQ;
    g_avisos++;
    if (n == g_qt) return;
    g_q[g_qh].conn = conn;
    g_q[g_qh].inst = *i;
    g_qh = n;
}
static void al_salir(void *conn, instancia_t *i)
{
    (void)conn;
    g_avisos++;
    LOG("[t=%3ds] SALE  bus=%u disp=%u VID:PID=%04x:%04x\n", g_seg, i->path, i->devno,
        i->ident.vendor & 0xffff, i->ident.device & 0xffff);
}

static const char *tipo_ep(u8 a)
{
    switch (a & 3) { case 0: return "control"; case 1: return "isocrono";
                     case 2: return "bulk"; default: return "interrupt"; }
}

static const char *texto(void *dev, int idx)
{
    char *s;
    if (!idx) return "-";
    s = L.str(dev, idx, 0);
    return s ? s : "(sin texto)";
}

static int g_ep_in = -1, g_ep_out = -1;      /* endpoints bulk del pendrive */
static u8 *g_ep_in_d, *g_ep_out_d;

static void volcar(void *dev, instancia_t *inst)
{
    void *nodo = NULL;
    u8 *d = L.dev(dev, &nodo);
    int nconf, v, i, alt, a;

    if (!d) { LOG("  no pude leer el descriptor de dispositivo\n"); return; }
    LOG("  DISPOSITIVO: USB %x.%02x clase=%02x/%02x/%02x maxpkt0=%u VID:PID=%04x:%04x rev=%x.%02x\n",
        d[3], d[2], d[4], d[5], d[6], d[7], d[8] | d[9] << 8, d[10] | d[11] << 8, d[13], d[12]);
    LOG("    fabricante : %s\n", texto(dev, d[14]));
    LOG("    producto   : %s\n", texto(dev, d[15]));
    LOG("    serie      : %.4s... (oculto)\n", texto(dev, d[16]));
    nconf = d[17];
    LOG("    configuraciones: %d\n", nconf);

    for (v = 1; v <= nconf + 1 && v <= 8; v++) {
        u8 *c = L.cfg(dev, v, &nodo);
        int nif;
        if (!c) continue;
        nif = c[4];
        LOG("  CONFIGURACION %d: longitud_total=%u interfaces=%d atributos=%02x%s%s CORRIENTE MAX=%u mA\n",
            c[5], c[2] | c[3] << 8, nif, c[7],
            (c[7] & 0x40) ? " autoalimentado" : " por-bus",
            (c[7] & 0x20) ? " despierta" : "", c[8] * 2);
        for (i = 0; i < nif && i < 16; i++) {
            for (alt = 0; alt < 4; alt++) {
                u8 *p = L.ifc(dev, c[5], i, alt, &nodo);
                if (!p) { if (alt == 0) continue; else break; }
                LOG("    INTERFAZ %d alt %d: clase=%02x/%02x/%02x endpoints=%u texto=%s\n",
                    p[2], p[3], p[5], p[6], p[7], p[4], texto(dev, p[8]));
                for (a = 1; a < 32; a++) {
                    int dir = (a & 16) ? (0x80 | (a & 15)) : a;
                    u8 *e;
                    if ((a & 15) == 0) continue;
                    e = L.ep(dev, c[5], i, alt, dir, &nodo);
                    if (!e) continue;
                    LOG("      ENDPOINT %02x %s %s maxpkt=%u intervalo=%u\n", e[2],
                        (e[2] & 0x80) ? "IN " : "OUT", tipo_ep(e[3]),
                        e[4] | e[5] << 8, e[6]);
                    if (((p[5] == 0x08) || (g_modo == 3 && p[5] == 0x06 && c[5] == 1)) && alt == 0 && (e[3] & 3) == 2) {
                        if (e[2] & 0x80) { g_ep_in = e[2]; g_ep_in_d = e; }
                        else             { g_ep_out = e[2]; g_ep_out_d = e; }
                    }
                }
            }
        }
    }
    (void)inst;
}

/* localiza los endpoints bulk de una interfaz sin escribir nada (rapido) */
static int busca_bulk(void *dev, int cfg, int ifc)
{
    void *nodo = NULL;
    int a;
    for (a = 1; a < 32; a++) {
        int dir = (a & 16) ? (0x80 | (a & 15)) : a;
        u8 *e;
        if (!(a & 15)) continue;
        e = L.ep(dev, cfg, ifc, 0, dir, &nodo);
        if (!e || (e[3] & 3) != 2) continue;
        if (e[2] & 0x80) { g_ep_in = e[2]; g_ep_in_d = e; } else { g_ep_out = e[2]; g_ep_out_d = e; }
    }
    if (g_ep_in < 0 || g_ep_out < 0) { LOG("  sin endpoints bulk en cfg %d interfaz %d\n", cfg, ifc); return 0; }
    return 1;
}

/* usbd_open_pipe() no habla con io-usb: si la configuracion y la interfaz no estan activas,
 * la primera transferencia falla con ENOENT (2). Lo normal es que las active enum-usb, pero
 * puede no haber llegado todavia, asi que se hace aqui. */
static int activa(void *dev, int cfg, int ifc)
{
    int r = L.selcfg(dev, cfg), q;
    LOG("  usbd_select_config(%d) -> %d\n", cfg, r);
    q = L.selif(dev, ifc, 0);
    LOG("  usbd_select_interface(%d, 0) -> %d\n", ifc, q);
    return r ? r : q;
}

static const char *nom_st(u32 st)
{
    if (st & ST_TIEMPO) return "TIEMPO AGOTADO";
    if (st & ST_ABORTADA) return "ABORTADA";
    if (st & ST_ERROR) return "ERROR";
    if (st & ST_BIEN) return "BIEN";
    return "sin terminar";
}

/* usbd_io() en un pipe bulk vuelve ENSEGUIDA, aunque se pase func = NULL (solo espera en los de
 * control). El final llega con esta llamada, en el hilo de la libreria. */
static volatile int g_fin;
static void al_terminar(void *urb, void *pipe, void *h) { (void)urb; (void)pipe; (void)h; __sync_synchronize(); g_fin = 1; }
static int g_colgada;         /* 1: quedo una transferencia sin terminar; NO cerrar ni soltar nada */

static int espera_fin(int ms)
{
    while (!g_fin && ms > 0) { usleep(1000); ms--; }
    __sync_synchronize();     /* dos nucleos: leer el estado despues del aviso */
    return g_fin;
}

/* una transferencia bulk completa; 0 = bien. Nunca devuelve el control con la transferencia
 * a medias (cerrar el pipe asi pudo ser lo que reinicio la MMI el 22-12-2026). */
static int xfer(void *urb, void *pipe, int sale, u8 *buf, u32 len, u32 *nb)
{
    u32 est = 0, f = (sale ? URB_DIR_OUT : URB_DIR_IN) | URB_SHORT_XFER_OK;
    int r, e;
    *nb = 0;
    if (g_colgada) return -1;
    r = L.sbulk(urb, f, buf, len);
    if (r) { LOG("    %s: usbd_setup_bulk -> %d\n", sale ? "OUT" : "IN ", r); return r; }
    g_fin = 0;
    r = L.io(urb, pipe, (void *)al_terminar, NULL, 5000);
    if (r) { LOG("    %s %u bytes -> usbd_io=%d\n", sale ? "OUT" : "IN ", len, r); return r; }
    if (!espera_fin(6000)) {
        LOG("    %s: no termina, la aborto\n", sale ? "OUT" : "IN ");
        L.aborta(pipe);
        if (!espera_fin(3000)) { g_colgada = 1; LOG("    sigue sin terminar: no toco nada mas\n"); return -1; }
    }
    e = L.ust(urb, &est, nb);
    LOG("    %s %u bytes -> errno=%d estado=0x%08x (%s) bytes=%u\n", sale ? "OUT" : "IN ", len, e, est, nom_st(est), *nb);
    if (*nb > len) *nb = len;
    return (est & ST_BIEN) ? 0 : (e ? e : -1);
}

/* INQUIRY SCSI por bulk (solo lectura): CBW 31 bytes -> datos 36 -> CSW 13 */
static void prueba_bulk(void *dev)
{
    void *pin = NULL, *pout = NULL, *urb;
    u8 *cbw, *dat, *csw;
    u32 nb = 0;
    int r, k;

    r = L.openp(dev, g_ep_out_d, &pout);
    LOG("  BULK: usbd_open_pipe OUT %02x -> %d%s\n", g_ep_out, r, r ? " (FALLO)" : " (ok)");
    if (r) return;
    r = L.openp(dev, g_ep_in_d, &pin);
    LOG("  BULK: usbd_open_pipe IN  %02x -> %d%s\n", g_ep_in, r, r ? " (FALLO)" : " (ok)");
    if (r) { L.closep(pout); return; }

    urb = L.aurb(NULL);
    cbw = (u8 *)L.alloc(64);
    dat = (u8 *)L.alloc(64);
    csw = (u8 *)L.alloc(64);
    if (!urb || !cbw || !dat || !csw) { LOG("  BULK: sin memoria DMA\n"); goto cerrar; }

    memset(cbw, 0, 64); memset(dat, 0, 64); memset(csw, 0, 64);
    cbw[0] = 'U'; cbw[1] = 'S'; cbw[2] = 'B'; cbw[3] = 'C';
    cbw[4] = 0x4d; cbw[5] = 0x31; cbw[6] = 0x42; cbw[7] = 0x31;     /* etiqueta */
    cbw[8] = 36;                      /* longitud de datos esperada */
    cbw[12] = 0x80;                   /* sentido: dispositivo -> host */
    cbw[14] = 6;                      /* longitud del comando */
    cbw[15] = 0x12; cbw[19] = 36;     /* INQUIRY, 36 bytes */

    LOG("  BULK: orden\n");
    if (xfer(urb, pout, 1, cbw, 31, &nb)) goto cerrar;
    LOG("  BULK: datos\n");
    if (xfer(urb, pin, 0, dat, 36, &nb)) goto cerrar;
    if (nb >= 32) {
        char v[9], p[17];
        for (k = 0; k < 8; k++)  v[k] = dat[8 + k] >= 32 && dat[8 + k] < 127 ? dat[8 + k] : '.';
        for (k = 0; k < 16; k++) p[k] = dat[16 + k] >= 32 && dat[16 + k] < 127 ? dat[16 + k] : '.';
        v[8] = 0; p[16] = 0;
        LOG("  BULK: fabricante=\"%s\" producto=\"%s\"\n", v, p);
    }
    LOG("  BULK: respuesta\n");
    if (xfer(urb, pin, 0, csw, 13, &nb)) goto cerrar;
    if (nb == 13 && csw[0] == 'U' && csw[1] == 'S' && csw[2] == 'B' && csw[3] == 'S' && csw[4] == 0x4d) {
        g_ptp_ok = 1;
        LOG("  BULK: RESULTADO: BULK OK (orden, datos y respuesta correctos)\n");
    }
cerrar:
    if (g_colgada) return;
    L.closep(pin);
    L.closep(pout);
}

static u32 le16(const u8 *p) { return p[0] | p[1] << 8; }
static u32 le32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }

/* cadena PTP: u8 nchars + UTF-16LE (solo ASCII); devuelve bytes consumidos */
static u32 ptp_cadena(const u8 *p, u32 resto, char *out, u32 max)
{
    u32 n, i;
    if (!resto) { out[0] = 0; return 0; }
    n = p[0];
    if (1 + n * 2 > resto) n = (resto - 1) / 2;
    for (i = 0; i + 1 < n && i + 1 < max; i++) out[i] = p[1 + i * 2] < 127 ? p[1 + i * 2] : '?';
    out[i < max ? i : max - 1] = 0;
    return 1 + n * 2;
}

static void prueba_ptp(void *dev)
{
    void *pin = NULL, *pout = NULL, *urb;
    u8 *cmd, *buf;
    static u8 todo[4096];
    u32 nb = 0, total = 0, esperado = 0, tipo = 0, codigo = 0, k;
    int r, lect;

    if (g_ep_in < 0 || g_ep_out < 0) { LOG("  PTP: no hay endpoints bulk IN/OUT en la interfaz PTP\n"); return; }
    r = L.openp(dev, g_ep_out_d, &pout);
    LOG("  PTP: usbd_open_pipe OUT %02x -> %d%s\n", g_ep_out, r, r ? " (FALLO)" : " (ok)");
    if (r) return;
    r = L.openp(dev, g_ep_in_d, &pin);
    LOG("  PTP: usbd_open_pipe IN  %02x -> %d%s\n", g_ep_in, r, r ? " (FALLO)" : " (ok)");
    if (r) { L.closep(pout); return; }

    urb = L.aurb(NULL);
    cmd = (u8 *)L.alloc(64);
    buf = (u8 *)L.alloc(2048);
    if (!urb || !cmd || !buf) { LOG("  PTP: sin memoria DMA\n"); goto cerrar; }

    memset(cmd, 0, 64);
    cmd[0] = 12;                       /* longitud del contenedor */
    cmd[4] = 1;                        /* tipo: comando */
    cmd[6] = 0x01; cmd[7] = 0x10;      /* 0x1001 GetDeviceInfo */
    /* cmd[8..11] = 0: sin sesion abierta, el identificador de transaccion es 0 */
    LOG("  PTP: envio GetDeviceInfo (12 bytes)\n");
    for (k = 0; k < 4; k++) {
        /* la MMI puede cambiar el movil a "modo iPod" a la vez: se vuelve a activar y se repite.
         * Solo se repite si la orden NO llego a salir (0 bytes). */
        r = xfer(urb, pout, 1, cmd, 12, &nb);
        if (!r || nb || g_colgada) break;
        usleep(300000);
        activa(dev, 1, 0);
    }
    if (r) { LOG("  PTP: FALLO al enviar\n"); goto cerrar; }
    LOG("  PTP: comando enviado OK (%u bytes)\n", nb);

    for (lect = 0; lect < 8; lect++) {
        memset(buf, 0, 2048);
        if (xfer(urb, pin, 0, buf, 2048, &nb)) { LOG("  PTP: FALLO al leer (lectura %d)\n", lect); break; }
        if (nb > sizeof todo - total) nb = sizeof todo - total;
        memcpy(todo + total, buf, nb);
        total += nb;
        if (lect == 0 && total >= 12) {
            esperado = le32(todo); tipo = le16(todo + 4); codigo = le16(todo + 6);
            LOG("  PTP: primer contenedor: longitud=%u tipo=%u codigo=0x%04x\n", esperado, tipo, codigo);
        }
        if (total >= 12 && (tipo == 3 || total >= esperado + 12)) break;
        if (tipo == 3) break;
    }
    LOG("  PTP: recibidos %u bytes en total\n", total);
    if (total >= 12) {
        LOG("  PTP: primeros bytes:");
        for (k = 0; k < 32 && k < total; k++) LOG(" %02x", todo[k]);
        LOG("\n");
    }
    if (tipo == 2 && codigo == 0x1001 && total > 12 + 8) {
        const u8 *p = todo + 12;
        u32 resto = total - 12, n, i;
        char fab[64], mod[64], ver[64], ser[64], ext[64];
        LOG("  PTP: version estandar=%u.%02u  extension de fabricante=0x%x\n",
            le16(p) / 100, le16(p) % 100, le32(p + 2));
        p += 8; resto -= 8;                       /* version(2) + extID(4) + extVersion(2) */
        n = ptp_cadena(p, resto, ext, sizeof ext); p += n; resto -= n;
        if (resto < 2) resto = 0; else { p += 2; resto -= 2; }                       /* modo funcional */
        for (i = 0; i < 4 && resto >= 4; i++) {   /* operaciones, eventos, propiedades, capturas */
            u32 cnt = le32(p);
            if (i == 0) LOG("  PTP: operaciones soportadas: %u\n", cnt);
            p += 4; resto -= 4;
            if (cnt * 2 > resto) { resto = 0; break; }
            p += cnt * 2; resto -= cnt * 2;
        }
        if (resto >= 4) {                         /* formatos de imagen */
            u32 cnt = le32(p);
            p += 4; resto -= 4;
            if (cnt * 2 <= resto) { p += cnt * 2; resto -= cnt * 2; } else resto = 0;
        }
        if (resto > 1) {
            n = ptp_cadena(p, resto, fab, sizeof fab); p += n; resto -= n;
            n = ptp_cadena(p, resto, mod, sizeof mod); p += n; resto -= n;
            n = ptp_cadena(p, resto, ver, sizeof ver); p += n; resto -= n;
            n = ptp_cadena(p, resto, ser, sizeof ser);
            LOG("  PTP: fabricante=\"%s\" modelo=\"%s\" version=\"%s\"\n", fab, mod, ver);
        }
    }
    if (total >= 12 && (tipo == 2 || tipo == 3)) {
        g_ptp_ok = 1;
        LOG("  PTP: RESULTADO: BULK OK (el movil recibio la orden y contesto %u bytes)\n", total);
    } else
        LOG("  PTP: RESULTADO: SIN RESPUESTA VALIDA (%u bytes)\n", total);
cerrar:
    if (g_colgada) return;
    L.closep(pin);
    L.closep(pout);
}

/* numero de la configuracion que tiene a la vez el multiplexor de Apple (ff/fe/02) y CDC NCM
 * (02/0d); 0 si ninguna */
static int config_carplay(void *dev)
{
    void *nodo = NULL;
    int v, i, hallada = 0;
    for (v = 1; v <= 16; v++) {
        int mux = 0, ncm = 0;
        if (!L.cfg(dev, v, &nodo)) continue;
        for (i = 0; i < 16; i++) {
            u8 *p = L.ifc(dev, v, i, 0, &nodo);
            if (!p) continue;
            if (p[5] == 0xff && p[6] == 0xfe && p[7] == 0x02) mux = 1;
            if (p[5] == 0x02 && p[6] == 0x0d) ncm = 1;
        }
        if (mux && ncm) hallada = v;
    }
    return hallada;
}

static void pide_carplay(void *dev)
{
    void *nodo = NULL, *pipe = NULL, *urb;
    u8 *d = L.dev(dev, &nodo), *buf;
    u32 est = 0, nb = 0;
    int r;

    urb = L.aurb(NULL);
    buf = (u8 *)L.alloc(8);
    if (!d || !urb || !buf) { LOG("  CARPLAY: sin descriptor o sin memoria\n"); return; }
    r = L.openp(dev, d, &pipe);
    if (r) { LOG("  CARPLAY: no hay pipe de control (%d)\n", r); return; }
    memset(buf, 0, 8);
    /* rtype 0xC0 = proveedor | dispositivo | hacia el host */
    r = L.svendor(urb, URB_DIR_IN | URB_SHORT_XFER_OK, 0x52, 0xc0, 0, 4, buf, 1);
    if (r) { LOG("  CARPLAY: usbd_setup_vendor -> %d\n", r); L.closep(pipe); return; }
    r = L.io(urb, pipe, NULL, NULL, 1000);      /* control: sincrono */
    L.ust(urb, &est, &nb);
    LOG("  CARPLAY: peticion 0x52 -> usbd_io=%d estado=0x%08x bytes=%u dato=%02x\n", r, est, nb, buf[0]);
    g_pedido++;
    g_seg_pedido = g_seg;
    L.closep(pipe);
}

static void prueba_carplay(void *dev, instancia_t *i)
{
    int cfg = config_carplay(dev);
    if (cfg) {
        LOG("  CARPLAY: configuraciones con CarPlay presentes:\n");
        volcar(dev, i);
        LOG("  CARPLAY: RESULTADO: OK, configuracion %d tiene multiplexor y NCM\n", cfg);
        g_ptp_ok = 1;
        return;
    }
    if (g_pedido == 0) {
        LOG("  CARPLAY: antes de la peticion:\n");
        volcar(dev, i);
        pide_carplay(dev);
    } else if (g_pedido < 2 && g_seg - g_seg_pedido >= 15) {
        LOG("  CARPLAY: sigue sin CarPlay, repito la peticion una vez\n");
        pide_carplay(dev);
    }
}

static void atender(void *conn, instancia_t *i)
{
    void *dev = NULL;
    int r;
    int es_pen = (i->ident.dclass & 0xff) == 0x08;

    LOG("[t=%3ds] ENTRA bus=%u disp=%u VID:PID=%04x:%04x clase=%02x/%02x/%02x iface=%u cfg=%u\n",
        g_seg, i->path, i->devno, i->ident.vendor & 0xffff, i->ident.device & 0xffff,
        i->ident.dclass & 0xff, i->ident.subclass & 0xff, i->ident.protocol & 0xff,
        i->iface, i->config);
    if (i->ident.vendor == 0x1314) LOG("  -> es un Carlinkit\n");
    if (i->ident.vendor == 0x05ac) LOG("  -> es Apple\n");
    if (es_pen && g_modo == 0) {
        LOG("  almacenamiento: es de la MMI, no lo abro (usa modo todo o bulk)\n");
        return;
    }
    if (g_modo == 4 && (i->ident.vendor & 0xffff) != 0x05ac) return;
    r = L.att(conn, i, 0, &dev);
    LOG("  usbd_attach -> %d%s\n", r, r ? " (FALLO)" : " (abierto)");
    if (r || !dev) return;
    g_ep_in = g_ep_out = -1;
    if (g_modo == 4) prueba_carplay(dev, i);
    else if ((g_modo == 2 && es_pen) || (g_modo == 3 && (i->ident.dclass & 0xff) == 0x06)) {
        if (busca_bulk(dev, 1, 0)) {
            activa(dev, 1, 0);
            if (es_pen) prueba_bulk(dev); else prueba_ptp(dev);
        }
    } else volcar(dev, i);
    if (g_colgada) { LOG("  dejo el dispositivo abierto\n"); return; }
    r = L.det(dev);
    LOG("  usbd_detach -> %d\n", r);
}

static int cargar(void *h)
{
    L.con = (connect_t)dlsym(h, "usbd_connect");
    L.dis = (disconnect_t)dlsym(h, "usbd_disconnect");
    L.att = (attach_t)dlsym(h, "usbd_attach");
    L.det = (detach_t)dlsym(h, "usbd_detach");
    L.dev = (devdesc_t)dlsym(h, "usbd_device_descriptor");
    L.cfg = (cfgdesc_t)dlsym(h, "usbd_configuration_descriptor");
    L.ifc = (ifdesc_t)dlsym(h, "usbd_interface_descriptor");
    L.ep  = (epdesc_t)dlsym(h, "usbd_endpoint_descriptor");
    L.str = (string_t)dlsym(h, "usbd_string");
    L.selcfg = (selcfg_t)dlsym(h, "usbd_select_config");
    L.selif = (selif_t)dlsym(h, "usbd_select_interface");
    L.openp = (openpipe_t)dlsym(h, "usbd_open_pipe");
    L.aborta = (abortpipe_t)dlsym(h, "usbd_abort_pipe");
    L.closep = (closepipe_t)dlsym(h, "usbd_close_pipe");
    L.aurb = (allocurb_t)dlsym(h, "usbd_alloc_urb");
    L.alloc = (alloc_t)dlsym(h, "usbd_alloc");
    L.sbulk = (setupbulk_t)dlsym(h, "usbd_setup_bulk");
    L.io = (io_t)dlsym(h, "usbd_io");
    L.ust = (urbstatus_t)dlsym(h, "usbd_urb_status");
    L.svendor = (setupvendor_t)dlsym(h, "usbd_setup_vendor");
    if (g_modo == 4 && !L.svendor) return 0;
    return L.con && L.dis && L.att && L.det && L.dev && L.cfg && L.ifc && L.ep && L.str &&
           L.selcfg && L.selif && L.openp && L.aborta && L.closep && L.aurb && L.alloc && L.sbulk && L.io && L.ust;
}

int main(int argc, char **argv)
{
    static const char *buses[2] = { "/dev/io-usb/io-usb", "/dev/io-usb/io-usb1" };
    static funcs_t funcs = { 3, al_entrar, al_salir, NULL };
    void *conn[2] = { NULL, NULL };
    const char *dir = argc > 1 ? argv[1] : "/net/mmx/fs/sda0/mib1_prueba";
    int segundos = 60, b, r, conectados = 0, k;
    char ruta[256];
    void *h;

    if (argc > 2) {
        const char *p = argv[2];
        segundos = 0;
        while (*p >= '0' && *p <= '9') segundos = segundos * 10 + (*p++ - '0');
        if (segundos < 5 || segundos > 600) segundos = 60;
    }
    if (argc > 3) {
        const char *m = argv[3];
        if (m[0] == 't') g_modo = 1;
        if (m[0] == 'b') g_modo = 2;
        if (m[0] == 'p') g_modo = 3;
        if (m[0] == 'c') g_modo = 4;
    }
    snprintf(ruta, sizeof ruta, "%s/usb_abre.txt", dir);
    g_out = fopen(ruta, "w");

    LOG("usb_abre (mib1-carplay): %d s, modo %s\n", segundos,
        g_modo == 0 ? "normal (no abre pendrives)" : g_modo == 1 ? "todo" : g_modo == 2 ? "bulk" : g_modo == 3 ? "ptp" : "carplay");
    h = dlopen("libusbdi.so.2", RTLD_NOW);
    if (!h) { const char *e = dlerror(); LOG("ERROR: no carga libusbdi.so.2 (%s)\n", e ? e : "?"); goto fin; }
    if (!cargar(h)) { LOG("ERROR: faltan funciones en libusbdi\n"); goto fin; }

    for (b = 0; b < 2; b++) {
        parm_t p;
        char *q = (char *)&p;
        for (k = 0; k < (int)sizeof p; k++) q[k] = 0;
        p.path = buses[b];
        p.vusb = 0x110;
        p.vusbd = 0x101;
        p.ident = NULL;
        p.funcs = &funcs;
        p.connect_wait = 2;
        r = L.con(&p, &conn[b]);
        if (r == 0) conectados++;
        LOG("conexion a %s: %s (codigo %d)\n", buses[b], r == 0 ? "OK" : "FALLO", r);
    }
    if (!conectados) { LOG("ERROR: no pude conectar con ningun bus\n"); goto fin; }

    int vistos = 0, calma = 0;
    for (k = 0; k < segundos * 10 && !g_ptp_ok; k++) {
        g_seg = k / 10;
        /* el iPhone se desconecta y vuelve a entrar al enchufarlo: en modo carplay se
         * espera a que pasen 3 s sin entradas ni salidas */
        if (g_avisos != vistos) { vistos = g_avisos; calma = 0; } else calma++;
        while (g_qt != g_qh && !g_ptp_ok && (g_modo != 4 || calma >= 30)) {
            instancia_t i = g_q[g_qt].inst;
            void *c = g_q[g_qt].conn;
            g_qt = (g_qt + 1) % NQ;
            atender(c, &i);
        }
        if (k % 150 == 0) LOG("[t=%3ds] vigilando...\n", g_seg);
        usleep(100000);
    }
    if (g_modo == 4 && !g_ptp_ok)
        LOG("CARPLAY: RESULTADO: NO aparecio la configuracion CarPlay (peticiones enviadas: %d)\n", g_pedido);
    if (g_colgada) {          /* al desenchufar el aparato la transferencia termina sola */
        LOG("queda una transferencia sin terminar: espero (max. 20 s)\n");
        espera_fin(20000);
        LOG("  %s\n", g_fin ? "ya ha terminado" : "sigue igual");
    }
    for (b = 0; b < 2; b++)
        if (conn[b]) L.dis(conn[b]);
fin:
    LOG("FIN usb_abre\n");
    if (g_out) fclose(g_out);
    return 0;
}
