/* SPDX-License-Identifier: GPL-3.0-only
 * mib1-carplay - receptor AirPlay de CarPlay por cable (N7).
 *
 * El protocolo, sus claves y sus valores salen de nbt-android-auto (cp_airplay.c y cp_screen.c, GPL-3.0-only,
 * Copyright (C) 2026 Valentin Radu), que a su vez sigue a xcertplay (GPL-3.0). Partes copiadas de alli: TLV8,
 * descriptores HID y ayudas de /info. Reescrito para mib1-carplay el 29-12-2026: sin hilos (todo son avisos de
 * red.h), la firma MFi la hace src/mfi (P-256) y el video sale por una funcion.
 *
 * Orden de una conexion: GET /info -> pair-setup (SRP, 3939) -> pair-verify (X25519; desde aqui va cifrada) ->
 * auth-setup (firma MFi) -> SETUP (reloj y avisos) -> SETUP de la pantalla (110) y el sonido (100-102) -> RECORD.
 * El sonido se acepta y se tira: todavia no se toca. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef MIB1_MMI
#include "mini_libc.h"
#endif
#include "monocypher.h"
#include "monocypher-ed25519.h"
#include "ap_cripto.h"
#include "cp_annexb.h"
#include "cp_bplist.h"
#include "red.h"
#include "airplay.h"

#define UUID_PANTALLA "e5f7a68d-7b0f-4305-984b-974f677a150b"
#define VERSION_ORIGEN "950.7.1"
#define FEATURES 0x615653aee2ULL
#define PLIST "application/x-apple-binary-plist"
typedef unsigned char u8;
typedef unsigned long long u64;

static ap_cfg C;
static void say(const char *f, ...)
{
    char b[1300];
    unsigned n;
    __builtin_va_list a;
    __builtin_va_start(a, f);
    vsnprintf(b, sizeof b - 1, f, a);
    __builtin_va_end(a);
    n = (unsigned)strlen(b); b[n] = '\n'; b[n + 1] = 0;
    C.log(b);
}
static void put16le(u8 *p, unsigned v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static unsigned get16le(const u8 *p) { return p[0] | (unsigned)p[1] << 8; }
static unsigned get32le(const u8 *p) { return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24; }
static void put32(u8 *p, unsigned v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static unsigned get32(const u8 *p) { return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]; }

static int g_fase; static unsigned g_imagenes;
static void fase(int f) { if (f > g_fase) { g_fase = f; say("AIRPLAY: >>> %s", ap_fase_texto(f)); } }
int ap_fase(void) { return g_fase; }
unsigned ap_imagenes(void) { return g_imagenes; }
const char *ap_fase_texto(int f)
{
    static const char *const t[] = { "nada", "el iPhone conecta", "ha pedido /info", "EMPAREJADO (pair-setup)", "VERIFICADO: conexion cifrada",
        "FIRMA MFi de AirPlay enviada", "sesion montada (SETUP)", "canal de PANTALLA abierto", "LLEGA VIDEO DE CARPLAY" };
    return f >= 0 && f <= AP_VIDEO ? t[f] : "?";
}

/* ---- identidad y moviles emparejados ---- */
static u8 g_semilla[32], g_secreta[64], g_publica[32];
static char g_id[40], g_pub_hex[65];
#define MAXPAR 8
static struct { char id[64]; u8 clave[32]; } g_par[MAXPAR];
static unsigned g_npar;

static void a_hex(char *o, const u8 *b, unsigned n) { static const char h[] = "0123456789abcdef"; while (n--) { *o++ = h[*b >> 4]; *o++ = h[*b++ & 15]; } *o = 0; }
static int de_hex(u8 *o, const char *s, unsigned n)
{
    unsigned i, v = 0;
    for (i = 0; i < 2 * n; i++) {
        char c = s[i];
        v = v << 4 | (unsigned)(c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 16);
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return -1;
        if (i & 1) { o[i / 2] = (u8)v; v = 0; }
    }
    return 0;
}
static void guarda_estado(void)
{
    char h[65];
    unsigned i;
    FILE *f = C.fichero ? fopen(C.fichero, "w") : NULL;
    if (!f) { say("AIRPLAY: no puedo guardar la identidad (habra que emparejar cada vez)"); return; }
    a_hex(h, g_semilla, 32);
    fprintf(f, "%s %s\n", h, g_id);
    for (i = 0; i < g_npar; i++) { a_hex(h, g_par[i].clave, 32); fprintf(f, "%s %s\n", h, g_par[i].id); }
    fclose(f);
}
int ap_identidad(const ap_cfg *c)
{
    char l[160];
    u8 s[32];
    int hay = 0;
    FILE *f;
    C = *c;
    ap_azar = C.azar;
    g_npar = 0;
    f = C.fichero ? fopen(C.fichero, "r") : NULL;
    while (f && fgets(l, sizeof l, f)) {             /* "<64 hex> <id>": la primera es la nuestra */
        unsigned n = (unsigned)strlen(l);
        while (n && (l[n - 1] == '\n' || l[n - 1] == '\r')) l[--n] = 0;
        if (n < 66 || l[64] != ' ' || n - 65 >= 64) continue;
        if (!hay) { if (n - 65 < sizeof g_id && !de_hex(g_semilla, l, 32)) { strcpy(g_id, l + 65); hay = 1; } }
        else if (g_npar < MAXPAR && !de_hex(g_par[g_npar].clave, l, 32)) strcpy(g_par[g_npar++].id, l + 65);
    }
    if (f) fclose(f);
    if (!hay) {
        u8 r[16];
        C.azar(g_semilla, 32); C.azar(r, 16);
        r[6] = (u8)((r[6] & 15) | 0x40); r[8] = (u8)((r[8] & 0x3f) | 0x80);
        snprintf(g_id, sizeof g_id, "%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X",
            r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8], r[9], r[10], r[11], r[12], r[13], r[14], r[15]);
        guarda_estado();
    }
    memcpy(s, g_semilla, 32);                        /* Monocypher borra la que se le da */
    crypto_ed25519_key_pair(g_secreta, g_publica, s);
    a_hex(g_pub_hex, g_publica, 32);
    say("AIRPLAY: identidad %s, moviles conocidos %u", hay ? "guardada" : "nueva", g_npar);
    return 0;
}
const char *ap_publica_hex(void) { return g_pub_hex; }
static const u8 *clave_de(const char *id) { unsigned i; for (i = 0; i < g_npar; i++) if (!strcmp(g_par[i].id, id)) return g_par[i].clave; return NULL; }
static void empareja(const char *id, const u8 clave[32])
{
    unsigned i;
    for (i = 0; i < g_npar && strcmp(g_par[i].id, id); i++) { }
    if (i == MAXPAR) { memmove(g_par, g_par + 1, sizeof g_par[0] * (MAXPAR - 1)); i = MAXPAR - 1; }
    else if (i == g_npar) g_npar++;
    snprintf(g_par[i].id, sizeof g_par[i].id, "%s", id);
    memcpy(g_par[i].clave, clave, 32);
    guarda_estado();
}

/* ---- TLV8 ---- */

