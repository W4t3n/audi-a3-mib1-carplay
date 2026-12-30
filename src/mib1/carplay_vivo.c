/* SPDX-License-Identifier: GPL-3.0-only
 * mib1-carplay - carplay_vivo: CARPLAY POR CABLE, EN DIRECTO Y CON LA RULETA, sin adaptador.
 *   carplay_vivo <carpeta> <seg> an=800 al=800 pareja=<f> semilla=<f> cert=<p7b> clave=<pk8> airplay=<f> [sonido=no] [aparca=1] [capa=16]
 *
 * Es el programa espejo (ventana, descodificador, ruleta, aparcamiento) con otra fuente de video: el hilo hilo_carplay
 * lleva USB, confianza, iAP2, red y AirPlay. La ruleta no toca la red desde su hilo: deja los giros en una cola.
 *   girar / pulsar la ruleta: mover y elegir;  BACK corto: atras;  BACK mantenido: ir a Audi y volver;  MENU: inicio.
 * sonido=no: se le dice al iPhone que CarPlay no lleva sonido (para ver si entonces lo manda por el Bluetooth).
 * Si se desenchufa el iPhone, acaba. */
#define CARPLAY_VIVO
#include "espejo.c"
#include "../transport/carplay_usb_qnx.h"
#include "../mfi/mfi_identity.h"
#include "../carplay/iap2_carplay.h"
#include "../carplay/ncm.h"
#include "../carplay/airplay.h"

void lwip_init(void);
void sys_check_timeouts(void);

/* aviso para el filtro del menu de Audi (src/menu_audi): mientras CarPlay se ve, este fichero en memoria cambia dos
 * veces por segundo (de tamano, por no depender del reloj). Si deja de cambiar 3 s, Audi recupera la ruleta. */
#define SENAL "/dev/shmem/mib1_carplay_visible"
static void cpv_senal(int visible)
{
    static u32 t; static int puesta, larga, dicho;
    FILE *f;
    if (!visible) { if (puesta) { unlink(SENAL); puesta = 0; } return; }
    if (puesta && ya() - t < 500) return;
    t = ya();
    f = fopen(SENAL, "w");
    if (f) { larga = !larga; fwrite("11", 1, larga ? 2 : 1, f); fclose(f); puesta = 1; }
    if (!dicho) { dicho = 1; LOG("%7u ms  aviso para el filtro: %s\n", ya(), f ? "bien" : "NO SE PUEDE ESCRIBIR"); }
}

static const char *g_cert, *g_clave, *g_fap; static int g_sin_son;
static int cpv_arg(const char *a)
{
    if (!strncmp(a, "cert=", 5)) g_cert = a + 5;
    else if (!strncmp(a, "clave=", 6)) g_clave = a + 6;
    else if (!strncmp(a, "airplay=", 8)) g_fap = a + 8;
    else if (!strcmp(a, "sonido=no")) g_sin_son = 1;
    else return 0;
    return 1;
}

/* ---- ruleta -> cola -> hilo_carplay ---- */
#define NTEC 64
static struct { u8 botones; signed char giro; } g_tec[NTEC];
static volatile int g_tech, g_tect;
static u8 g_botones;                                 /* bit 0 elegir, 1 inicio, 2 atras */
static void tec_mete(int giro)
{
    int n = (g_tech + 1) % NTEC;
    if (n == g_tect) return;
    g_tec[g_tech].botones = g_botones; g_tec[g_tech].giro = (signed char)(giro > 100 ? 100 : giro < -100 ? -100 : giro);
    BARRERA();
    g_tech = n;
}
static int cpv_tecla(const dsit_evento *e)
{
    int b = e->giro ? 0 : e->tecla == DSIT_T_RULETA ? 1 : e->tecla == DSIT_T_MENU ? 2 : 0;
    if (++g_teclas < 60) LOG("%7u ms  %s %s %d%s\n", ya(), e->giro ? "giro" : "tecla", dsit_nombre_tecla(e->tecla), e->valor, g_visible ? "" : " (para Audi)");
    if (!e->giro && e->tecla == DSIT_T_BACK) {
        /* todo se decide al SOLTAR: corto = atras, largo = ir a Audi o volver. Si se pierde el aviso de soltar no pasa
         * nada (midiendolo mientras se pulsa, como en espejo, la imagen se quitaria sola) */
        static u32 t_puls;
        if (e->valor == DSIT_PULSADA) t_puls = g_movil ? ya() | 1 : 0;      /* sin CarPlay en marcha, BACK es solo de Audi: entrar en el menu verde es mantenerlo */
        else if (e->valor == DSIT_SOLTADA && t_puls) {
            u32 d = ya() - t_puls;
            t_puls = 0;
            if (d >= LARGO_MS && d < 6000) g_back_largo = 1;
            else if (d < LARGO_MS && g_visible && g_movil) { g_botones |= 4; tec_mete(0); g_botones &= (u8)~4; tec_mete(0); }
        }
        return 1;
    }
    if (b && e->valor == DSIT_SOLTADA) { if (g_botones & b) { g_botones &= (u8)~b; tec_mete(0); } return 1; }
    if (!g_visible || !g_movil) return 1;
    if (e->giro && e->tecla == DSIT_T_RULETA) { tec_mete(e->valor); tec_mete(0); }
    else if (b && e->valor == DSIT_PULSADA) { g_botones |= (u8)b; tec_mete(0); }
    return 1;
}
static void tec_manda(void)
{
    while (g_tect != g_tech) {
        u8 r[4] = { 0, 0, 0, 0 };
        BARRERA();
        r[0] = g_tec[g_tect].botones; r[3] = (u8)g_tec[g_tect].giro;
        g_tect = (g_tect + 1) % NTEC;
        ap_hid(AP_HID_RULETA, r, 4);
    }
}

