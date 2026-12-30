/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - iap2_carplay.h
 * La conversación de control de CarPlay sobre iAP2: identificación,
 * autenticación con el certificado MFi del usuario, y aviso de CarPlayAvailability.
 * (CarPlayStartSession completo necesita la red NCM y AirPlay: N6/N7.)
 *
 * Protocolo de nbt-android-auto (cp_iap2.c, GPL-3.0-only, (C) 2026 Valentin
 * Radu) y xcertplay; implementación propia. */
#ifndef MIB1_IAP2_CARPLAY_H
#define MIB1_IAP2_CARPLAY_H

#include "iap2.h"
#include "mfi_identity.h"

typedef struct {
    const char *nombre;         /* nombre del accesorio, p.ej. "Audi MMI" */
    unsigned ncm_interface;     /* nº de interfaz del control NCM (grupo USBHostTransport) */
} iap2cp_cfg;

typedef struct iap2cp iap2cp;

iap2cp *iap2cp_new(const iap2_io *io, const mfi_identity *id, const iap2cp_cfg *cfg);
void    iap2cp_free(iap2cp *c);
/* opcional: callback para ver la conversación (sincronización, cada mensaje). */
void    iap2cp_set_log(iap2cp *c, void (*log)(const char *));

/* Arranca el enlace y lleva la conversación hasta autenticar (o fallar/expirar).
 * 0 = autenticado; -1 = fallo o timeout. */
int     iap2cp_run(iap2cp *c, unsigned ms);
/* Sigue atendiendo mensajes (CarPlayAvailability, etc.) una vez autenticado. */
int     iap2cp_poll(iap2cp *c, unsigned ms);

/* Parámetros de red para responder CarPlayStartSession (0x4301). Si CarPlayAvailability
 * ya ha llegado, el StartSession se envía en el acto; si no, al recibir 0x4300. */
void    iap2cp_set_net(iap2cp *c, const char *address, unsigned port, const char *mac,
                       const char *public_key, const char *source_version);
int     iap2cp_start_sent(const iap2cp *c);

int     iap2cp_identified(const iap2cp *c);
int     iap2cp_authenticated(const iap2cp *c);
int     iap2cp_carplay_available(const iap2cp *c);
int     iap2cp_failed(const iap2cp *c);

#endif