/* the value of a type (fragments of 255 bytes joined); its length, -1 = not there */
static int tlv_get(const unsigned char* b, unsigned n, unsigned type, unsigned char* out, unsigned size)
{
    unsigned at = 0, len = 0;
    int found = 0, last = -1;
    while (at + 2 <= n) {
        const unsigned t = b[at], l = b[at + 1];
        if (at + 2 + l > n)
            break;
        if (t == type) {
            if (!(found && last == (int)type))
                len = 0;   /* a new item of this type: the last one wins, as xcertplay */
            if (len + l > size)
                return -1;
            memcpy(out + len, b + at + 2, l);
            len += l;
            found = 1;
        }
        last = (int)t;
        at += 2 + l;
    }
    return found ? (int)len : -1;
}

static void tlv_put(unsigned char* b, unsigned* at, unsigned type, const unsigned char* v, unsigned n)
{
    unsigned off = 0;
    do {
        const unsigned k = n - off > 255 ? 255 : n - off;
        b[(*at)++] = (unsigned char)type;
        b[(*at)++] = (unsigned char)k;
        memcpy(b + *at, v + off, k);
        *at += k;
        off += k;
    } while (off < n);
}

static void tlv_byte(unsigned char* b, unsigned* at, unsigned type, unsigned v)
{
    const unsigned char x = (unsigned char)v;
    tlv_put(b, at, type, &x, 1);
}

enum { T_METHOD = 0, T_ID = 1, T_SALT = 2, T_KEY = 3, T_PROOF = 4, T_DATA = 5, T_STATE = 6, T_ERROR = 7, T_SIG = 10 };


/* ---- conexiones ---- */
typedef struct { u8 lee[32], escribe[32]; u64 nl, ne; } cifra_t;
typedef struct { u8 *b; unsigned n, cap; } bolsa_t;
static int mete(bolsa_t *q, const u8 *d, unsigned n, unsigned tope)
{
    if (q->n + n > tope) return -1;
    if (q->n + n > q->cap) { unsigned c = q->n + n + 8192; u8 *p = (u8 *)realloc(q->b, c); if (!p) return -1; q->b = p; q->cap = c; }
    memcpy(q->b + q->n, d, n); q->n += n;
    return 0;
}
static void quita(bolsa_t *q, unsigned n) { if (!n) return; memmove(q->b, q->b + n, q->n - n); q->n -= n; }
static void vacia(bolsa_t *q) { free(q->b); memset(q, 0, sizeof *q); }

typedef struct sesion {
    red_tcp *c;
    bolsa_t crudo, claro;
    int cifrada, cifra_ya, muere, srp_listo, hay_K, hay_shared;
    struct srp srp;
    u8 K[64], efi_sec[32], efi_pub[32], efi_suya[32], shared[32], clave_verif[32];
    cifra_t cif;
    red_dir quien;
    struct sesion *sig;
} sesion;
static sesion *g_ses, *g_cur;                        /* g_cur: la ultima que ha pasado pair-verify */
static red_oye *g_oye;
/* lo de la sesion en curso */
static red_oye *g_ev_oye; static unsigned short g_ev_puerto; static red_tcp *g_ev; static cifra_t g_ev_cif; static bolsa_t g_ev_crudo, g_ev_claro; static unsigned g_ev_cseq;
static red_udp *g_ntp; static unsigned short g_ntp_puerto; static red_dir g_ntp_a; static int g_ntp_pide; static long long g_ntp_t;
static red_udp *g_viva; static unsigned short g_viva_puerto;
static red_oye *g_pan_oye; static red_tcp *g_pan; static bolsa_t g_pan_b; static u8 g_pan_clave[32]; static u64 g_pan_cont;
static long long g_t_img, g_t_pide;
static struct { int si, ritmo, empezado; u64 con; red_udp *d, *k; unsigned primera; long long t0; unsigned paquetes; } g_son[3];

static int sella_y_manda(red_tcp *c, cifra_t *k, const u8 *d, unsigned n)
{
    u8 nonce[12], *o;
    unsigned hecho = 0, at = 0;
    int r;
    if (!c || !(o = (u8 *)malloc(n + (n / 0x4000 + 1) * 18))) return -1;
    do {
        unsigned t = n - hecho > 0x4000 ? 0x4000 : n - hecho;
        put16le(o + at, t);
        nonce_counter(nonce, k->ne++);
        aead_seal(k->escribe, nonce, o + at, 2, d + hecho, t, o + at + 2);
        at += t + 18; hecho += t;
    } while (hecho < n);
    r = red_manda(c, o, at);
    free(o);
    return r;
}
/* tramas {largo u16 LE, cifrado, etiqueta de 16}: abre las que esten enteras */
static int abre_tramas(cifra_t *k, bolsa_t *crudo, bolsa_t *claro)
{
    unsigned at = 0;
    while (crudo->n - at >= 2) {
        unsigned t = get16le(crudo->b + at);
        u8 nonce[12], *p;
        int r;
        if (crudo->n - at < t + 18) break;
        if (!(p = (u8 *)malloc(t + 1))) return -1;
        nonce_counter(nonce, k->nl++);
        r = aead_open(k->lee, nonce, crudo->b + at, 2, crudo->b + at + 2, t + 16, p);
        if (!r) r = mete(claro, p, t, 1u << 20);
        free(p);
        if (r) return -1;
        at += t + 18;
    }
    quita(crudo, at);
    return 0;
}

/* ---- mensajes RTSP ---- */
typedef struct { char metodo[16], ruta[128], proto[16]; unsigned cseq; int con_cseq; const u8 *cuerpo; unsigned n; } peticion;
struct response { int status; const char *type; u8 *body; unsigned body_n; };

static int igual_sin_caja(const char *a, const char *b, unsigned n) { while (n--) { char x = *a++, y = *b++; if (x >= 'A' && x <= 'Z') x = (char)(x + 32); if (x != y) return 0; } return 1; }
static unsigned numero(const char *p, const char *fin) { unsigned v = 0; while (p < fin && *p == ' ') p++; while (p < fin && *p >= '0' && *p <= '9' && v < 100000000u) v = v * 10 + (unsigned)(*p++ - '0'); return v; }
static const char *palabra(const char *p, const char *fin, char *o, unsigned cap) { unsigned n = 0; while (p < fin && *p != ' ') { if (n + 1 < cap) o[n++] = *p; p++; } o[n] = 0; while (p < fin && *p == ' ') p++; return p; }

