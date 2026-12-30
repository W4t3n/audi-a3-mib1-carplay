/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - usbmux.h
 * Multiplexor USB del iPhone (usbmux version 2) y el TCP mínimo que va dentro,
 * sobre el que viaja lockdown (puerto 62078) y luego el servicio carkit.
 *
 * Protocolo aprendido de nbt-android-auto (cp_lockdown.c, GPL-3.0-only,
 * Copyright (C) 2026 Valentin Radu) y de LIVI / xcertplay. Implementación
 * propia. Formato: cabecera de 16 bytes {protocol, length, 0xfeedface, seq16,
 * ack16} big-endian; dentro del protocolo 6 va un TCP de 20 bytes
 * {sport, dport, seq, ack, 0x50, flags, window, 0, 0}.
 *
 * El transporte real (los dos endpoints bulk del multiplexor en la MMI) se
 * inyecta con mux_io, de modo que esto se prueba en PC con un iPhone de mentira. */
#ifndef MIB1_USBMUX_H
#define MIB1_USBMUX_H

#include <stddef.h>

/* Transporte: lo rellena quien use el módulo (bulk de QNX en el coche;
 * un iPhone simulado en las pruebas). */
typedef struct mux_io {
    /* Escribe n bytes en el endpoint de salida. Devuelve 0 si todo bien. */
    int (*write)(void *ctx, const unsigned char *data, unsigned n);
    /* Lee hasta cap bytes del endpoint de entrada, esperando como mucho ms.
     * *got = bytes leídos (0 = nada aún). Devuelve 0 si ok (incluido timeout). */
    int (*read)(void *ctx, unsigned char *buf, unsigned cap, unsigned ms, unsigned *got);
    /* Reloj monótono en milisegundos. */
    long long (*now_ms)(void *ctx);
    void *ctx;
} mux_io;

typedef struct mux mux;
typedef struct mux_tcp mux_tcp;

mux  *mux_new(const mux_io *io);
void  mux_free(mux *m);
/* Saludo de versión 2 + frame de setup. 0 si ok. */
int   mux_handshake(mux *m, unsigned ms);

/* Abre una conexión TCP a 'port' del iPhone (p. ej. 62078 lockdown). */
mux_tcp *mux_tcp_open(mux *m, unsigned port, unsigned ms);
int   mux_tcp_write(mux_tcp *c, const unsigned char *b, unsigned n);
/* Lee EXACTAMENTE n bytes. 0 si ok, -1 si se cierra o expira. */
int   mux_tcp_read(mux_tcp *c, unsigned char *out, unsigned n, unsigned ms);
/* Lee lo que haya (hasta cap). Devuelve nº de bytes, 0 si nada, -1 si error. */
int   mux_tcp_read_some(mux_tcp *c, unsigned char *out, unsigned cap, unsigned ms);
void  mux_tcp_close(mux_tcp *c);
int   mux_tcp_is_closed(const mux_tcp *c);

/* ---- Funciones puras de framing (para pruebas y reutilización) ---- */
#define MUX_HDR 16
#define MUX_TCP_PROTO 6
#define MUX_TCP_HDR 20
enum { TCP_FIN = 0x01, TCP_SYN = 0x02, TCP_RST = 0x04, TCP_ACK = 0x10 };

/* Construye una cabecera mux + payload en out. Devuelve el total (16+n). */
unsigned mux_frame_build(unsigned protocol, unsigned seq, unsigned ack,
                         const unsigned char *payload, unsigned n, unsigned char *out);
/* Construye un segmento TCP (20 + n) en out. Devuelve el total. */
unsigned mux_tcp_seg_build(unsigned sport, unsigned dport, unsigned seq, unsigned ack,
                           unsigned flags, unsigned window,
                           const unsigned char *payload, unsigned n, unsigned char *out);

#endif
