/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - iap2_carplay.c  (ver iap2_carplay.h)
 * Implementación propia; protocolo de nbt-android-auto (cp_iap2.c,
 * GPL-3.0-only, (C) 2026 Valentin Radu) y xcertplay. */
#include "iap2_carplay.h"

#ifdef MIB1_MMI
#include "mini_libc.h"
#else
#include <stdlib.h>
#include <string.h>
#endif

struct iap2cp {
    iap2 *ap;
    const mfi_identity *id;
    iap2cp_cfg cfg;
    int identified, authenticated, carplay, failed, basic;
    void (*log)(const char *);
    /* parámetros de red para CarPlayStartSession (0x4301), por cable */
    int  net_listo, start_enviado, started;
    char address[48], mac[20], public_key[72], source_version[24];
    unsigned port;
};

/* descriptor HID del "mando de reproducción" (como xcertplay): va en StartHID (0x6800) */
static const unsigned char MEDIA_REMOTE[] = {
    0x05, 0x0c, 0x09, 0x01, 0xa1, 0x01, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01,
    0x95, 0x04, 0x09, 0xb0, 0x09, 0xb1, 0x09, 0xb5, 0x09, 0xb6, 0x81, 0x02,
    0x75, 0x04, 0x95, 0x01, 0x81, 0x03, 0xc0 };

static void cplog(iap2cp *c, const char *s) { if (c->log) c->log(s); }
static void cplog_id(iap2cp *c, const char *pre, unsigned id)
{
    char b[48]; const char *hx = "0123456789abcdef"; int i = 0;
    while (pre[i]) { b[i] = pre[i]; i++; }
    b[i++] = hx[(id >> 12) & 15]; b[i++] = hx[(id >> 8) & 15];
    b[i++] = hx[(id >> 4) & 15]; b[i++] = hx[id & 15]; b[i++] = '\n'; b[i] = 0;
    if (c->log) c->log(b);
}

void iap2cp_set_log(iap2cp *c, void (*log)(const char *)) { if (c) c->log = log; }

/* mensajes que mandamos / aceptamos (ids del protocolo, no contenido). Modo cable, básico. */
static const unsigned short SENT[] = {0x5000, 0x5002, 0x5200, 0x5203, 0xae00, 0xae02,
                                      0x4157, 0x4159, 0x4154, 0x4156, 0xae03, 0x4301,
                                      0x6800, 0x6802, 0x6803};
static const unsigned short TAKEN[] = {0xea00, 0xea01, 0x5001, 0x5201, 0x5202, 0x5204,
                                       0xae01, 0x4158, 0x4155, 0x4300, 0x6801};

static int send_identification(iap2cp *c)
{
    unsigned char b[1024], g[128];
    unsigned at = 0, gn;
    at = iap2_prm_str(b, at, 0, "Audi MMI");
    at = iap2_prm_str(b, at, 1, "MIB1");
    at = iap2_prm_str(b, at, 2, "Audi");
    at = iap2_prm_str(b, at, 3, "mib1-carplay");
    at = iap2_prm_str(b, at, 4, "1.0");
    at = iap2_prm_str(b, at, 5, "1.0");
    at = iap2_prm_u16s(b, at, 6, SENT, sizeof SENT / sizeof SENT[0]);
    at = iap2_prm_u16s(b, at, 7, TAKEN, sizeof TAKEN / sizeof TAKEN[0]);
    at = iap2_prm_u8(b, at, 8, 2);            /* alimentación: USB host */
    at = iap2_prm_u16(b, at, 9, 20);          /* máximo de protocolos EA */
    gn = iap2_prm_u8(g, 0, 0, 1);             /* grupo 10: protocolo de accesorio externo */
    gn = iap2_prm_str(g, gn, 1, "com.mib1.carplay");
    gn = iap2_prm_u8(g, gn, 2, 0);
    at = iap2_prm(b, at, 10, g, gn);
    at = iap2_prm_str(b, at, 12, "en");
    at = iap2_prm_str(b, at, 13, "en");
    gn = iap2_prm_u16(g, 0, 0, 0);            /* grupo 16: USBHostTransport con la interfaz NCM */
    gn = iap2_prm_str(g, gn, 1, "USBHostTransport");
    gn = iap2_prm(g, gn, 2, 0, 0);
    gn = iap2_prm_u8(g, gn, 3, c->cfg.ncm_interface);
    gn = iap2_prm(g, gn, 4, 0, 0);
    at = iap2_prm(b, at, 16, g, gn);
    gn = iap2_prm_u16(g, 0, 0, 0);            /* grupo 18: mando HID de reproducción */
    gn = iap2_prm_str(g, gn, 1, "Media Playback Remote");
    gn = iap2_prm_u8(g, gn, 2, 1);
    at = iap2_prm(b, at, 18, g, gn);
    return iap2_send(c->ap, 0x1d01, b, at);
}

