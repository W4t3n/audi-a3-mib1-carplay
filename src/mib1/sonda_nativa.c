/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - sonda_nativa: prueba en el coche de la vía nativa de CarPlay.
 * Encadena, con log de cada paso hasta donde llegue:
 *   1. abrir el multiplexor Apple de la config 6 (carplay_usb_qnx)
 *   2. "Confiar en este ordenador" + sesión TLS (src/pareja, ya probado en el coche)
 *   3. com.apple.carkit.service (pareja_carkit): abre el stream de iAP2
 *   4. iAP2: identificación + AUTENTICACIÓN con la identidad MFi + CarPlayAvailability
 *
 * Es solo un sondeo: no pinta vídeo. Dice en pantalla y en el informe hasta qué paso
 * se ha llegado. La autenticación es el "sí o no" de toda la vía nativa.
 *
 * Uso: sonda_nativa <carpeta_informe> <cert.p7b> <key.pk8> <pareja.txt> <semilla> [segundos]
 *
 * La clave privada MFi se lee de <key.pk8> en marcha. Para esta prueba se copia a la SD;
 * bórrala al acabar si no quieres dejarla ahí. */
#include "mini_libc.h"

#include "carplay_usb_qnx.h"
#include "mux_apple.h"
#include "pareja.h"
#include "iap2_carplay.h"
#include "mfi_identity.h"
#include "ncm.h"
#include "airplay.h"
#include "lwip/init.h"
#include "lwip/timeouts.h"

#define PUERTO_AIRPLAY 7000