/* una peticion entera al principio de b: lo que ocupa; 0 = falta; -1 = no se entiende */
static int lee_peticion(const u8 *b, unsigned n, peticion *r)
{
    const char *p = (const char *)b, *fin = NULL, *e;
    unsigned i, largo = 0, cab;
    for (i = 0; i + 3 < n; i++) if (b[i] == '\r' && b[i + 1] == '\n' && b[i + 2] == '\r' && b[i + 3] == '\n') { fin = p + i; break; }
    if (!fin) return n > 16384 ? -1 : 0;
    cab = i + 4;
    memset(r, 0, sizeof *r);
    for (i = 0; p < fin; p = e + 2, i++) {
        for (e = p; e < fin && *e != '\r'; e++) { }
        if (!i) { const char *q = palabra(p, e, r->metodo, sizeof r->metodo); q = palabra(q, e, r->ruta, sizeof r->ruta); palabra(q, e, r->proto, sizeof r->proto); if (!r->ruta[0]) return -1; if (!r->proto[0]) strcpy(r->proto, "RTSP/1.0"); }
        else if (e - p > 15 && igual_sin_caja(p, "content-length:", 15)) largo = numero(p + 15, e);
        else if (e - p > 5 && igual_sin_caja(p, "cseq:", 5)) { r->cseq = numero(p + 5, e); r->con_cseq = 1; }
    }
    if (largo > 900000) return -1;
    if (n < cab + largo) return 0;
    r->cuerpo = b + cab; r->n = largo;
    return (int)(cab + largo);
}
static u8 *haz_respuesta(const peticion *q, const struct response *a, unsigned *n)
{
    char h[400];
    u8 *o;
    unsigned k = (unsigned)snprintf(h, sizeof h, "%s %d %s\r\n", q->proto, a->status, a->status == 200 ? "OK" : a->status == 400 ? "Bad Request" : a->status == 403 ? "Forbidden" : "Internal Server Error");
    if (a->type) k += (unsigned)snprintf(h + k, sizeof h - k, "Content-Type: %s\r\n", a->type);
    if (q->con_cseq) k += (unsigned)snprintf(h + k, sizeof h - k, "CSeq: %u\r\n", q->cseq);
    k += (unsigned)snprintf(h + k, sizeof h - k, "Content-Length: %u\r\n\r\n", a->body_n);
    if (!(o = (u8 *)malloc(k + a->body_n))) return NULL;
    memcpy(o, h, k);
    if (a->body_n) memcpy(o + k, a->body, a->body_n);
    *n = k + a->body_n;
    return o;
}
static void con_plist(struct response *a, struct bp *v) { a->body = bp_encode(v, &a->body_n); a->type = PLIST; if (!a->body) a->status = 500; bp_free(v); }
static void apunta_plist(const char *que, const struct bp *v) { char b[1100]; bp_print(v, b, sizeof b); say("AIRPLAY: %s %s", que, b); }

/* ---- /info ---- */
static struct bp* hid_device(unsigned uid, const char* name, const unsigned char* descriptor, unsigned n)
{
    struct bp* d = bp_dict();
    char id[16];
    snprintf(id, sizeof(id), "%x", uid);
    bp_set(d, "hidProductID", bp_int(1));
    bp_set(d, "hidVendorID", bp_int(2));
    bp_set(d, "hidCountryCode", bp_int(0));
    bp_set(d, "uuid", bp_str(id));
    bp_set(d, "name", bp_str(name));
    bp_set(d, "displayUUID", bp_str(UUID_PANTALLA));
    bp_set(d, "hidDescriptor", bp_data(descriptor, n));
    return d;
}

/* HID report descriptors as xcertplay's (AirPlayHid.kt): knob {buttons select / home / back, x, y, wheel}; media
 * (one byte: 1 play, 2 pause, 3 play/pause, 4 next, 5 previous, 6 ...); telephony (one byte) */
static const unsigned char KNOB_DESCRIPTOR[] = {
    0x05, 0x01, 0x09, 0x08, 0xa1, 0x01, 0x05, 0x09, 0x09, 0x01, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81,
    0x02, 0x05, 0x0c, 0x0a, 0x23, 0x02, 0x0a, 0x24, 0x02, 0x95, 0x02, 0x81, 0x02, 0x95, 0x05, 0x81, 0x01, 0x05, 0x01,
    0x09, 0x01, 0xa1, 0x00, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7f, 0x75, 0x08, 0x95, 0x02, 0x81, 0x02, 0xc0,
    0x09, 0x38, 0x15, 0x81, 0x25, 0x7f, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06, 0xc0};
static const unsigned char MEDIA_DESCRIPTOR[] = {
    0x05, 0x0c, 0x09, 0x01, 0xa1, 0x01, 0x15, 0x00, 0x25, 0x06, 0x05, 0x0c, 0x0a, 0x00, 0x00, 0x0a, 0xb0, 0x00, 0x0a,
    0xb1, 0x00, 0x0a, 0xcd, 0x00, 0x0a, 0xb5, 0x00, 0x0a, 0xb6, 0x00, 0x0a, 0x9e, 0x02, 0x75, 0x08, 0x95, 0x01, 0x81,
    0x00, 0xc0};

static struct bp* resource(int id)
{
    struct bp* r = bp_dict();
    bp_set(r, "resourceID", bp_int(id));
    bp_set(r, "transferType", bp_int(1));
    bp_set(r, "transferPriority", bp_int(100));
    bp_set(r, "takeConstraint", bp_int(100));
    bp_set(r, "borrowConstraint", bp_int(100));
    bp_set(r, "unborrowConstraint", bp_int(100));
    return r;
}

static struct bp* app_state(int id, const char* key, long long v, int boolean)
{
    struct bp* a = bp_dict();
    bp_set(a, "appStateID", bp_int(id));
    bp_set(a, key, boolean ? bp_bool((int)v) : bp_int(v));
    return a;
}

static void latency(struct bp* list, int type, const char* audio_type)
{
    struct bp* e = bp_add(list, bp_dict());
    bp_set(e, "type", bp_int(type));
    if (audio_type)
        bp_set(e, "audioType", bp_str(audio_type));
    bp_set(e, "inputLatencyMicros", bp_int(0));
    bp_set(e, "outputLatencyMicros", bp_int(0));
}

static void format(struct bp* list, int type, const char* audio_type, unsigned long long out, unsigned long long in)
{
    struct bp* e = bp_add(list, bp_dict());
    bp_set(e, "type", bp_int(type));
    bp_set(e, "audioType", bp_str(audio_type));
    bp_set(e, "audioOutputFormats", bp_uint(out));
    if (in)
        bp_set(e, "audioInputFormats", bp_uint(in));
}


/* bits de formato LPCM: 2+2i mono / 3+2i estereo para 8, 16, 24, 32 y 44,1 kHz; 14 / 15 para 48 kHz */
#define F_ASISTENTE 0x4540ULL
#define F_AVISOS 0xcc00ULL
#define F_TELEFONO 0x54ULL
#define F_MUSICA 0x8800ULL
static int ritmo_de(u64 f)
{
    static const int r[] = { 8000, 16000, 24000, 32000, 44100 };
    int i;
    for (i = 0; i < 5; i++) if (f == 1ULL << (2 + 2 * i) || f == 1ULL << (3 + 2 * i)) return r[i];
    return f == 1ULL << 14 || f == 1ULL << 15 ? 48000 : 0;
}

