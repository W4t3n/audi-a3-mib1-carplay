/* SPDX-License-Identifier: GPL-3.0-or-later -- ver pareja.h */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "pareja.h"
#include "mbedtls/base64.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/pk.h"
#include "mbedtls/rsa.h"
#include "mbedtls/sha512.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
typedef uint8_t u8;
typedef uint32_t u32;

#define PUERTO 62078
#define DESDE  "20200101000000"          /* el reloj de la MMI no es de fiar: fechas fijas */
#define HASTA  "20400101000000"
#define TPEM   2600

static par_cb cb;
static mux_t *M;
static mbedtls_ctr_drbg_context azar;
static mbedtls_pk_context k_raiz, k_yo;
static mbedtls_x509_crt x_yo;
static mbedtls_ssl_config conf;
static mbedtls_ssl_context tls;
static int g_seguro, g_nueva, g_confiado;
static char g_host[40], g_buid[40];
static char p_raiz[TPEM], p_yo[TPEM], c_raiz[TPEM], c_yo[TPEM], c_movil[TPEM], p_movil[TPEM];
static char pide[4 * TPEM * 3 / 2 + 2048], resp[48 * 1024];

static void nota(const char *f, const char *t, int n)
{
    char b[200];
    snprintf(b, sizeof b, f, t, n);
    cb.nota(b);
}
static int por_numero(const char *que, int r) { char b[96]; snprintf(b, sizeof b, "CONFIANZA: %s -> -0x%x\n", que, (unsigned)-r); cb.nota(b); return 0; }

/* ---- azar ---- */
static int fuente(void *yo, unsigned char *d, size_t n)
{
    static u32 vuelta;
    mbedtls_sha512_context h;
    u8 b[64], r[64];
    size_t k;
    int i, bueno = 0;
    FILE *f;
    (void)yo;
    mbedtls_sha512_init(&h); mbedtls_sha512_starts(&h, 0);
    f = fopen("/dev/urandom", "r");
    if (f) { if (fread(b, 1, 64, f) == 64) { mbedtls_sha512_update(&h, b, 64); bueno |= 1; } fclose(f); }
    f = cb.semilla ? fopen(cb.semilla, "r") : NULL;
    if (f) { if (fread(b, 1, 64, f) == 64) { mbedtls_sha512_update(&h, b, 64); bueno |= 2; } fclose(f); }
    for (i = 0; i < 64; i++) { struct timespec t; clock_gettime(0, &t); mbedtls_sha512_update(&h, (const u8 *)&t, sizeof t); cb.duerme(1); }
    vuelta++;
    mbedtls_sha512_update(&h, (const u8 *)&vuelta, sizeof vuelta);
    mbedtls_sha512_finish(&h, r);
    if (!vuelta || !bueno || n > 64) return -1;
    if (vuelta == 1) nota("CONFIANZA: azar de %s\n", bueno == 3 ? "la MMI y de casa" : bueno == 1 ? "la MMI" : "casa", 0);
    for (k = 0; k < n; k++) d[k] = r[k];
    return 0;
}
static int azar_hay;
static int azar_listo(void)
{
    int r;
    if (azar_hay) return 1;
    mbedtls_ctr_drbg_init(&azar);
    r = mbedtls_ctr_drbg_seed(&azar, fuente, NULL, (const u8 *)"mib1-carplay", 12);
    if (r) return por_numero("no hay azar", r);
    return azar_hay = 1;
}
int pareja_azar(unsigned char *d, unsigned n) { return azar_listo() && !mbedtls_ctr_drbg_random(&azar, d, n); }
static void uuid(char *d)
{
    static const char hx[] = "0123456789ABCDEF";
    u8 b[16];
    int i, k = 0;
    mbedtls_ctr_drbg_random(&azar, b, 16);
    b[6] = (u8)((b[6] & 15) | 0x40); b[8] = (u8)((b[8] & 0x3f) | 0x80);
    for (i = 0; i < 16; i++) { if (i == 4 || i == 6 || i == 8 || i == 10) d[k++] = '-'; d[k++] = hx[b[i] >> 4]; d[k++] = hx[b[i] & 15]; }
    d[k] = 0;
}

