/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - iap2.h
 * iAP2 por cable (el servicio carkit): capa de enlace (paquetes FF 5A) y la
 * sesión de control (mensajes 40 40). Sobre esto van identificación,
 * autenticación con la identidad MFi y CarPlayStartSession.
 *
 * Protocolo de nbt-android-auto (cp_iap2.c, GPL-3.0-only, (C) 2026 Valentin
 * Radu) y xcertplay; implementación propia. Modo "wired": marcador + SYN
 * nuestros, sin asentimientos. Checksum = 0x100 - (suma de bytes & 0xff). */
#ifndef MIB1_IAP2_H
#define MIB1_IAP2_H

#include <stddef.h>

typedef struct iap2_io {
    int (*write)(void *ctx, const unsigned char *data, unsigned n);
    int (*read)(void *ctx, unsigned char *buf, unsigned cap, unsigned ms, unsigned *got);
    long long (*now_ms)(void *ctx);
    void *ctx;
} iap2_io;

typedef struct iap2 iap2;
/* cada mensaje de la sesión de control (id de 16 bits + parámetros) */
typedef void (*iap2_on_msg)(void *user, unsigned id, const unsigned char *params, unsigned n);

iap2 *iap2_new(const iap2_io *io, iap2_on_msg cb, void *user);
void  iap2_free(iap2 *l);
int   iap2_start(iap2 *l, unsigned ms);     /* marcador + SYN; espera el SYN del iPhone. 0 ok */
int   iap2_send(iap2 *l, unsigned id, const unsigned char *params, unsigned n);  /* mensaje de control */
int   iap2_poll(iap2 *l, unsigned ms);      /* lee y despacha a cb. 1 = algo, 0 = nada, -1 = fallo/reset */
int   iap2_synced(const iap2 *l);

/* ---- framing puro (para pruebas y reutilización) ---- */
#define IAP2_CONTROL 10
unsigned char iap2_csum(const unsigned char *b, unsigned n);
unsigned iap2_link_build(unsigned control, unsigned seq, unsigned ack, unsigned session,
                         const unsigned char *p, unsigned n, unsigned char *out);
unsigned iap2_csm_build(unsigned id, const unsigned char *params, unsigned n, unsigned char *out);
unsigned iap2_prm(unsigned char *b, unsigned at, unsigned id, const void *data, unsigned n);
unsigned iap2_prm_str(unsigned char *b, unsigned at, unsigned id, const char *s);
unsigned iap2_prm_u8(unsigned char *b, unsigned at, unsigned id, unsigned v);
unsigned iap2_prm_u16(unsigned char *b, unsigned at, unsigned id, unsigned v);
unsigned iap2_prm_u16s(unsigned char *b, unsigned at, unsigned id, const unsigned short *v, unsigned count);
const unsigned char *iap2_prm_find(const unsigned char *p, unsigned n, unsigned id, unsigned *len);

#endif
