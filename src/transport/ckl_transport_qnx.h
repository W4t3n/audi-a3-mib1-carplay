/* SPDX-License-Identifier: GPL-3.0-or-later
 * Transporte USB para la MMI (io-usb de QNX, libusbdi.so.2): el Carlinkit de verdad.
 *   q = ckl_qnx_inicia(log)          una vez: se conecta a los dos buses y vigila entradas y salidas
 *   ckl_qnx_abre(q, &t)              1 si hay adaptador y queda abierto; 0 si todavia no hay
 *   ... t.read / t.write ...         devuelven <0 si el adaptador se va o falla
 *   ckl_qnx_cierra(q)                lo suelta; se puede volver a abrir */
#ifndef CKL_TRANSPORT_QNX_H
#define CKL_TRANSPORT_QNX_H
#include "../carlink/ckl_session.h"
typedef struct ckl_qnx ckl_qnx;
ckl_qnx *ckl_qnx_inicia(void (*log)(const char *));
int  ckl_qnx_abre(ckl_qnx *q, ckl_transport *t);
void ckl_qnx_cierra(ckl_qnx *q);
#endif