/* ---- claves y certificados (los mismos campos que libimobiledevice: sin nombre, serie 1, SHA-256) ---- */
static int clave(mbedtls_pk_context *k, char *pem)
{
    int r = mbedtls_pk_setup(k, mbedtls_pk_info_from_type(MBEDTLS_PK_RSA));
    if (!r) r = mbedtls_rsa_gen_key(mbedtls_pk_rsa(*k), mbedtls_ctr_drbg_random, &azar, 2048, 65537);
    if (!r) r = mbedtls_pk_write_key_pem(k, (u8 *)pem, TPEM);
    return r ? por_numero("crear clave", r) : 1;
}
static int certifica(mbedtls_pk_context *de, int raiz, int movil, char *pem)
{
    static u8 uno[1] = { 1 };
    mbedtls_x509write_cert c;
    int r;
    mbedtls_x509write_crt_init(&c);
    mbedtls_x509write_crt_set_version(&c, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_md_alg(&c, MBEDTLS_MD_SHA256);
    mbedtls_x509write_crt_set_subject_key(&c, de);
    mbedtls_x509write_crt_set_issuer_key(&c, &k_raiz);
    r = mbedtls_x509write_crt_set_serial_raw(&c, uno, 1);
    if (!r) r = mbedtls_x509write_crt_set_validity(&c, DESDE, HASTA);
    if (!r) r = mbedtls_x509write_crt_set_basic_constraints(&c, raiz, -1);
    if (!r && !raiz) r = mbedtls_x509write_crt_set_key_usage(&c, MBEDTLS_X509_KU_DIGITAL_SIGNATURE | MBEDTLS_X509_KU_KEY_ENCIPHERMENT);
    if (!r && movil) r = mbedtls_x509write_crt_set_subject_key_identifier(&c);
    if (!r) r = mbedtls_x509write_crt_pem(&c, (u8 *)pem, TPEM, mbedtls_ctr_drbg_random, &azar);
    mbedtls_x509write_crt_free(&c);
    return r ? por_numero("crear certificado", r) : 1;
}

/* ---- fichero ---- */
static const struct { const char *n; char *d; unsigned t; } CAMPO[] = {
    { "HostID", g_host, sizeof g_host }, { "SystemBUID", g_buid, sizeof g_buid }, { "ClaveRaiz", p_raiz, TPEM }, { "ClaveHost", p_yo, TPEM },
    { "CertRaiz", c_raiz, TPEM }, { "CertHost", c_yo, TPEM }, { "Movil", p_movil, TPEM } };
#define NCAMPO (sizeof CAMPO / sizeof *CAMPO)
static void guarda_pareja(void)
{
    unsigned i;
    FILE *f = fopen(cb.fichero, "w");
    if (!f) { cb.nota("CONFIANZA: no puedo guardar la pareja\n"); return; }
    for (i = 0; i < NCAMPO; i++) fprintf(f, "[%s]\n%s\n", CAMPO[i].n, CAMPO[i].d);
    fprintf(f, "[Fin]\n");
    fclose(f);
}
static int carga_pareja(void)
{
    char m[32], *a, *b;
    unsigned i, n;
    FILE *f = fopen(cb.fichero, "r");
    if (!f) return 0;
    n = (unsigned)fread(resp, 1, sizeof resp - 1, f);
    fclose(f);
    resp[n] = 0;
    if (!strstr(resp, "[Fin]")) return 0;
    for (i = 0; i < NCAMPO; i++) {
        snprintf(m, sizeof m, "[%s]\n", CAMPO[i].n);
        a = strstr(resp, m);
        if (!a) return 0;
        a += strlen(m);
        b = strstr(a, "\n[");
        if (!b || (unsigned)(b - a) >= CAMPO[i].t) return 0;
        memcpy(CAMPO[i].d, a, (unsigned)(b - a));
        CAMPO[i].d[b - a] = 0;
    }
    return 1;
}
static int lee_claves(void)
{
    int r = mbedtls_pk_parse_key(&k_raiz, (const u8 *)p_raiz, strlen(p_raiz) + 1, NULL, 0, mbedtls_ctr_drbg_random, &azar);
    if (!r) r = mbedtls_pk_parse_key(&k_yo, (const u8 *)p_yo, strlen(p_yo) + 1, NULL, 0, mbedtls_ctr_drbg_random, &azar);
    return r ? por_numero("claves guardadas", r) : 1;
}

int pareja_claves(const par_cb *c)
{
    u32 t0;
    int r;
    memcpy(&cb, c, sizeof cb);
    if (!azar_listo()) return 0;
    mbedtls_pk_init(&k_raiz); mbedtls_pk_init(&k_yo); mbedtls_x509_crt_init(&x_yo);
    if (carga_pareja() && lee_claves()) {
        g_confiado = p_movil[0] != 0;
        cb.nota(g_confiado ? "CONFIANZA: hay una pareja guardada\n" : "CONFIANZA: claves guardadas, sin emparejar\n");
    } else {
        mbedtls_pk_free(&k_raiz); mbedtls_pk_free(&k_yo); mbedtls_pk_init(&k_raiz); mbedtls_pk_init(&k_yo);
        t0 = cb.ahora();
        g_confiado = 0; p_movil[0] = 0;
        uuid(g_host); uuid(g_buid);
        if (!clave(&k_raiz, p_raiz) || !clave(&k_yo, p_yo) || !certifica(&k_raiz, 1, 0, c_raiz) || !certifica(&k_yo, 0, 0, c_yo)) return 0;
        nota("CONFIANZA: claves nuevas%s, %d ms\n", "", (int)(cb.ahora() - t0));
        guarda_pareja();
    }
    r = mbedtls_x509_crt_parse(&x_yo, (const u8 *)c_yo, strlen(c_yo) + 1);
    mbedtls_ssl_config_init(&conf);
    if (!r) r = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (!r) r = mbedtls_ssl_conf_own_cert(&conf, &x_yo, &k_yo);
    if (r) return por_numero("preparar TLS", r);
    mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_NONE);       /* el movil presenta el certificado que le hemos hecho; es un cable */
    mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &azar);
    return 1;
}
int pareja_nueva(void) { return g_nueva; }