/* ---- piezas que piden los modulos ---- */
static mfi_identity g_mfi;
static int g_sin_azar;
static long long cpv_ms(void) { struct timespec t; clock_gettime(0, &t); return (long long)(unsigned)t.tv_sec * 1000LL + t.tv_nsec / 1000000L; }
static void cpv_azar(unsigned char *d, unsigned n) { if (!pareja_azar(d, n)) { g_sin_azar = 1; memset(d, 0, n); } }
static int cpv_firma(const unsigned char a[32], const unsigned char b[32], unsigned char f[64])
{
    uint8_t h[32];
    if (g_sin_azar) return 0;
    mfi_airplay_auth_digest(a, b, h);
    return mfi_identity_sign_digest(&g_mfi, h, f);
}
static int ck_manda(void *c, const unsigned char *d, unsigned n) { (void)c; return carkit_manda(d, n); }
static int ck_lee(void *c, unsigned char *d, unsigned cap, unsigned t, unsigned *hay)
{
    int r = carkit_recibe(d, cap, (int)t);
    (void)c;
    if (r < 0) return -1;
    *hay = (unsigned)r;
    return 0;
}
static long long ck_ahora(void *c) { (void)c; return cpv_ms(); }
static int red_manda_ntb(void *c, const unsigned char *d, unsigned n) { (void)c; return cpusb_ncm_escribe(d, n); }
/* los avisos de iAP2 (cancion, bateria) llegan sin parar y cada linea se escribe en la SD: con video, fuera */
static void cpv_log(const char *t) { if (g_rx && !strncmp(t, "IAP2: <-", 8)) return; log_usb(t); }
static u32 g_atascos;
static void cpv_video(const unsigned char *d, unsigned n, int clave)
{
    qt_imagen im;
    if (!g_rx) g_oculto = 0;                         /* al conectar, siempre se ve */
    /* si el descodificador se queda atras, mejor un salto que ir con retraso: se espera a la siguiente completa */
    if (cola() > 15 && !g_falta_idr) { g_falta_idr = 1; if (++g_atascos < 20) LOG("%7u ms  atasco: %d en cola\n", ya(), cola()); }
    if (clave) {                                     /* lleva el SPS delante: 00 00 00 01 SPS 00 00 00 01 PPS ... */
        static qt_formato f;
        unsigned l = 5;
        while (l + 3 < n && (d[l] || d[l + 1] || d[l + 2] > 1)) l++;
        memset(&f, 0, sizeof f);
        f.codec[0] = 'c'; f.cabac = 2;
        f.vale = qt_lee_sps(d + 4, l - 4, &f);
        if (!g_nfmt || memcmp(&f, &g_fmt[g_fmt_ya], sizeof f)) qt_fmt(NULL, &f);
    }
    im.h264 = d; im.len = n; im.clave = clave; im.giro = -1;
    qt_img(NULL, &im);
}