static FILE *g_inf;
static long g_fin_ms;
static long ms(void) { struct timespec t; clock_gettime(0, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }

static void LOG(const char *s)
{
    printf("%s", s);
    if (g_inf) { fprintf(g_inf, "%s", s); fflush(g_inf); }
}
static void logf2(const char *f, ...)
{
    char b[400]; __builtin_va_list a; __builtin_va_start(a, f); vsnprintf(b, sizeof b, f, a); __builtin_va_end(a); LOG(b);
}

/* callbacks de pareja */
static void par_nota(const char *s) { LOG(s); }
static void par_aviso(const char *s) { logf2(">>> %s\n", s); }
static int  par_sigue(void) { return ms() < g_fin_ms; }
static void par_duerme(int m) { usleep(m * 1000); }
static unsigned par_ahora(void) { return (unsigned)ms(); }

/* iap2_io sobre el stream carkit */
static unsigned g_ck_in, g_ck_out;
static int ck_write(void *c, const unsigned char *d, unsigned n) { (void)c; g_ck_out += n; return carkit_manda(d, n); }
static int ck_read(void *c, unsigned char *b, unsigned cap, unsigned msv, unsigned *got)
{
    int r = carkit_recibe(b, cap, (int)msv);
    (void)c;
    if (r < 0) return -1;
    *got = r > 0 ? (unsigned)r : 0;
    if (r > 0) { if (!g_ck_in) LOG("CARKIT: llegan datos del iPhone en iAP2\n"); g_ck_in += (unsigned)r; }
    return 0;
}
static long long ck_now(void *c) { (void)c; return ms(); }

/* envío de un bloque NTB al pipe bulk OUT de NCM (firma de ncm_send_fn) */
static int ncm_send(void *ctx, const unsigned char *d, unsigned n) { (void)ctx; return cpusb_ncm_escribe(d, n); }
#define TAMN_RX 16384

/* ---- N7: receptor AirPlay ---- */
static mfi_identity g_id;
static long long msll(void) { struct timespec t; clock_gettime(0, &t); return (long long)(unsigned)t.tv_sec * 1000LL + t.tv_nsec / 1000000L; }
static int g_sin_azar;
static void ap_da_azar(unsigned char *d, unsigned n) { if (!pareja_azar(d, n)) { g_sin_azar = 1; memset(d, 0, n); } }
static int ap_firma(const unsigned char a[32], const unsigned char b[32], unsigned char sig[64])
{
    uint8_t h[32];
    if (g_sin_azar) return 0;
    mfi_airplay_auth_digest(a, b, h);
    return mfi_identity_sign_digest(&g_id, h, sig);
}
/* el video se guarda en memoria y al final va a la SD: el programa espejo lo ensena (su tope son 4 MB) */
#define TOPE_VIDEO (3900u * 1024)
static unsigned char *g_vid; static unsigned g_nvid; static int g_vid_lleno;
static void ap_video(const unsigned char *d, unsigned n, int clave)
{
    if (!g_vid && !(g_vid = (unsigned char *)malloc(TOPE_VIDEO))) return;
    if (!g_nvid && !clave) return;                       /* empezar por una imagen completa */
    if (g_vid_lleno || g_nvid + n > TOPE_VIDEO) { g_vid_lleno = 1; return; }
    memcpy(g_vid + g_nvid, d, n); g_nvid += n;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    const char *cert = argc > 2 ? argv[2] : "certs/certificate.p7b";
    const char *key  = argc > 3 ? argv[3] : "certs/identity.pk8";
    const char *pfile = argc > 4 ? argv[4] : "pareja/iphone.txt";
    const char *semilla = argc > 5 ? argv[5] : "pareja/semilla";
    const char *fap = argc > 7 ? argv[7] : NULL;          /* identidad de AirPlay y moviles emparejados (secreto) */
    int segundos = 120;
    char ruta[512], err[160];
    if (argc > 6) { const char *s = argv[6]; segundos = 0; while (*s >= '0' && *s <= '9') segundos = segundos * 10 + (*s++ - '0'); }
    par_cb pcb;
    mux_t mux;
    mux_cb mcb;
    iap2_io io;
    iap2cp_cfg cfg;
    iap2cp *cp;
    int r, paso = 0;

    snprintf(ruta, sizeof ruta, "%s/sonda_nativa.txt", dir);
    g_inf = fopen(ruta, "w");
    g_fin_ms = ms() + (long)segundos * 1000;
    LOG("=== sonda_nativa: vía CarPlay nativo ===\n");

    /* identidad MFi */
    if (!mfi_identity_load(&g_id, cert, key, err, sizeof err)) {
        logf2("MFI: no carga la identidad: %s\n", err);
        LOG("RESULTADO: FALLO (identidad)\n"); return 1;
    }
    LOG("MFI: identidad cargada (certificado y clave P-256)\n");

    /* USB: multiplexor de la config 6 */
    if (!cpusb_inicia(LOG)) { LOG("USB: no arranca\nRESULTADO: FALLO (USB)\n"); return 1; }
    LOG("USB: esperando a abrir el multiplexor de la config 6...\n");
    for (;;) {
        r = cpusb_abre();
        if (r == 1) break;
        if (r < 0) { logf2("USB: %s\n", cpusb_fallo()); LOG("RESULTADO: FALLO (multiplexor)\n"); return 1; }
        if (!par_sigue()) { LOG("USB: se acabó el tiempo\nRESULTADO: FALLO (sin iPhone)\n"); return 1; }
        usleep(100000);
    }
    paso = 1; LOG("PASO 1 OK: multiplexor de CarPlay abierto\n");

    /* pareja: confiar + TLS */
    memset(&mcb, 0, sizeof mcb);
    mcb.yo = NULL; mcb.lee = cpusb_lee; mcb.escribe = cpusb_escribe; mcb.ahora = cpusb_ahora; mcb.nota = par_nota;
    mux_prepara(&mux, &mcb);
    r = mux_saluda(&mux, 3000);          /* saludo de versión del multiplexor (una vez por config) */
    if (r < 0) { LOG("MUX: el iPhone se fue en el saludo\nRESULTADO: FALLO (mux)\n"); cpusb_suelta(1); return 1; }
    if (!r) { LOG("MUX: sin respuesta al saludo; supongo que ya estaba saludado\n"); mux_supon(&mux); }
    else LOG("MUX: saludo de versión OK\n");
    memset(&pcb, 0, sizeof pcb);
    pcb.fichero = pfile; pcb.semilla = semilla; pcb.nota = par_nota; pcb.aviso = par_aviso;
    pcb.sigue = par_sigue; pcb.duerme = par_duerme; pcb.ahora = par_ahora;
    if (!pareja_claves(&pcb)) { LOG("PAREJA: no hay claves\nRESULTADO: FALLO (claves)\n"); cpusb_suelta(1); return 1; }
    r = pareja_confia(&mux, segundos * 1000);
    if (r != PAR_OK) { logf2("PAREJA: confiar -> %d\n", r); LOG("RESULTADO: FALLO (confiar/TLS)\n"); cpusb_suelta(1); return 1; }
    paso = 2; LOG("PASO 2 OK: el iPhone confía en el coche y hay sesión TLS\n");

    /* carkit: abre el stream de iAP2 */
    if (!pareja_carkit()) { LOG("CARKIT: no abre\nRESULTADO: FALLO (carkit)\n"); cpusb_suelta(1); return 1; }
    paso = 3; LOG("PASO 3 OK: servicio carkit abierto (stream para iAP2)\n");

    /* iAP2: identificación + autenticación MFi */
    io.write = ck_write; io.read = ck_read; io.now_ms = ck_now; io.ctx = NULL;
    cfg.nombre = "Audi MMI"; cfg.ncm_interface = 3;      /* NCM Control de la config 6 (N3) */
    cp = iap2cp_new(&io, &g_id, &cfg);
    if (!cp) { LOG("IAP2: sin memoria\nRESULTADO: FALLO\n"); cpusb_suelta(1); return 1; }
    iap2cp_set_log(cp, LOG);
    r = iap2cp_run(cp, segundos * 1000);
    logf2("IAP2: bytes carkit enviados=%u recibidos=%u\n", g_ck_out, g_ck_in);
    if (iap2cp_authenticated(cp)) {
        paso = 4; LOG("PASO 4 OK: AUTENTICACIÓN MFi SUPERADA\n");

        /* 1) con el multiplexor limpio, esperamos CarPlayAvailability (4300) ANTES de tocar NCM */
        for (r = 0; r < 30 && !iap2cp_carplay_available(cp) && par_sigue(); r++) iap2cp_poll(cp, 300);
        if (iap2cp_carplay_available(cp)) { paso = 5; LOG("PASO 5 OK: el iPhone dice que CarPlay está DISPONIBLE\n"); }
        else LOG("IAP2: no llegó CarPlayAvailability (4300); sigo igualmente con NCM\n");

        /* 2) enlace de red CDC-NCM + pila lwIP + receptor AirPlay */
        LOG("N6: abriendo el enlace de red CDC-NCM de la config 6...\n");
        for (;;) {
            r = cpusb_ncm_abre();
            if (r == 1) break;
            if (r < 0) { logf2("N6: %s\n", cpusb_fallo()); break; }
            if (!par_sigue()) { LOG("N6: se acabó el tiempo esperando NCM\n"); break; }
            iap2cp_poll(cp, 100);              /* seguir atendiendo iAP2 mientras tanto */
        }
        if (cpusb_ncm_hay()) {
            const unsigned char *mac = cpusb_ncm_mac();
            char macs[20];
            paso = 6; LOG("PASO 6 OK: interfaz de datos NCM abierta\n");
            snprintf(macs, sizeof macs, "%02x:%02x:%02x:%02x:%02x:%02x",
                     mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
            lwip_init();
            if (ncm_start(mac, ncm_send, NULL) == 0) {
                ap_cfg ac;
                static unsigned char rx[TAMN_RX];
                unsigned long long in = 0, out = 0;
                long t0 = ms(), t_cuenta = t0 + 5000, t_iap = 0, t_vid = 0;
                int ncm_err = 0, mux_mal = 0, viva = 0;
                memset(&ac, 0, sizeof ac);
                ac.ancho = 800; ac.alto = 480; ac.fps = 30; ac.ancho_mm = 152; ac.alto_mm = 91;
                ac.device_id = macs; ac.fichero = fap;
                ac.cert = g_id.cert; ac.cert_n = (unsigned)g_id.cert_len;
                ac.firma = ap_firma; ac.azar = ap_da_azar; ac.log = LOG; ac.ms = msll; ac.video = ap_video; ac.clave_quieta = 1;
                ap_identidad(&ac);
                logf2("N6: direccion IPv6 %s\n", ncm_address());
                if (g_sin_azar) LOG("N7: sin azar bueno no sigo\n");
                else if (ap_escucha(PUERTO_AIRPLAY)) LOG("N7: no pude abrir el puerto de AirPlay\n");
                else { paso = 7; LOG("PASO 7 OK: receptor AirPlay escuchando\n"); }
                if (paso == 7) iap2cp_set_net(cp, ncm_address(), PUERTO_AIRPLAY, macs, ap_publica_hex(), "950.7.1");
                while (paso >= 7 && par_sigue()) {
                    int nn, k;
                    /* con la red viva, iAP2 (que espera hasta 50 ms) solo cada medio segundo */
                    if (!viva || ms() - t_iap > 500) { t_iap = ms(); if (iap2cp_poll(cp, viva ? 1 : 30) < 0 && !mux_mal) { mux_mal = 1; LOG("N7: el canal iAP2 da error\n"); } }
                    cpusb_ncm_notif();
                    if (ncm_err < 60) for (k = 0; k < 8; k++) {
                        nn = cpusb_ncm_lee(rx, sizeof rx, k ? 0 : viva ? 4 : 50);
                        if (nn > 0) { ncm_err = 0; ncm_input(rx, (unsigned)nn); }
                        else { if (nn < 0) { ncm_err++; usleep(40000); } break; }
                    } else { LOG("N7: el USB de la red ha dejado de leer\n"); break; }
                    sys_check_timeouts();
                    ap_atiende();
                    ncm_counts(&in, &out);
                    if (!viva && in) { viva = 1; cpusb_ncm_viva(); LOG("N6: entra trafico de red del iPhone\n"); }
                    if (ap_fase() >= AP_CONECTA && paso < 8) { paso = 8; LOG("PASO 8 OK: el iPhone conecta con el receptor AirPlay\n"); }
                    if (ap_imagenes() && !t_vid) { t_vid = ms(); paso = 9; LOG("PASO 9 OK: LLEGA LA IMAGEN DE CARPLAY\n"); }
                    if (t_vid && (ms() - t_vid > 40000 || g_vid_lleno)) break;            /* bastante para verlo */
                    if (!in && ms() - t0 > 60000) { LOG("N6: 60 s sin trafico de red\n"); break; }
                    if (ms() > t_cuenta) {
                        logf2("N7: red in=%u out=%u, fase %s, imagenes %u\n", (unsigned)in, (unsigned)out, ap_fase_texto(ap_fase()), ap_imagenes());
                        t_cuenta = ms() + 5000;
                    }
                }
                if (ap_fase()) { ap_acaba(); sys_check_timeouts(); }
                logf2("N7: FINAL red in=%u out=%u; hasta: %s; imagenes %u, video %u KB\n", (unsigned)in, (unsigned)out, ap_fase_texto(ap_fase()), ap_imagenes(), g_nvid >> 10);
                if (g_nvid) {
                    FILE *f;
                    snprintf(ruta, sizeof ruta, "%s/carplay.h264", dir);
                    f = fopen(ruta, "w");
                    if (f) { fwrite(g_vid, 1, g_nvid, f); fclose(f); }
                }
            } else LOG("N6: ncm_start falló\n");
        }

        if (paso >= 9)      LOG("RESULTADO: CARPLAY MANDA IMAGEN\n");
        else if (paso >= 7) logf2("RESULTADO: AirPlay llega hasta: %s\n", ap_fase_texto(ap_fase()));
        else if (paso >= 6) LOG("RESULTADO: NCM abierto pero sin pila IP o sin escucha; revisar log\n");
        else                LOG("RESULTADO: autenticación OK pero NCM no abrió (ver log)\n");
    } else {
        logf2("IAP2: identificado=%d autenticado=%d fallo=%d\n",
              iap2cp_identified(cp), iap2cp_authenticated(cp), iap2cp_failed(cp));
        logf2("RESULTADO: llegó hasta el PASO %d\n", paso);
    }

    mfi_identity_wipe(&g_id);
    iap2cp_free(cp);
    cpusb_suelta(1);
    return 0;
}