/* ---- conversacion: longitud (4 bytes) y plist en XML, en claro o dentro de TLS ---- */
static int tls_manda(void *yo, const unsigned char *d, size_t n) { (void)yo; return mux_manda(M, d, (unsigned)n) ? -1 : (int)n; }
static int g_espera_tls = 50;
void pareja_espera(int ms) { g_espera_tls = ms; }
static int tls_recibe(void *yo, unsigned char *d, size_t n)
{
    int r = mux_recibe(M, d, (unsigned)n, g_espera_tls);
    (void)yo;
    return r > 0 ? r : r ? MBEDTLS_ERR_SSL_CONN_EOF : MBEDTLS_ERR_SSL_WANT_READ;
}
static int manda(const u8 *d, unsigned n)
{
    int r;
    if (!g_seguro) return mux_manda(M, d, n);
    while (n) {
        r = mbedtls_ssl_write(&tls, d, n);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) { if (!cb.sigue()) return -1; continue; }
        if (r <= 0) return -1;
        d += r; n -= (unsigned)r;
    }
    return 0;
}
static int recibe(u8 *d, unsigned n, int ms)        /* exactamente n */
{
    u32 t0 = cb.ahora();
    int r;
    while (n) {
        r = g_seguro ? mbedtls_ssl_read(&tls, d, n) : mux_recibe(M, d, n, 50);
        if (g_seguro && (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE)) r = 0;
        else if (r < 0 || (g_seguro && !r)) return -1;
        if (!r && (!cb.sigue() || cb.ahora() - t0 > (u32)ms)) return -1;
        d += r; n -= (unsigned)r;
    }
    return 0;
}
/* cuerpo: lo que va dentro del <dict>, sin Label ni Request. La respuesta queda en resp. */
static int pregunta(const char *que, const char *cuerpo, int ms)
{
    static char b[sizeof pide + 512];
    u8 l[4];
    u32 n;
    resp[0] = 0;
    n = (u32)snprintf(b + 4, sizeof b - 4, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
        "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n<plist version=\"1.0\"><dict><key>Label</key><string>mib1-carplay</string>"
        "<key>Request</key><string>%s</string>%s</dict></plist>\n", que, cuerpo);
    if (n >= sizeof b - 4) return 0;
    b[0] = (char)(n >> 24); b[1] = (char)(n >> 16); b[2] = (char)(n >> 8); b[3] = (char)n;
    if (manda((u8 *)b, n + 4) || recibe(l, 4, ms)) return 0;
    n = ((u32)l[0] << 24) | ((u32)l[1] << 16) | ((u32)l[2] << 8) | l[3];
    if (n >= sizeof resp) { nota("CONFIANZA: respuesta demasiado larga%s (%d)\n", "", (int)n); return 0; }
    if (recibe((u8 *)resp, n, ms)) { resp[0] = 0; return 0; }
    resp[n] = 0;
    return 1;
}
/* el valor de una clave de la respuesta, tal cual (sin interpretar <data>) */
static int valor(const char *cl, char *d, unsigned t)
{
    char m[64], *a, *b;
    d[0] = 0;
    snprintf(m, sizeof m, "<key>%s</key>", cl);
    a = strstr(resp, m);
    if (!a) return 0;
    a = strchr(a + strlen(m), '<');
    if (!a) return 0;
    b = strchr(a, '>');
    if (!b) return 0;
    if (b[-1] == '/') { if (!strncmp(a, "<true", 5)) { snprintf(d, t, "si"); return 1; } if (!strncmp(a, "<false", 6)) { snprintf(d, t, "no"); return 1; } return 1; }
    a = b + 1;
    b = strchr(a, '<');
    if (!b || (unsigned)(b - a) >= t) return 0;
    memcpy(d, a, (unsigned)(b - a));
    d[b - a] = 0;
    return 1;
}
static int dato(const char *cl, char *d, unsigned t) { char c[96]; snprintf(c, sizeof c, "<key>Key</key><string>%s</string>", cl); d[0] = 0; return pregunta("GetValue", c, 5000) && valor("Value", d, t); }