static struct bp *info_plist(void)
{
    struct bp *d = bp_dict(), *modes, *list, *disp, *area;
    bp_set(d, "sourceVersion", bp_str(VERSION_ORIGEN));
    bp_set(d, "features", bp_uint(FEATURES));
    bp_set(d, "statusFlags", bp_int(4));
    bp_set(d, "model", bp_str("MIB1"));
    bp_set(d, "manufacturer", bp_str("Audi"));
    bp_set(d, "deviceID", bp_str(C.device_id));
    list = bp_set(d, "bluetoothIDs", bp_array());
    bp_add(list, bp_str("02:00:00:00:00:01"));
    bp_set(d, "name", bp_str("Audi MMI"));
    bp_set(d, "rightHandDrive", bp_bool(0));
    bp_set(d, "keepAliveLowPower", bp_bool(0));
    bp_set(d, "keepAliveSendStatsAsBody", bp_bool(0));
    modes = bp_set(d, "modes", bp_dict());
    list = bp_set(modes, "resources", bp_array());
    bp_add(list, resource(1));
    bp_add(list, resource(2));
    list = bp_set(modes, "appStates", bp_array());
    bp_add(list, app_state(2, "state", 0, 1));
    bp_add(list, app_state(1, "speechMode", -1, 0));
    bp_add(list, app_state(3, "state", 0, 1));
    if (!C.sin_sonido) {
    list = bp_set(d, "audioLatencies", bp_array());
    latency(list, 100, 0); latency(list, 100, "default"); latency(list, 100, "media"); latency(list, 100, "telephony");
    latency(list, 100, "speechRecognition"); latency(list, 100, "alert"); latency(list, 101, 0); latency(list, 101, "default");
    list = bp_set(d, "audioFormats", bp_array());
    format(list, 100, "compatibility", F_ASISTENTE, 0);
    format(list, 101, "compatibility", F_AVISOS, 0);
    format(list, 100, "default", F_ASISTENTE, 0);
    format(list, 100, "alert", F_AVISOS, 0);
    format(list, 100, "media", F_MUSICA, 0);
    format(list, 100, "telephony", F_TELEFONO, 0);
    format(list, 100, "speechRecognition", F_ASISTENTE, 0);
    format(list, 101, "default", F_AVISOS, 0);
    }
    list = bp_set(d, "extendedFeatures", bp_array());
    bp_add(list, bp_str("vocoderInfo"));
    bp_add(list, bp_str("enhancedRequestCarUI"));
    list = bp_set(d, "displays", bp_array());
    disp = bp_add(list, bp_dict());
    bp_set(disp, "uuid", bp_str(UUID_PANTALLA));
    bp_set(disp, "type", bp_int(110));
    bp_set(disp, "maxFPS", bp_int(C.fps));
    bp_set(disp, "widthPixels", bp_int(C.ancho));
    bp_set(disp, "heightPixels", bp_int(C.alto));
    bp_set(disp, "widthPixelsMax", bp_int(C.ancho));
    bp_set(disp, "heightPixelsMax", bp_int(C.alto));
    bp_set(disp, "widthPhysical", bp_int(C.ancho_mm));
    bp_set(disp, "heightPhysical", bp_int(C.alto_mm));
    bp_set(disp, "features", bp_int(2));             /* ruleta, sin pantalla tactil */
    bp_set(disp, "primaryInputDevice", bp_int(3));
    bp_set(disp, "uiAppearanceMode", bp_int(0));
    bp_set(disp, "uiAppearanceSetting", bp_int(0));
    bp_set(disp, "mapAppearanceMode", bp_int(0));
    bp_set(disp, "mapAppearanceSetting", bp_int(0));
    list = bp_set(disp, "viewAreas", bp_array());
    area = bp_add(list, bp_dict());
    bp_set(area, "viewAreaIndex", bp_int(0));
    bp_set(area, "widthPixels", bp_int(C.ancho));
    bp_set(area, "heightPixels", bp_int(C.alto));
    bp_set(area, "originXPixels", bp_int(0));
    bp_set(area, "originYPixels", bp_int(0));
    bp_set(area, "viewAreaTransitionControl", bp_int(0));
    bp_set(area, "viewAreaStatusBarEdge", bp_int(0));
    bp_set(area, "viewAreaSupportsFocusTransfer", bp_bool(0));
    bp_set(disp, "initialViewArea", bp_int(0));
    bp_set(disp, "adjacentViewAreas", bp_array());
    bp_set(disp, "cornerMasks", bp_bool(1));
    list = bp_set(d, "hidDevices", bp_array());
    bp_add(list, hid_device(AP_HID_RULETA, "Audi MMI Controller", KNOB_DESCRIPTOR, sizeof(KNOB_DESCRIPTOR)));
    bp_add(list, hid_device(AP_HID_MEDIOS, "Audi Media Keys", MEDIA_DESCRIPTOR, sizeof(MEDIA_DESCRIPTOR)));
    return d;
}

/* ---- emparejamiento ---- */
static void cuerpo_tlv(struct response *a, const u8 *o, unsigned n)
{
    a->type = "application/pairing+tlv8";
    if (!(a->body = (u8 *)malloc(n))) { a->status = 500; return; }
    memcpy(a->body, o, n); a->body_n = n;
}
static void tlv_error(struct response *a, unsigned estado) { u8 b[6]; unsigned at = 0; tlv_byte(b, &at, T_STATE, estado); tlv_byte(b, &at, T_ERROR, 2); cuerpo_tlv(a, b, at); }

static void pair_setup(sesion *s, const peticion *q, struct response *a)
{
    static u8 A[400], data[1024], plain[1024], sub[512], out[1100];
    u8 st[1], prueba[64], M2[64], key[32], nonce[12], sk[32], ltpk[32], sig[64], msg[200];
    char id[64];
    unsigned at = 0, sn = 0, m, idl = (unsigned)strlen(g_id);
    int k, idn;
    if (tlv_get(q->cuerpo, q->n, T_STATE, st, 1) != 1) { tlv_error(a, 0); return; }
    if (st[0] == 1) {
        long long t = C.ms();
        const u8 *b = s->srp.B;
        unsigned bn = sizeof s->srp.B;
        if (srp_start(&s->srp, "Pair-Setup", "3939")) { tlv_error(a, 2); return; }
        s->srp_listo = 1;
        say("AIRPLAY: pair-setup 1/3 (%d ms de cuentas)", (int)(C.ms() - t));
        while (bn > 1 && !*b) { b++; bn--; }
        tlv_byte(out, &at, T_STATE, 2);
        tlv_put(out, &at, T_KEY, b, bn);
        tlv_put(out, &at, T_SALT, s->srp.salt, sizeof s->srp.salt);
    } else if (st[0] == 3) {
        int an = tlv_get(q->cuerpo, q->n, T_KEY, A, sizeof A), pn = tlv_get(q->cuerpo, q->n, T_PROOF, prueba, sizeof prueba);
        if (!s->srp_listo || an <= 0 || pn != 64 || srp_verify(&s->srp, A, (unsigned)an, prueba, 64, s->K, M2)) { say("AIRPLAY: pair-setup: la prueba del iPhone no cuadra (A de %d)", an); tlv_error(a, 4); return; }
        s->hay_K = 1;
        say("AIRPLAY: pair-setup 2/3");
        tlv_byte(out, &at, T_STATE, 4);
        tlv_put(out, &at, T_PROOF, M2, 64);
    } else if (st[0] == 5) {
        k = tlv_get(q->cuerpo, q->n, T_DATA, data, sizeof data);
        if (!s->hay_K || k < 16) { tlv_error(a, 6); return; }
        hkdf512(s->K, 64, "Pair-Setup-Encrypt-Salt", "Pair-Setup-Encrypt-Info", key, 32);
        nonce_label(nonce, "PS-Msg05");
        if (aead_open(key, nonce, 0, 0, data, (unsigned)k, plain)) { say("AIRPLAY: pair-setup 3/3 no es autentico"); tlv_error(a, 6); return; }
        m = (unsigned)k - 16;
        idn = tlv_get(plain, m, T_ID, (u8 *)id, sizeof id - 1);
        if (idn <= 0 || tlv_get(plain, m, T_KEY, ltpk, 32) != 32 || tlv_get(plain, m, T_SIG, sig, 64) != 64) { tlv_error(a, 6); return; }
        id[idn] = 0;
        hkdf512(s->K, 64, "Pair-Setup-Controller-Sign-Salt", "Pair-Setup-Controller-Sign-Info", sk, 32);
        memcpy(msg, sk, 32); memcpy(msg + 32, id, (unsigned)idn); memcpy(msg + 32 + idn, ltpk, 32);
        if (crypto_ed25519_check(sig, ltpk, msg, 64 + (unsigned)idn)) { say("AIRPLAY: pair-setup: firma del iPhone mala"); tlv_error(a, 6); return; }
        empareja(id, ltpk);
        hkdf512(s->K, 64, "Pair-Setup-Accessory-Sign-Salt", "Pair-Setup-Accessory-Sign-Info", sk, 32);
        memcpy(msg, sk, 32); memcpy(msg + 32, g_id, idl); memcpy(msg + 32 + idl, g_publica, 32);
        crypto_ed25519_sign(sig, g_secreta, msg, 64 + idl);
        tlv_put(sub, &sn, T_ID, (const u8 *)g_id, idl);
        tlv_put(sub, &sn, T_KEY, g_publica, 32);
        tlv_put(sub, &sn, T_SIG, sig, 64);
        nonce_label(nonce, "PS-Msg06");
        aead_seal(key, nonce, 0, 0, sub, sn, data);
        tlv_byte(out, &at, T_STATE, 6);
        tlv_put(out, &at, T_DATA, data, sn + 16);
        fase(AP_EMPAREJADO);
    } else { tlv_error(a, st[0] + 1u); return; }
    cuerpo_tlv(a, out, at);
}

