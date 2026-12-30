/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - lockdown.h
 * Mensajes de lockdown (el servicio de confianza del iPhone, puerto 62078).
 * Cada mensaje es un plist XML precedido de su longitud en 4 bytes big-endian.
 * Aqui se construyen las peticiones y se enmarcan/desenmarcan; el transporte
 * (usbmux sobre los endpoints bulk) y el TLS van por encima, en otra pieza.
 *
 * Referencias de protocolo: libimobiledevice (lockdown) y nbt-android-auto;
 * los valores exactos se validan contra el iPhone real en la fase N4. */
#ifndef MIB1_LOCKDOWN_H
#define MIB1_LOCKDOWN_H

#include <stddef.h>
#include "plist.h"

/* --- Peticiones (devuelven un plist nuevo; el llamante lo libera con pl_free) --- */
plist *ld_query_type(const char *label);
plist *ld_get_value(const char *label, const char *domain /*o NULL*/, const char *key);
plist *ld_start_session(const char *label, const char *host_id, const char *system_buid);
/* Empareja: certificados en DER. host_id y system_buid son UUIDs del host. */
plist *ld_pair(const char *label, const char *host_id, const char *system_buid,
               const unsigned char *device_cert, size_t device_cert_n,
               const unsigned char *host_cert, size_t host_cert_n,
               const unsigned char *root_cert, size_t root_cert_n);

/* --- Enmarcado: prefijo de longitud de 4 bytes big-endian + XML --- */
/* Devuelve buffer malloc() con [len BE32][xml]; *out_n = total. NULL si error. */
unsigned char *ld_encode(const plist *msg, size_t *out_n);
/* Lee un mensaje enmarcado de 'buf' (len bytes disponibles). Si hay un mensaje
 * completo, devuelve el plist y pone *consumed = 4 + payload. Si faltan bytes,
 * devuelve NULL y *consumed = 0 (reintentar con mas datos). */
plist *ld_decode(const unsigned char *buf, size_t len, size_t *consumed);

/* --- Lectura de respuestas --- */
/* Si la respuesta trae "Error", devuelve esa cadena; si no, NULL. */
const char *ld_error(const plist *resp);
/* Valor de "Request". */
const char *ld_request(const plist *resp);

#endif