static int abre(void)
{
    int r;
    if (g_seguro) { mbedtls_ssl_free(&tls); g_seguro = 0; }
    r = mux_llama(M, PUERTO, 5000);
    if (r <= 0) { cb.nota(r ? "CONFIANZA: el iPhone se ha ido\n" : "CONFIANZA: el iPhone no abre la conexion\n"); return r; }
    return 1;
}

static void quien_es(const char *cuando)
{
    char v[24], c[8], a[8], h[8], b[200];
    dato("ProductVersion", v, sizeof v); dato("PasswordProtected", c, sizeof c); dato("TrustedHostAttached", a, sizeof a); dato("HostAttached", h, sizeof h);
    snprintf(b, sizeof b, "CONFIANZA: %s: iOS %s, bloqueado %s, ordenador de confianza %s, ordenador %s\n", cuando, v[0] ? v : "?", c[0] ? c : "?", a[0] ? a : "?", h[0] ? h : "?");
    cb.nota(b);
}

/* clave publica del movil -> p_nueva (PEM). 1 = bien */
static char p_nueva[TPEM];
static int clave_del_movil(void)
{
    static char b64[TPEM * 2];
    size_t n = 0;
    unsigned i, k = 0;
    if (!dato("DevicePublicKey", b64, sizeof b64)) return 0;
    for (i = 0; b64[i]; i++) if ((u8)b64[i] > ' ') b64[k++] = b64[i];
    b64[k] = 0;
    if (mbedtls_base64_decode((u8 *)p_nueva, TPEM - 1, &n, (const u8 *)b64, k)) return 0;
    p_nueva[n] = 0;
    while (n && (u8)p_nueva[n - 1] <= ' ') p_nueva[--n] = 0;
    return n > 100;
}

