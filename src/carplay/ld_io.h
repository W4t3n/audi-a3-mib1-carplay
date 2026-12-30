/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - ld_io.h
 * Intercambio de lockdown sobre una conexión del multiplexor usbmux:
 * escribe la petición (longitud BE32 + plist XML) y lee la respuesta igual.
 * Junta plist + lockdown + usbmux. El TLS de StartSession irá por encima. */
#ifndef MIB1_LD_IO_H
#define MIB1_LD_IO_H

#include "plist.h"
#include "lockdown.h"
#include "usbmux.h"

/* Envía 'req' y deja la respuesta en *resp (el llamante la libera con pl_free).
 * 0 si ok, -1 si falla la conexión o el plist. */
int ld_exchange(mux_tcp *c, const plist *req, plist **resp, unsigned ms);

#endif