static void suelta_medios(void);
static void pair_verify(sesion *s, const peticion *q, struct response *a)
{
    u8 st[1], out[600], sub[300], data[300], nonce[12], sig[64], msg[200];
    unsigned at = 0, sn = 0, idl = (unsigned)strlen(g_id);
    if (tlv_get(q->cuerpo, q->n, T_STATE, st, 1) != 1) { tlv_error(a, 0); return; }
    if (st[0] == 1) {
        if (tlv_get(q->cuerpo, q->n, T_KEY, s->efi_suya, 32) != 32) { tlv_error(a, 2); return; }
        C.azar(s->efi_sec, 32);
        crypto_x25519_public_key(s->efi_pub, s->efi_sec);
        crypto_x25519(s->shared, s->efi_sec, s->efi_suya);
        s->hay_shared = 0;
        hkdf512(s->shared, 32, "Pair-Verify-Encrypt-Salt", "Pair-Verify-Encrypt-Info", s->clave_verif, 32);
        memcpy(msg, s->efi_pub, 32); memcpy(msg + 32, g_id, idl); memcpy(msg + 32 + idl, s->efi_suya, 32);
        crypto_ed25519_sign(sig, g_secreta, msg, 64 + idl);
        tlv_put(sub, &sn, T_ID, (const u8 *)g_id, idl);
        tlv_put(sub, &sn, T_SIG, sig, 64);
        nonce_label(nonce, "PV-Msg02");
        aead_seal(s->clave_verif, nonce, 0, 0, sub, sn, data);
        tlv_byte(out, &at, T_STATE, 2);
        tlv_put(out, &at, T_KEY, s->efi_pub, 32);
        tlv_put(out, &at, T_DATA, data, sn + 16);
    } else if (st[0] == 3) {
        char id[64];
        int idn, k = tlv_get(q->cuerpo, q->n, T_DATA, data, sizeof data);
        const u8 *ltpk;
        nonce_label(nonce, "PV-Msg03");
        if (k < 16 || aead_open(s->clave_verif, nonce, 0, 0, data, (unsigned)k, sub)) { say("AIRPLAY: pair-verify no es autentico"); tlv_error(a, 4); return; }
        idn = tlv_get(sub, (unsigned)k - 16, T_ID, (u8 *)id, sizeof id - 1);
        if (idn <= 0 || tlv_get(sub, (unsigned)k - 16, T_SIG, sig, 64) != 64) { tlv_error(a, 4); return; }
        id[idn] = 0;
        if (!(ltpk = clave_de(id))) { say("AIRPLAY: pair-verify: este iPhone no esta emparejado; que empareje"); tlv_error(a, 4); return; }
        memcpy(msg, s->efi_suya, 32); memcpy(msg + 32, id, (unsigned)idn); memcpy(msg + 32 + idn, s->efi_pub, 32);
        if (crypto_ed25519_check(sig, ltpk, msg, 64 + (unsigned)idn)) { say("AIRPLAY: pair-verify: firma del iPhone mala"); tlv_error(a, 4); return; }
        hkdf512(s->shared, 32, "Control-Salt", "Control-Write-Encryption-Key", s->cif.lee, 32);
        hkdf512(s->shared, 32, "Control-Salt", "Control-Read-Encryption-Key", s->cif.escribe, 32);
        s->cif.nl = s->cif.ne = 0;
        s->hay_shared = s->cifra_ya = 1;             /* cifrada despues de esta respuesta */
        if (g_cur != s) { suelta_medios(); g_cur = s; }
        tlv_byte(out, &at, T_STATE, 4);
        fase(AP_VERIFICADO);
    } else { tlv_error(a, st[0] + 1u); return; }
    cuerpo_tlv(a, out, at);
}

/* {1, X25519 del iPhone} -> nuestra X25519, certificado MFi y su firma cifrada con AES-CTR */
static void auth_setup(const peticion *q, struct response *a)
{
    u8 sec[32], pub[32], sh[32], key[20], iv[20], sig[64], *o, nz = 0;
    int i;
    if (q->n != 33 || q->cuerpo[0] != 1) { say("AIRPLAY: auth-setup raro (%u bytes)", q->n); a->status = 400; return; }
    C.azar(sec, 32);
    crypto_x25519_public_key(pub, sec);
    crypto_x25519(sh, sec, q->cuerpo + 1);
    for (i = 0; i < 32; i++) nz |= sh[i];
    if (!nz) { a->status = 400; return; }
    sha1_2(key, "AES-KEY", 7, sh, 32);
    sha1_2(iv, "AES-IV", 6, sh, 32);
    if (!C.firma(pub, q->cuerpo + 1, sig) || !(o = (u8 *)malloc(40 + C.cert_n + 64))) { say("AIRPLAY: auth-setup: no puedo firmar"); a->status = 500; return; }
    memcpy(o, pub, 32);
    put32(o + 32, C.cert_n); memcpy(o + 36, C.cert, C.cert_n);
    put32(o + 36 + C.cert_n, 64); aes128_ctr(key, iv, sig, 64, o + 40 + C.cert_n);
    a->body = o; a->body_n = 40 + C.cert_n + 64;
    a->type = "application/octet-stream";
    crypto_wipe(sec, 32); crypto_wipe(sh, 32);
    fase(AP_MFI);
}