static unsigned mete(char *d, unsigned t, const char *cl, const char *pem)
{
    size_t n = 0;
    unsigned k = (unsigned)snprintf(d, t, "<key>%s</key><data>", cl);
    if (mbedtls_base64_encode((u8 *)d + k, t - k, &n, (const u8 *)pem, strlen(pem))) return 0;
    k += (unsigned)n;
    return k + (unsigned)snprintf(d + k, t - k, "</data>");
}

/* pide "Confiar" y espera al usuario */
static int empareja(int espera_ms)
{
    mbedtls_pk_context k;
    char e[64], mac[40], dicho[64] = "";
    u32 t0 = cb.ahora(), n, x;
    int r;
    dato("WiFiAddress", mac, sizeof mac);
    mbedtls_pk_init(&k);
    r = mbedtls_pk_parse_public_key(&k, (const u8 *)p_nueva, strlen(p_nueva) + 1);
    if (r) { por_numero("clave del iPhone", r); return PAR_MAL; }
    r = certifica(&k, 0, 1, c_movil);
    mbedtls_pk_free(&k);
    if (!r) return PAR_MAL;
    n = (u32)snprintf(pide, sizeof pide, "<key>HostName</key><string>Audi MMI</string><key>PairRecord</key><dict>");
    x = mete(pide + n, sizeof pide - n, "DeviceCertificate", c_movil); n += x; if (!x) return PAR_MAL;
    x = mete(pide + n, sizeof pide - n, "HostCertificate", c_yo); n += x; if (!x) return PAR_MAL;
    x = mete(pide + n, sizeof pide - n, "RootCertificate", c_raiz); n += x; if (!x) return PAR_MAL;
    n += (u32)snprintf(pide + n, sizeof pide - n, "<key>HostID</key><string>%s</string><key>SystemBUID</key><string>%s</string>", g_host, g_buid);
    if (mac[0]) n += (u32)snprintf(pide + n, sizeof pide - n, "<key>WiFiMACAddress</key><string>%s</string>", mac);
    n += (u32)snprintf(pide + n, sizeof pide - n, "</dict><key>PairingOptions</key><dict><key>ExtendedPairingErrors</key><true/></dict>"
        "<key>ProtocolVersion</key><string>2</string>");
    if (n >= sizeof pide - 1) return PAR_MAL;
    while (cb.sigue()) {
        if (!pregunta("Pair", pide, 65000)) {
            if (M->roto) return PAR_SE_FUE;
            cb.nota("CONFIANZA: la conexion se ha cortado; otra vez\n");
            if (abre() <= 0) return M->roto ? PAR_SE_FUE : PAR_OTRA;
        } else if (!valor("Error", e, sizeof e)) {
            memcpy(p_movil, p_nueva, sizeof p_movil);
            g_confiado = g_nueva = 1;
            guarda_pareja();
            memset(resp, 0, sizeof resp);                            /* traia la llave de reserva (EscrowBag): no se guarda */
            cb.nota("CONFIANZA: EL iPHONE CONFIA EN EL COCHE\n");
            cb.aviso("HECHO: el iPhone ya confia en el coche.");
            return PAR_OK;
        } else {
            if (strcmp(e, dicho)) {
                nota("CONFIANZA: el iPhone dice %s\n", e, 0);
                snprintf(dicho, sizeof dicho, "%s", e);
                if (!strcmp(e, "PairingDialogResponsePending")) cb.aviso("MIRA EL iPHONE: pulsa CONFIAR y pon tu codigo.");
                else if (!strcmp(e, "PasswordProtected")) cb.aviso("DESBLOQUEA el iPhone.");
            }
            if (!strcmp(e, "UserDeniedPairing")) return PAR_NEGADO;
            if (strcmp(e, "PairingDialogResponsePending") && strcmp(e, "PasswordProtected")) return PAR_MAL;
        }
        if (cb.ahora() - t0 > (u32)espera_ms) { cb.nota("CONFIANZA: nadie ha contestado en el iPhone\n"); return PAR_OTRA; }
        for (r = 0; r < 20 && cb.sigue(); r++) { cb.duerme(50); if (mux_atiende(M) < 0) return PAR_SE_FUE; }
    }
    return PAR_OTRA;
}