/* autenticación MFi: 0xaa00 pide el certificado; 0xaa02 un reto de 32 bytes que firmamos */
static int auth_cert(iap2cp *c)
{
    unsigned char out[MFI_CERT_MAX + 8];
    unsigned at = iap2_prm(out, 0, 0, c->id->cert, (unsigned)c->id->cert_len);
    return iap2_send(c->ap, 0xaa01, out, at);
}
static int auth_sign(iap2cp *c, const unsigned char *p, unsigned n)
{
    unsigned char out[80], sig[64];
    const unsigned char *reto;
    unsigned len = 0, at;
    reto = iap2_prm_find(p, n, 0, &len);
    if (!reto || len != 32) { c->failed = 1; return -1; }
    if (!mfi_identity_sign_digest(c->id, reto, sig)) { c->failed = 1; return -1; }
    at = iap2_prm(out, 0, 0, sig, 64);
    return iap2_send(c->ap, 0xaa03, out, at);
}

/* Secuencia de arranque tras autenticar (como start_control de la referencia / xcertplay):
 * potencia, suscripciones de NowPlaying/llamadas/listas y el HID del mando. El iPhone espera
 * que el accesorio declare esto antes de subir CarPlay (y el enlace NCM). */
static void start_control(iap2cp *c)
{
    unsigned char b[512], g[96];
    unsigned at, gn, i;
    if (c->started) return;
    /* potencia (cable): puede tomar 1000 mA, cargando */
    at = iap2_prm_u16(b, 0, 0, 1000);
    at = iap2_prm_u8(b, at, 1, 1);
    iap2_send(c->ap, 0xae03, b, at);
    /* 0x5000 StartNowPlayingUpdates: grupo NowPlaying {1,4,6,12,26} y grupo playback {0,1,2,3,7} */
    gn = iap2_prm(g, 0, 1, 0, 0); gn = iap2_prm(g, gn, 4, 0, 0); gn = iap2_prm(g, gn, 6, 0, 0);
    gn = iap2_prm(g, gn, 12, 0, 0); gn = iap2_prm(g, gn, 26, 0, 0);
    at = iap2_prm(b, 0, 0, g, gn);
    gn = iap2_prm(g, 0, 0, 0, 0); gn = iap2_prm(g, gn, 1, 0, 0); gn = iap2_prm(g, gn, 2, 0, 0);
    gn = iap2_prm(g, gn, 3, 0, 0); gn = iap2_prm(g, gn, 7, 0, 0);
    at = iap2_prm(b, at, 1, g, gn);
    iap2_send(c->ap, 0x5000, b, at);
    /* 0x5200 guía de ruta (id 1, cable) */
    at = iap2_prm_u16(b, 0, 0, 1);
    iap2_send(c->ap, 0x5200, b, at);
    /* 0xae00 */
    at = iap2_prm(b, 0, 4, 0, 0); at = iap2_prm(b, at, 5, 0, 0); at = iap2_prm(b, at, 6, 0, 0);
    iap2_send(c->ap, 0xae00, b, at);
    /* 0x4157 */
    at = iap2_prm(b, 0, 0, 0, 0); at = iap2_prm(b, at, 4, 0, 0); at = iap2_prm(b, at, 5, 0, 0);
    iap2_send(c->ap, 0x4157, b, at);
    /* 0x4154 */
    at = iap2_prm(b, 0, 0, 0, 0); at = iap2_prm(b, at, 1, 0, 0); at = iap2_prm(b, at, 2, 0, 0);
    at = iap2_prm(b, at, 3, 0, 0); at = iap2_prm(b, at, 4, 0, 0); at = iap2_prm(b, at, 11, 0, 0);
    iap2_send(c->ap, 0x4154, b, at);
    /* listas 0x4170 */
    for (gn = 0, i = 0; i <= 9; i++) gn = iap2_prm(g, gn, i, 0, 0);
    at = iap2_prm(b, 0, 1, g, gn);
    at = iap2_prm_u16(b, at, 3, 25);
    at = iap2_prm_u8(b, at, 4, 1);
    for (gn = 0, i = 0; i <= 5; i++) gn = iap2_prm(g, gn, i, 0, 0);
    at = iap2_prm(b, at, 6, g, gn);
    at = iap2_prm_u16(b, at, 8, 0);
    iap2_send(c->ap, 0x4170, b, at);
    /* 0x6800 StartHID (mando de reproducción) */
    at = iap2_prm_u16(b, 0, 0, 0);
    at = iap2_prm_u16(b, at, 1, 2);
    at = iap2_prm_u16(b, at, 2, 1);
    at = iap2_prm(b, at, 4, MEDIA_REMOTE, sizeof MEDIA_REMOTE);
    iap2_send(c->ap, 0x6800, b, at);
    c->started = 1;
    cplog(c, "IAP2: -> arranque (potencia, NowPlaying, listas, HID) enviado\n");
}

/* CarPlayStartSession (0x4301), modo cable: grupo param 0 = { param 0 = dirección IPv6 },
 * param 2 = puerto AirPlay (u32 BE), param 3 = MAC, param 4 = clave Ed25519 (hex),
 * param 5 = versión de origen. (La referencia añade el grupo Wi-Fi solo si es inalámbrico.) */