/* ---- ordenes nuestras al iPhone, por la conexion de avisos ---- */
static void orden(struct bp *c)
{
    char h[200];
    u8 *b, *t;
    unsigned bn = 0, k;
    b = bp_encode(c, &bn);
    bp_free(c);
    if (!b) return;
    if (g_ev) {
        k = (unsigned)snprintf(h, sizeof h, "POST /command RTSP/1.0\r\nContent-Type: " PLIST "\r\nContent-Length: %u\r\nCSeq: %u\r\n\r\n", bn, ++g_ev_cseq);
        if ((t = (u8 *)malloc(k + bn))) { memcpy(t, h, k); memcpy(t + k, b, bn); sella_y_manda(g_ev, &g_ev_cif, t, k + bn); free(t); }
    }
    free(b);
}
static void orden_simple(const char *tipo, struct bp *par) { struct bp *c = bp_dict(); bp_set(c, "type", bp_str(tipo)); bp_set(c, "params", par ? par : bp_dict()); orden(c); }
void ap_pide_clave(void) { orden_simple("forceKeyFrame", NULL); }
void ap_hid(unsigned uid, const u8 *inf, unsigned n)
{
    struct bp *c = bp_dict();
    char id[16];
    snprintf(id, sizeof id, "%x", uid);
    bp_set(c, "type", bp_str("hidSendReport")); bp_set(c, "uuid", bp_str(id)); bp_set(c, "hidReport", bp_data(inf, n));
    orden(c);
}
static void su_orden(const u8 *b, unsigned n)
{
    struct bp *d = bp_decode(b, n);
    const char *t = d ? bp_text(d, "type") : NULL;
    if (t) {
        apunta_plist("orden del iPhone:", d);
        if (!strcmp(t, "requestViewArea")) {
            struct bp *p = bp_dict();
            bp_set(p, "uuid", bp_str(UUID_PANTALLA)); bp_set(p, "viewAreaIndex", bp_int(0));
            bp_set(p, "adjacentViewAreas", bp_array()); bp_set(p, "animationDurationMillis", bp_int(0));
            orden_simple("updateViewArea", p);
        }
    }
    bp_free(d);
}
static void ev_datos(void *u, const u8 *d, unsigned n)
{
    peticion q;
    int k;
    (void)u;
    if (mete(&g_ev_crudo, d, n, 1u << 20) || abre_tramas(&g_ev_cif, &g_ev_crudo, &g_ev_claro)) { say("AIRPLAY: conexion de avisos: trama mala"); red_cierra(g_ev); g_ev = NULL; return; }
    while ((k = lee_peticion(g_ev_claro.b, g_ev_claro.n, &q)) > 0) {
        if (strncmp(q.metodo, "RTSP/", 5) && strncmp(q.metodo, "HTTP/", 5)) {        /* peticion, no respuesta */
            struct response a = { 200, NULL, NULL, 0 };
            unsigned m;
            u8 *o;
            if (strstr(q.ruta, "/command")) su_orden(q.cuerpo, q.n);
            if ((o = haz_respuesta(&q, &a, &m))) { sella_y_manda(g_ev, &g_ev_cif, o, m); free(o); }
        }
        quita(&g_ev_claro, (unsigned)k);
    }
    if (k < 0) g_ev_claro.n = 0;
}
static void ev_fin(void *u) { (void)u; g_ev = NULL; say("AIRPLAY: conexion de avisos cerrada"); }
static void ev_llega(void *u, red_tcp *c)
{
    static const red_cb cb = { ev_datos, ev_fin };
    (void)u;
    if (!g_cur || g_ev) { red_cierra(c); return; }
    hkdf512(g_cur->shared, 32, "Events-Salt", "Events-Write-Encryption-Key", g_ev_cif.escribe, 32);
    hkdf512(g_cur->shared, 32, "Events-Salt", "Events-Read-Encryption-Key", g_ev_cif.lee, 32);
    g_ev_cif.nl = g_ev_cif.ne = 0; g_ev_crudo.n = g_ev_claro.n = 0;
    g_ev = c;
    red_pon(c, &cb, NULL);
    say("AIRPLAY: conexion de avisos abierta");
}

/* ---- reloj comun (como NTP, por UDP); todo en unidades de 2^-32 s ---- */
static u64 g_desfase, g_t1; static int g_en_hora;
static u64 ntp_ya(void) { long long m = C.ms(); return ((u64)(m / 1000) + 2208988800ULL) * 4294967296ULL + (u64)(m % 1000) * 4294967ULL + g_desfase; }
static void put_ntp(u8 *p, u64 v) { put32(p, (unsigned)(v >> 32)); put32(p + 4, (unsigned)v); }
static u64 get_ntp(const u8 *p) { return (u64)get32(p) << 32 | get32(p + 4); }
static void ntp_datos(void *u, const u8 *m, unsigned n, const red_dir *de)
{
    (void)u;
    if (n < 32) return;
    if (m[1] == 210) {                               /* nos pregunta la hora */
        u8 a[32];
        memset(a, 0, 32);
        a[0] = 0x80; a[1] = 211; a[3] = 7;
        memcpy(a + 8, m + 24, 8);
        put_ntp(a + 16, ntp_ya()); put_ntp(a + 24, ntp_ya());
        red_udp_manda(g_ntp, a, 32, de);
    } else if (m[1] == 211 && g_t1 && get_ntp(m + 8) == g_t1) {
        u64 t4 = ntp_ya();
        long long x = (long long)(get_ntp(m + 16) - g_t1) / 2 + (long long)(get_ntp(m + 24) - t4) / 2;
        int lejos = x > 549755813LL || x < -549755813LL;                              /* mas de 128 ms */
        g_t1 = 0;
        g_desfase += (u64)(!g_en_hora || lejos ? x : x / 8);
        if (!g_en_hora) { g_en_hora = 1; say("AIRPLAY: reloj puesto en hora con el iPhone"); }
    }
}
static void ntp_pregunta(void)
{
    u8 m[32];
    memset(m, 0, 32);
    m[0] = 0x80; m[1] = 210; m[3] = 7;
    g_t1 = ntp_ya();
    put_ntp(m + 24, g_t1);
    red_udp_manda(g_ntp, m, 32, &g_ntp_a);
}