static const char *sesion(void)
{
    static u8 rx[16384];
    static const mux_cb mcb = { NULL, cpusb_lee, cpusb_escribe, cpusb_ahora, nota_par };
    static mux_t mux;
    par_cb pc = { g_pareja, g_semilla, nota_par, aviso, sigue, espera_ms, reloj_par };
    static const iap2_io io = { ck_manda, ck_lee, ck_ahora, NULL };
    static const iap2cp_cfg cfg = { "Audi MMI", 3 };
    unsigned long long in = 0, out = 0;
    ap_cfg ac;
    iap2cp *cp;
    char err[160], mac[20];
    const unsigned char *m;
    u32 t, t_iap = 0, t_cta, t_idr = 0, t_fuera = 0;
    int r, k, malas = 0, viva = 0, fase = 0;

    if (!g_cert || !g_clave || !g_pareja) return "faltan ficheros";
    if (!mfi_identity_load(&g_mfi, g_cert, g_clave, err, sizeof err)) { LOG("MFI: %s\n", err); return "la identidad MFi"; }
    if (!cpusb_inicia(log_usb)) return "el USB de la MMI";
    g_fase = "esperando el iPhone";
    while ((r = cpusb_abre()) != 1) { if (r < 0) return cpusb_fallo(); if (g_salir) return NULL; espera_ms(50); }
    g_fase = "confianza";
    mux_prepara(&mux, &mcb);
    r = mux_saluda(&mux, 3000);
    if (r < 0) return "el iPhone se ha ido";
    if (!r) mux_supon(&mux);
    if (!pareja_claves(&pc)) return "no puedo crear las claves";
    if (pareja_confia(&mux, 120000) != PAR_OK) return "el iPhone no confia en el coche";
    if (!pareja_carkit()) return "el servicio carkit";
    LOG("%7u ms  PASO: confianza y carkit\n", ya());
    g_fase = "iAP2";
    if (!(cp = iap2cp_new(&io, &g_mfi, &cfg))) return "sin memoria";
    iap2cp_set_log(cp, cpv_log);
    iap2cp_run(cp, 60000);
    if (!iap2cp_authenticated(cp)) return "la autenticacion MFi";
    for (t = ya(); !iap2cp_carplay_available(cp) && ya() - t < 9000 && !g_salir;) iap2cp_poll(cp, 300);
    LOG("%7u ms  PASO: autenticado, CarPlay %s\n", ya(), iap2cp_carplay_available(cp) ? "disponible" : "SIN AVISO");
    g_fase = "red por USB";
    while ((r = cpusb_ncm_abre()) != 1) { if (r < 0) return cpusb_fallo(); if (g_salir) return NULL; iap2cp_poll(cp, 100); }
    m = cpusb_ncm_mac();
    snprintf(mac, sizeof mac, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
    lwip_init();
    if (ncm_start(m, red_manda_ntb, NULL)) return "la red";
    memset(&ac, 0, sizeof ac);
    ac.ancho = AN; ac.alto = AL; ac.fps = g_ritmo; ac.ancho_mm = 152; ac.alto_mm = 91;
    ac.device_id = mac; ac.fichero = g_fap; ac.cert = g_mfi.cert; ac.cert_n = (unsigned)g_mfi.cert_len;
    ac.firma = cpv_firma; ac.azar = cpv_azar; ac.log = log_usb; ac.ms = cpv_ms; ac.video = cpv_video; ac.sin_sonido = g_sin_son;
    ap_identidad(&ac);
    if (g_sin_azar) return "no hay azar bueno";
    if (ap_escucha(7000)) return "el puerto de AirPlay";
    iap2cp_set_net(cp, ncm_address(), 7000, mac, ap_publica_hex(), "950.7.1");
    LOG("%7u ms  PASO: AirPlay escuchando\n", ya());
    g_fase = "esperando a que conecte";
    t_cta = ya();
    while (!g_salir) {
        if (!viva || ya() - t_iap > 500) { t_iap = ya(); iap2cp_poll(cp, viva ? 1 : 30); }
        cpusb_ncm_notif();
        for (k = 0; k < 8; k++) {
            r = cpusb_ncm_lee(rx, sizeof rx, k ? 0 : viva ? 3 : 50);
            if (r > 0) { malas = 0; ncm_input(rx, (unsigned)r); }
            else { if (r < 0) { malas++; espera_ms(20); } break; }
        }
        sys_check_timeouts();
        ap_atiende();
        tec_manda();
        if (!viva) { ncm_counts(&in, &out); if (in) { viva = 1; cpusb_ncm_viva(); pareja_espera(3); } }
        if (ap_fase() != fase) { fase = ap_fase(); g_fase = ap_fase_texto(fase); LOG("%7u ms  PASO: %s\n", ya(), g_fase); }
        if (g_falta_idr && fase == AP_VIDEO && ya() - t_idr > 700) { t_idr = ya(); ap_pide_clave(); }       /* se ha perdido alguna */
        if (ya() - t_cta > 30000) { t_cta = ya(); LOG("%7u ms  imagenes: llegan %u, pintadas %d, en cola %d, atascos %u, ventana %s\n", ya(), g_rx, g_pintadas, cola(), g_atascos, g_win ? "puesta" : "quitada"); }
        if (cpusb_hay()) t_fuera = 0;
        else if (!t_fuera) t_fuera = ya() | 1;
        if (malas > 40 || (t_fuera && ya() - t_fuera > 1500)) { LOG("%7u ms  iPhone desenchufado\n", ya()); break; }
    }
    /* a 60 por segundo no ha dado abasto: el guion pedira 30 la proxima vez */
    if (g_atascos > 3 && g_ritmo > 30) guarda("lento", "30\n", 3);
    g_movil = 0;
    ap_acaba();
    return NULL;
}
static void *hilo_carplay(void *nada)
{
    const char *mal = sesion();
    (void)nada;
    if (mal) { g_fallo = mal; LOG("%7u ms  FALLO: %s\n", ya(), mal); }
    g_movil = 0;
    g_salir = 1;
    mfi_identity_wipe(&g_mfi);
    cpusb_suelta(1);
    return NULL;
}
