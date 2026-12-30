/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - usb_lista: detector USB propio para la MMI (MMX, QNX 6.5).
 *
 * Se conecta a los dos buses USB del MMX con libusbdi (usbd_connect) y
 * apunta cada dispositivo que aparece o desaparece: bus, numero, VID:PID,
 * clase e interfaz. SOLO OBSERVA: no hace usbd_attach, asi que no quita el
 * dispositivo a los drivers de la MMI (pendrive, iPod...).
 *
 * Estructuras y versiones comprobadas desensamblando la libusbdi.so.2 y el
 * io-usb de esta MMI: el servidor acepta vusb 0 o 0x110 y vusbd 0 o 0x101;
 * ident = 5 x uint32; funcs = {nentries, insertion, removal, event};
 * el aviso de insercion recibe (conexion, instancia) con la ident en +4.
 *
 * Uso: usb_lista <carpeta_informe> [segundos]   (por defecto 60 s) */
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

typedef int (*connect_t)(parm_t *, void **);
typedef int (*disconnect_t)(void *);

static FILE *g_out;
static volatile int g_vistos;
static int g_seg;

/* los argumentos se evaluan UNA sola vez: antes iban a printf y a fprintf, y un
 * LOG(..., cerrar_ventana()) la cerraba dos veces y bloqueaba la pantalla (22-12-2026) */
#define LOG(...) do { char log_[1200]; snprintf(log_, sizeof log_, __VA_ARGS__); printf("%s", log_); \
    if (g_out) { fprintf(g_out, "%s", log_); fflush(g_out); } } while (0)

static const char *clase(u32 c)
{
    switch (c) {
    case 0x00: return "(por interfaz)";
    case 0x01: return "audio";
    case 0x02: return "comunicaciones";
    case 0x03: return "HID";
    case 0x06: return "imagen/PTP";
    case 0x08: return "almacenamiento (pendrive)";
    case 0x09: return "hub";
    case 0x0a: return "datos CDC";
    case 0xe0: return "inalambrico";
    case 0xef: return "miscelaneo";
    case 0xfe: return "especifica de aplicacion";
    case 0xff: return "del fabricante";
    default:   return "?";
    }
}

static void mostrar(const char *que, instancia_t *i)
{
    const char *nota = "";
    if (i->ident.vendor == 0x05ac) nota = "  <- Apple (iPhone/iPod)";
    if (i->ident.vendor == 0x1314) nota = "  <- Carlinkit";
    LOG("[t=%3ds] %s bus=%u disp=%u VID:PID=%04x:%04x clase=%02x/%02x/%02x %s iface=%u cfg=%u%s\n",
        g_seg, que, i->path, i->devno, i->ident.vendor & 0xffff, i->ident.device & 0xffff,
        i->ident.dclass & 0xff, i->ident.subclass & 0xff, i->ident.protocol & 0xff,
        clase(i->ident.dclass & 0xff), i->iface, i->config, nota);
}

static void al_entrar(void *conn, instancia_t *i) { (void)conn; g_vistos++; mostrar("ENTRA", i); }
static void al_salir(void *conn, instancia_t *i)  { (void)conn; mostrar("SALE ", i); }

int main(int argc, char **argv)
{
    static const char *buses[2] = { "/dev/io-usb/io-usb", "/dev/io-usb/io-usb1" };
    static funcs_t funcs = { 3, al_entrar, al_salir, NULL };
    void *conn[2] = { NULL, NULL };
    const char *dir = argc > 1 ? argv[1] : "/net/mmx/fs/sda0/mib1_prueba";
    int segundos = 60, b, r, conectados = 0;
    char ruta[256];
    void *h;
    connect_t con;
    disconnect_t dis;

    if (argc > 2) {
        const char *p = argv[2];
        segundos = 0;
        while (*p >= '0' && *p <= '9') segundos = segundos * 10 + (*p++ - '0');
        if (segundos < 5 || segundos > 600) segundos = 60;
    }
    snprintf(ruta, sizeof ruta, "%s/usb_lista.txt", dir);
    g_out = fopen(ruta, "w");

    LOG("usb_lista (mib1-carplay): vigilo los 2 buses USB durante %d s\n", segundos);
    LOG("Enchufa y desenchufa lo que quieras en la toma AMI mientras tanto.\n");

    h = dlopen("libusbdi.so.2", RTLD_NOW);
    if (!h) { const char *e = dlerror(); LOG("ERROR: no carga libusbdi.so.2 (%s)\n", e ? e : "?"); goto fin; }
    con = (connect_t)dlsym(h, "usbd_connect");
    dis = (disconnect_t)dlsym(h, "usbd_disconnect");
    if (!con || !dis) { LOG("ERROR: faltan funciones en libusbdi\n"); goto fin; }

    for (b = 0; b < 2; b++) {
        parm_t p;
        char *q = (char *)&p;
        unsigned k;
        for (k = 0; k < sizeof p; k++) q[k] = 0;
        p.path = buses[b];
        p.vusb = 0x110;
        p.vusbd = 0x101;
        p.ident = NULL;          /* NULL = cualquier dispositivo */
        p.funcs = &funcs;
        p.connect_wait = 2;
        r = con(&p, &conn[b]);
        if (r == 0) conectados++;
        LOG("conexion a %s: %s (codigo %d)\n", buses[b], r == 0 ? "OK" : "FALLO", r);
    }
    if (!conectados) { LOG("ERROR: no pude conectar con ningun bus\n"); goto fin; }

    for (g_seg = 0; g_seg < segundos; g_seg++) {
        if (g_seg % 15 == 0) LOG("[t=%3ds] vigilando... (dispositivos vistos: %d)\n", g_seg, g_vistos);
        sleep(1);
    }
    for (b = 0; b < 2; b++)
        if (conn[b]) dis(conn[b]);

    LOG("RESUMEN: %d avisos de dispositivo en %d s\n", g_vistos, segundos);
    if (!g_vistos)
        LOG("No se vio NINGUN dispositivo: la toma AMI no esta pasando datos USB.\n");
fin:
    LOG("FIN usb_lista\n");
    if (g_out) fclose(g_out);
    return 0;
}