/* ---- pantalla: mensajes de {cabecera de 128, cuerpo} ---- */
static u8 g_sps_pps[2048]; static unsigned g_nsp, g_nal = 4; static int g_raros;
static void pan_config(const u8 *b, unsigned n)
{
    unsigned i, at = 5, k, o = 0;
    for (i = 0; i + 4 <= n; i++) if (!memcmp(b + i, "avcC", 4)) { b += i + 4; n -= i + 4; break; }
    if (n < 7 || b[0] != 1) { say("PANTALLA: configuracion que no entiendo (%u bytes)", n); return; }
    g_nal = (b[4] & 3) + 1u;
    for (k = 0; k < 2 && at < n; k++) {
        unsigned cuantos = k ? b[at] : b[at] & 0x1f;
        for (at++, i = 0; i < cuantos && at + 2 <= n; i++) {
            unsigned l = (unsigned)b[at] << 8 | b[at + 1];
            at += 2;
            if (at + l > n || o + 4 + l > sizeof g_sps_pps) break;
            memcpy(g_sps_pps + o, "\0\0\0\1", 4); memcpy(g_sps_pps + o + 4, b + at, l);
            o += 4 + l; at += l;
        }
    }
    g_nsp = o;
    say("PANTALLA: H.264 perfil %u nivel %u, %u bytes de SPS/PPS", b[1], b[3], o);
}
static int pan_imagen(const u8 *cab, const u8 *b, unsigned n)
{
    static u8 *claro, *o; static unsigned cap;
    unsigned m = n, k;
    int clave = 0;
    if (n + 64 > cap) { cap = n + 65536; free(claro); free(o); claro = (u8 *)malloc(cap); o = (u8 *)malloc(cap * 2 + sizeof g_sps_pps); if (!claro || !o) { cap = 0; return -1; } }
    if (n >= 16) {
        u8 nonce[12];
        nonce_counter(nonce, g_pan_cont++);
        if (aead_open(g_pan_clave, nonce, cab, 128, b, n, claro)) { say("PANTALLA: imagen %u no autentica", g_imagenes); return -1; }
        m = n - 16; b = claro;
    }
    k = annexb_convert(b, m, g_nal, o + g_nsp, cap * 2, &clave);
    if (!k) return 0;
    if (clave) memcpy(o, g_sps_pps, g_nsp);
    g_t_img = C.ms();
    if (!g_imagenes++) say("PANTALLA: primera imagen, %u bytes%s", k, clave ? ", completa" : "");
    fase(AP_VIDEO);
    if (C.video) C.video(clave ? o : o + g_nsp, clave ? k + g_nsp : k, clave);
    return 0;
}
static void pan_datos(void *u, const u8 *d, unsigned n)
{
    (void)u;
    if (mete(&g_pan_b, d, n, 8u << 20)) goto mal;
    {
        unsigned at = 0;
        while (g_pan_b.n - at >= 128) {
            const u8 *c = g_pan_b.b + at;
            unsigned l = get32le(c);
            if (l > 4u << 20) { say("PANTALLA: mensaje de %u bytes", l); goto mal; }
            if (g_pan_b.n - at < 128 + l) break;
            if (c[4] == 1) pan_config(c + 128, l);
            else if (c[4] == 0) { if (pan_imagen(c, c + 128, l)) goto mal; }
            else if (g_raros++ < 3) say("PANTALLA: mensaje de tipo %u (%u bytes), no se usa", c[4], l);
            at += 128 + l;
        }
        if (at) quita(&g_pan_b, at);
    }
    return;
mal:
    say("PANTALLA: se corta");
    red_cierra(g_pan); g_pan = NULL; g_pan_b.n = 0;
}
static void pan_fin(void *u) { (void)u; g_pan = NULL; say("PANTALLA: el iPhone la ha cerrado (%u imagenes)", g_imagenes); }
static void pan_llega(void *u, red_tcp *c)
{
    static const red_cb cb = { pan_datos, pan_fin };
    (void)u;
    if (g_pan) { red_cierra(c); return; }
    g_pan = c; g_pan_b.n = 0; g_pan_cont = 0; g_t_img = g_t_pide = C.ms();
    red_pon(c, &cb, NULL);
    say("PANTALLA: el iPhone ha conectado");
}
static void pan_suelta(void) { if (g_pan) red_cierra(g_pan); g_pan = NULL; red_no_escucha(g_pan_oye); g_pan_oye = NULL; vacia(&g_pan_b); }

/* ---- sonido: se acepta, se cuenta y se tira ---- */
static void son_datos(void *u, const u8 *d, unsigned n, const red_dir *de)
{
    int i = (int)((char *)u - (char *)0);
    (void)de;
    if (n < 12) return;
    if (!g_son[i].empezado) { g_son[i].empezado = 1; g_son[i].primera = get32(d + 4); g_son[i].t0 = C.ms(); say("SONIDO %d: llega (no se toca todavia)", 100 + i); }
    g_son[i].paquetes++;
}
static void son_suelta(int i) { if (!g_son[i].si) return; red_udp_cierra(g_son[i].d); red_udp_cierra(g_son[i].k); memset(&g_son[i], 0, sizeof g_son[i]); }

static void suelta_medios(void)
{
    int i;
    pan_suelta();
    for (i = 0; i < 3; i++) son_suelta(i);
    if (g_ev) red_cierra(g_ev);
    g_ev = NULL;
    red_no_escucha(g_ev_oye); g_ev_oye = NULL; vacia(&g_ev_crudo); vacia(&g_ev_claro);
    red_udp_cierra(g_ntp); g_ntp = NULL; g_ntp_pide = 0; g_en_hora = 0; g_t1 = 0;
    red_udp_cierra(g_viva); g_viva = NULL;
}

/* ---- SETUP ---- */
static void setup_sesion(sesion *s, const struct bp *d, struct response *a)
{
    struct bp *r = bp_dict(), *f;
    const struct bp *pide = bp_get(d, "features");
    unsigned i;
    if (!g_ev_oye) g_ev_oye = red_escucha(0, &g_ev_puerto, ev_llega, NULL);
    if (!g_ntp) g_ntp = red_udp_abre(&g_ntp_puerto, ntp_datos, NULL);
    g_ntp_a = s->quien;
    g_ntp_a.puerto = (unsigned short)bp_num_or(d, "timingPort", 0);
    g_ntp_pide = g_ntp && g_ntp_a.puerto; g_ntp_t = 0;
    bp_set(r, "timingPort", bp_int(g_ntp ? g_ntp_puerto : 0));
    bp_set(r, "eventPort", bp_int(g_ev_oye ? g_ev_puerto : 0));
    if (bp_num_or(d, "keepAliveLowPower", 0)) { if (!g_viva) g_viva = red_udp_abre(&g_viva_puerto, NULL, NULL); if (g_viva) bp_set(r, "keepAlivePort", bp_int(g_viva_puerto)); }
    f = bp_set(r, "enabledFeatures", bp_array());
    if (pide && pide->type == BP_ARRAY) for (i = 0; i < pide->n; i++) if (pide->items[i]->type == BP_STR && !strcmp(pide->items[i]->s, "viewAreas")) bp_add(f, bp_str("viewAreas"));
    apunta_plist("respuesta a SETUP:", r);
    con_plist(a, r);
    fase(AP_SESION);
}
static void clave_canal(const sesion *s, u64 con, u8 k[32])
{
    char sal[64], num[24];
    int i = 23;
    num[23] = 0;
    do { num[--i] = (char)('0' + (int)(con % 10)); con /= 10; } while (con);
    snprintf(sal, sizeof sal, "DataStream-Salt%s", num + i);
    hkdf512(s->shared, 32, sal, "DataStream-Output-Encryption-Key", k, 32);
}
static void setup_canales(sesion *s, const struct bp *l, struct response *a)
{
    struct bp *r, *lista, *e;
    unsigned i;
    if (g_cur != s) { a->status = 403; return; }
    r = bp_dict(); lista = bp_set(r, "streams", bp_array());
    for (i = 0; i < l->n; i++) {
        const struct bp *st = l->items[i], *idv = bp_get(st, "streamConnectionID");
        int tipo = (int)bp_num_or(st, "type", -1);
        u64 con = idv && idv->type == BP_INT ? idv->u : 0;
        if (tipo == 110) {
            unsigned short p = 0;
            pan_suelta();
            clave_canal(s, con, g_pan_clave);
            if (!(g_pan_oye = red_escucha(0, &p, pan_llega, NULL))) { say("PANTALLA: no hay puerto"); continue; }
            e = bp_add(lista, bp_dict());
            bp_set(e, "type", bp_int(110)); bp_set(e, "dataPort", bp_int(p));
            fase(AP_PANTALLA);
        } else if (tipo >= 100 && tipo <= 102 && !C.sin_sonido) {
            int k = tipo - 100, ritmo = ritmo_de((u64)bp_num_or(st, "audioFormat", 0));
            unsigned short pd = 0, pk = 0;
            if (!ritmo) { say("SONIDO %d: formato que no se ofrecio", tipo); continue; }
            son_suelta(k);
            g_son[k].d = red_udp_abre(&pd, son_datos, (char *)0 + k); g_son[k].k = red_udp_abre(&pk, NULL, NULL);
            g_son[k].si = 1; g_son[k].ritmo = ritmo; g_son[k].con = con;
            e = bp_add(lista, bp_dict());
            bp_set(e, "type", bp_int(tipo)); bp_set(e, "dataPort", bp_int(pd)); bp_set(e, "controlPort", bp_int(pk)); bp_set(e, "streamConnectionID", bp_uint(con));
        } else say("AIRPLAY: canal de tipo %d, no se ofrece", tipo);
    }
    apunta_plist("respuesta a SETUP de canales:", r);
    con_plist(a, r);
}
static void teardown(sesion *s, const struct bp *d)
{
    const struct bp *l = d ? bp_get(d, "streams") : NULL;
    unsigned i;
    if (g_cur != s) return;
    if (!l || l->type != BP_ARRAY || !l->n) { say("AIRPLAY: el iPhone lo cierra todo"); pan_suelta(); for (i = 0; i < 3; i++) son_suelta((int)i); return; }
    for (i = 0; i < l->n; i++) {
        int t = (int)bp_num_or(l->items[i], "type", -1);
        say("AIRPLAY: el iPhone cierra el canal %d", t);
        if (t == 110) pan_suelta(); else if (t >= 100 && t <= 102) son_suelta(t - 100);
    }
}
static void feedback(struct response *a)
{
    struct bp *d = bp_dict(), *l = bp_set(d, "streams", bp_array()), *e;
    int i;
    for (i = 0; i < 3; i++) {
        long long va;
        if (!g_son[i].si) continue;
        e = bp_add(l, bp_dict());
        bp_set(e, "type", bp_int(100 + i)); bp_set(e, "sampleRate", bp_int(g_son[i].ritmo));
        if (!g_son[i].empezado) continue;
        va = C.ms() - g_son[i].t0;
        bp_set(e, "streamConnectionID", bp_uint(g_son[i].con)); bp_set(e, "timestamp", bp_uint(ntp_ya()));
        bp_set(e, "timestampRawNs", bp_int(C.ms() * 1000000LL));
        bp_set(e, "sampleTime", bp_uint((g_son[i].primera + (u64)va * (unsigned)g_son[i].ritmo / 1000) & 0xffffffffULL));
    }
    if (l->n) con_plist(a, d); else bp_free(d);
}