/* sesion segura con la pareja guardada: es lo que le dice al movil que el ordenador es de confianza */
static int g_bloqueado;
static int sesion(void)
{
    char c[200], e[64], s[8];
    u32 t0;
    int r, antes = g_bloqueado;
    g_bloqueado = 0;
    snprintf(c, sizeof c, "<key>HostID</key><string>%s</string><key>SystemBUID</key><string>%s</string>", g_host, g_buid);
    if (!pregunta("StartSession", c, 15000)) return M->roto ? PAR_SE_FUE : PAR_OTRA;
    if (valor("Error", e, sizeof e)) {
        g_bloqueado = !strcmp(e, "PasswordProtected");
        if (!g_bloqueado || !antes) nota("CONFIANZA: sesion: el iPhone dice %s\n", e, 0);
        if (!strcmp(e, "InvalidHostID")) { g_confiado = 0; p_movil[0] = 0; guarda_pareja(); }       /* lo ha olvidado: emparejar otra vez */
        else if (g_bloqueado && !antes) cb.aviso("DESBLOQUEA el iPhone.");
        return PAR_OTRA;
    }
    valor("EnableSessionSSL", s, sizeof s);
    if (strcmp(s, "si")) { cb.nota("CONFIANZA: sesion abierta, sin cifrar\n"); return PAR_OK; }
    mbedtls_ssl_init(&tls);
    r = mbedtls_ssl_setup(&tls, &conf);
    if (!r) r = mbedtls_ssl_set_hostname(&tls, NULL);
    if (r) { por_numero("TLS", r); return PAR_MAL; }
    mbedtls_ssl_set_bio(&tls, NULL, tls_manda, tls_recibe, NULL);
    t0 = cb.ahora();
    do r = mbedtls_ssl_handshake(&tls);
    while ((r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) && cb.sigue() && cb.ahora() - t0 < 20000);
    if (r) { por_numero("saludo TLS", r); mbedtls_ssl_free(&tls); return M->roto ? PAR_SE_FUE : PAR_OTRA; }
    g_seguro = 1;
    nota("CONFIANZA: sesion segura abierta (%s), %d ms\n", mbedtls_ssl_get_ciphersuite(&tls), (int)(cb.ahora() - t0));
    return PAR_OK;
}

int pareja_confia(mux_t *m, int espera_ms)
{
    u32 t0 = cb.ahora();
    int r, k = 0, bloqueado;
    M = m;
    if (g_seguro) { mbedtls_ssl_free(&tls); g_seguro = 0; }
    for (; k < 6 && cb.sigue(); k += !bloqueado) {      /* si esta bloqueado se espera a que lo desbloqueen */
        bloqueado = 0;
        r = abre();
        if (r < 0) return PAR_SE_FUE;
        if (!r) continue;
        if (!k) quien_es("antes");
        if (!clave_del_movil()) { if (M->roto) return PAR_SE_FUE; cb.nota("CONFIANZA: el iPhone no da su clave\n"); continue; }
        if (g_confiado && strcmp(p_nueva, p_movil)) { cb.nota("CONFIANZA: la pareja guardada es de otro iPhone\n"); g_confiado = 0; }
        if (!g_confiado) {
            r = empareja(espera_ms);
            if (r != PAR_OK) return r;
        }
        r = sesion();
        bloqueado = g_bloqueado;
        if (r == PAR_OK) { quien_es("ahora"); return M->roto ? PAR_SE_FUE : PAR_OK; }
        if (r != PAR_OTRA) return r;
        if (cb.ahora() - t0 > (u32)espera_ms) break;
        for (r = 0; r < 20 && cb.sigue(); r++) { cb.duerme(50); if (mux_atiende(M) < 0) return PAR_SE_FUE; }
    }
    return PAR_OTRA;
}

void pareja_servicio(const char *n)
{
    char c[128], e[64];
    if (!M || M->roto || !g_seguro) return;
    snprintf(c, sizeof c, "<key>Service</key><string>%s</string>", n);
    if (!pregunta("StartService", c, 3000)) { nota("CONFIANZA: servicio %s: sin respuesta\n", n, 0); return; }
    if (valor("Error", e, sizeof e)) { nota("CONFIANZA: servicio %s: ", n, 0); nota("%s\n", e, 0); }
    else nota("CONFIANZA: servicio %s: existe\n", n, 0);
}