static int carplay_start(iap2cp *c)
{
    unsigned char b[512], g[128], pb[4];
    unsigned at, gn;
    if (c->start_enviado) return 0;
    gn = iap2_prm_str(g, 0, 0, c->address);
    at = iap2_prm(b, 0, 0, g, gn);
    pb[0] = (unsigned char)(c->port >> 24); pb[1] = (unsigned char)(c->port >> 16);
    pb[2] = (unsigned char)(c->port >> 8);  pb[3] = (unsigned char)c->port;
    at = iap2_prm(b, at, 2, pb, 4);
    at = iap2_prm_str(b, at, 3, c->mac);
    at = iap2_prm_str(b, at, 4, c->public_key);
    at = iap2_prm_str(b, at, 5, c->source_version);
    cplog(c, "IAP2: -> CarPlayStartSession (4301) con direccion/puerto/MAC/clave\n");
    c->start_enviado = 1;
    return iap2_send(c->ap, 0x4301, b, at);
}

static void on_msg(void *user, unsigned id, const unsigned char *p, unsigned n)
{
    iap2cp *c = (iap2cp *)user;
    cplog_id(c, "IAP2: <- ", id);
    switch (id) {
    case 0x1d00: send_identification(c); break;           /* StartIdentification */
    case 0x1d02: c->identified = 1; break;                /* IdentificationAccepted */
    case 0x1d03: {                                        /* IdentificationRejected */
        unsigned a = 0;
        cplog(c, "IAP2: identificacion RECHAZADA; parametros que no acepta:\n");
        while (a + 4 <= n) {
            unsigned k = ((unsigned)p[a] << 8) | p[a + 1];
            cplog_id(c, "IAP2:   parametro ", ((unsigned)p[a + 2] << 8) | p[a + 3]);
            if (k < 4) break;
            a += k;
        }
        if (!c->basic) { c->basic = 1; send_identification(c); }
        else c->failed = 1;
        break;
    }
    case 0xaa00: auth_cert(c); break;                     /* RequestAuthenticationCertificate */
    case 0xaa02: auth_sign(c, p, n); break;               /* RequestAuthenticationChallengeResponse */
    case 0xaa04: c->failed = 1; break;                    /* AuthenticationFailed */
    case 0xaa05:                                          /* AuthenticationSucceeded */
        c->authenticated = 1;
        start_control(c);                                 /* arranque: el iPhone lo espera antes de CarPlay */
        break;
    case 0x4300:                                          /* CarPlayAvailabilityUpdate */
        c->carplay = 1;
        if (c->net_listo) carplay_start(c);               /* respondemos StartSession si la red ya está */
        break;
    default: break;
    }
}

iap2cp *iap2cp_new(const iap2_io *io, const mfi_identity *id, const iap2cp_cfg *cfg)
{
    iap2cp *c = (iap2cp *)malloc(sizeof(*c));
    if (!c) return NULL;
    memset(c, 0, sizeof(*c));
    c->id = id;
    c->cfg = *cfg;
    c->ap = iap2_new(io, on_msg, c);
    if (!c->ap) { free(c); return NULL; }
    return c;
}
void iap2cp_free(iap2cp *c) { if (c) { iap2_free(c->ap); free(c); } }

int iap2cp_run(iap2cp *c, unsigned ms)
{
    int vueltas = (int)(ms < 300 ? 1 : ms / 300);
    cplog(c, "IAP2: enviando marcador + SYN, esperando al iPhone...\n");
    if (iap2_start(c->ap, ms < 8000 ? ms : 8000)) {
        cplog(c, "IAP2: el iPhone NO respondio al SYN (enlace sin sincronizar)\n");
        return -1;
    }
    cplog(c, "IAP2: enlace sincronizado (ACK enviado); espero StartIdentification\n");
    for (; vueltas > 0; vueltas--) {
        if (c->failed) return -1;
        if (c->authenticated) return 0;
        if (iap2_poll(c->ap, 300) < 0) return -1;
    }
    return c->authenticated ? 0 : -1;
}

int iap2cp_poll(iap2cp *c, unsigned ms) { return iap2_poll(c->ap, ms); }

static void copia(char *d, unsigned max, const char *s)
{
    unsigned i;
    for (i = 0; s && s[i] && i < max - 1; i++) d[i] = s[i];
    d[i] = 0;
}

void iap2cp_set_net(iap2cp *c, const char *address, unsigned port, const char *mac,
                    const char *public_key, const char *source_version)
{
    if (!c) return;
    copia(c->address, sizeof c->address, address);
    copia(c->mac, sizeof c->mac, mac);
    copia(c->public_key, sizeof c->public_key, public_key);
    copia(c->source_version, sizeof c->source_version, source_version);
    c->port = port;
    c->net_listo = 1;
    if (c->carplay) carplay_start(c);    /* si CarPlayAvailability ya llegó, respondemos ya */
}

int iap2cp_start_sent(const iap2cp *c) { return c->start_enviado; }
int iap2cp_identified(const iap2cp *c) { return c->identified; }
int iap2cp_authenticated(const iap2cp *c) { return c->authenticated; }
int iap2cp_carplay_available(const iap2cp *c) { return c->carplay; }
int iap2cp_failed(const iap2cp *c) { return c->failed; }