/* ---- la conexion de control ---- */
static void atiende(sesion *s, const peticion *q, struct response *a)
{
    if (!strcmp(q->metodo, "SETUP") || !strcmp(q->metodo, "TEARDOWN")) {
        struct bp *d = bp_decode(q->cuerpo, q->n);
        const struct bp *l = d ? bp_get(d, "streams") : NULL;
        if (d) apunta_plist(q->metodo, d);
        if (q->metodo[0] == 'T') teardown(s, d);
        else if (!d || !s->hay_shared) a->status = 400;
        else if (l && l->type == BP_ARRAY) setup_canales(s, l, a);
        else setup_sesion(s, d, a);
        bp_free(d);
    } else if (!strcmp(q->metodo, "RECORD")) { }
    else if (strstr(q->ruta, "/pair-setup")) pair_setup(s, q, a);
    else if (strstr(q->ruta, "/pair-verify")) pair_verify(s, q, a);
    else if (strstr(q->ruta, "/auth-setup")) auth_setup(q, a);
    else if (strstr(q->ruta, "/info")) { con_plist(a, info_plist()); fase(AP_INFO); }
    else if (strstr(q->ruta, "/command")) su_orden(q->cuerpo, q->n);
    else if (strstr(q->ruta, "/feedback")) feedback(a);
    else say("AIRPLAY: no conozco %s %s (%u bytes): contesto que bien", q->metodo, q->ruta, q->n);
}
static void ses_datos(void *u, const u8 *d, unsigned n)
{
    sesion *s = (sesion *)u;
    peticion q;
    int k;
    if (s->muere) return;
    if (mete(s->cifrada ? &s->crudo : &s->claro, d, n, 1u << 20)) goto mal;
    for (;;) {
        struct response a = { 200, NULL, NULL, 0 };
        unsigned m;
        u8 *o;
        if (s->cifrada && abre_tramas(&s->cif, &s->crudo, &s->claro)) { say("AIRPLAY: trama de control no autentica"); goto mal; }
        if ((k = lee_peticion(s->claro.b, s->claro.n, &q)) < 0) { say("AIRPLAY: peticion ilegible"); goto mal; }
        if (!k) return;
        if (!strstr(q.ruta, "/feedback")) say("AIRPLAY: <- %s %s (%u bytes)", q.metodo, q.ruta, q.n);
        atiende(s, &q, &a);
        o = haz_respuesta(&q, &a, &m);
        free(a.body);
        if (!o) goto mal;
        if (s->cifrada) sella_y_manda(s->c, &s->cif, o, m); else red_manda(s->c, o, m);
        free(o);
        if (a.status != 200) say("AIRPLAY: contesto %d", a.status);
        quita(&s->claro, (unsigned)k);
        if (s->cifra_ya) { s->cifra_ya = 0; s->cifrada = 1; if (s->claro.n) { mete(&s->crudo, s->claro.b, s->claro.n, 1u << 20); s->claro.n = 0; } }
    }
mal:
    s->muere = 1;
}
static void ses_fin(void *u) { sesion *s = (sesion *)u; s->c = NULL; s->muere = 1; say("AIRPLAY: el iPhone ha cerrado la conexion"); }
static void ses_llega(void *u, red_tcp *c)
{
    static const red_cb cb = { ses_datos, ses_fin };
    sesion *s = (sesion *)calloc(1, sizeof *s);
    (void)u;
    if (!s) { red_cierra(c); return; }
    s->c = c; s->sig = g_ses; g_ses = s;
    red_quien(c, &s->quien);
    red_pon(c, &cb, s);
    fase(AP_CONECTA);
}
int ap_escucha(unsigned short puerto) { g_oye = red_escucha(puerto, NULL, ses_llega, NULL); return g_oye ? 0 : -1; }

void ap_atiende(void)
{
    sesion **p = &g_ses, *s;
    long long t = C.ms();
    while ((s = *p)) {
        if (!s->muere) { p = &s->sig; continue; }
        *p = s->sig;
        if (s->c) red_cierra(s->c);
        if (g_cur == s) { suelta_medios(); g_cur = NULL; }
        vacia(&s->crudo); vacia(&s->claro);
        crypto_wipe(s, sizeof *s);
        free(s);
    }
    if (g_ntp_pide && t - g_ntp_t >= 1000) { g_ntp_t = t; ntp_pregunta(); }
    if (C.clave_quieta && g_pan && g_ev && t - g_t_img >= 3000 && t - g_t_pide >= 3000) { g_t_pide = t; ap_pide_clave(); }     /* pantalla quieta */
    red_atiende();
}
void ap_acaba(void)
{
    sesion *s;
    for (s = g_ses; s; s = s->sig) s->muere = 1;
    red_no_escucha(g_oye); g_oye = NULL;
    ap_atiende();
}