/* ---- servicio carkit: StartService + un stream (TLS) aparte para iAP2 ----
 * Reutiliza la sesion segura de pareja_confia. El multiplexor lleva una conexion
 * cada vez, asi que cierra la de lockdown y abre la del puerto del servicio. */
static mbedtls_ssl_context tls2;
static int g_seguro2;

int pareja_carkit(void)
{
    char port[16], ssl[8], b[200];
    u32 t0;
    int r, p = 0;
    const char *q;
    if (!M || M->roto || !g_seguro) return 0;
    if (!pregunta("StartService", "<key>Service</key><string>com.apple.carkit.service</string>", 6000)) {
        cb.nota("CARKIT: StartService sin respuesta\n"); return 0; }
    if (valor("Error", port, sizeof port)) { nota("CARKIT: %s\n", port, 0); return 0; }
    if (!valor("Port", port, sizeof port)) { cb.nota("CARKIT: la respuesta no trae puerto\n"); return 0; }
    valor("EnableServiceSSL", ssl, sizeof ssl);
    for (q = port; *q >= '0' && *q <= '9'; q++) p = p * 10 + (*q - '0');
    snprintf(b, sizeof b, "CARKIT: puerto %s, SSL %s\n", port, ssl[0] ? ssl : "?");
    cb.nota(b);
    if (p <= 0 || p > 65535) return 0;

    if (g_seguro) { mbedtls_ssl_free(&tls); g_seguro = 0; }   /* soltar lockdown */
    mux_cuelga(M);
    r = mux_llama(M, (uint16_t)p, 5000);
    if (r <= 0) { cb.nota(r ? "CARKIT: el iPhone se ha ido\n" : "CARKIT: no abre el puerto del servicio\n"); return 0; }
    if (strcmp(ssl, "si")) { cb.nota("CARKIT: stream abierto sin cifrar\n"); g_seguro2 = 0; return 1; }

    mbedtls_ssl_init(&tls2);
    r = mbedtls_ssl_setup(&tls2, &conf);
    if (!r) r = mbedtls_ssl_set_hostname(&tls2, NULL);
    if (r) { por_numero("CARKIT TLS", r); mbedtls_ssl_free(&tls2); return 0; }
    mbedtls_ssl_set_bio(&tls2, NULL, tls_manda, tls_recibe, NULL);
    t0 = cb.ahora();
    do r = mbedtls_ssl_handshake(&tls2);
    while ((r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) && cb.sigue() && cb.ahora() - t0 < 20000);
    if (r) { por_numero("CARKIT saludo TLS", r); mbedtls_ssl_free(&tls2); return 0; }
    g_seguro2 = 1;
    snprintf(b, sizeof b, "CARKIT: stream seguro (%s), %d ms\n", mbedtls_ssl_get_ciphersuite(&tls2), (int)(cb.ahora() - t0));
    cb.nota(b);
    return 1;
}

int carkit_manda(const unsigned char *d, unsigned n)
{
    int r;
    if (!g_seguro2) return mux_manda(M, d, n);
    while (n) {
        r = mbedtls_ssl_write(&tls2, d, n);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) { if (!cb.sigue()) return -1; continue; }
        if (r <= 0) return -1;
        d += r; n -= (unsigned)r;
    }
    return 0;
}

/* lee lo que haya (hasta n): >0 bytes, 0 nada todavia, -1 cerrada/se fue */
int carkit_recibe(unsigned char *d, unsigned n, int ms)
{
    u32 t0 = cb.ahora();
    int r;
    if (!g_seguro2) return mux_recibe(M, d, n, ms);
    for (;;) {
        r = mbedtls_ssl_read(&tls2, d, n);
        if (r > 0) return r;
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) {
            if (!cb.sigue() || cb.ahora() - t0 > (u32)ms) return 0;
            continue;
        }
        return -1;
    }
}
