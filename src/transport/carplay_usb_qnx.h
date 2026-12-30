/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - carplay_usb_qnx.h
 * Transporte del multiplexor Apple de la config 6 (CarPlay nativo) en la MMI. */
#ifndef CARPLAY_USB_QNX_H
#define CARPLAY_USB_QNX_H
#include <stdint.h>

int cpusb_inicia(void (*log)(const char *));   /* carga libusbdi y conecta los buses. 1 = ok */
int cpusb_abre(void);                          /* 1 = multiplexor de config 6 abierto, 0 = aun no, -1 = fallo */
const char *cpusb_fallo(void);
int cpusb_hay(void);                           /* hay un iPhone enchufado */

/* callbacks para mux_apple (mux_cb) e iap2 (iap2_io) */
int      cpusb_lee(void *yo, uint8_t *d, unsigned n, int timeout);   /* >0, 0 nada, -1 */
int      cpusb_escribe(void *yo, const uint8_t *d, unsigned n);      /* 0 = bien */
unsigned cpusb_ahora(void);

void cpusb_suelta(int normal);                 /* cierra; normal=1 devuelve el iPhone a su modo */

/* Enlace de red CDC-NCM de la config 6 (N6): hay que tener el multiplexor ya abierto. */
int cpusb_ncm_abre(void);                      /* 1 = enlace NCM listo, 0 = aun no, -1 = fallo */
int cpusb_ncm_hay(void);
const unsigned char *cpusb_ncm_mac(void);      /* 6 bytes */
int cpusb_ncm_lee(unsigned char *d, unsigned n, int timeout);   /* bytes del pipe IN */
int cpusb_ncm_escribe(const unsigned char *d, unsigned n);      /* 0 = bien (un bloque NTB) */
int cpusb_ncm_notif(void);                                      /* lee la notificacion de control (red conectada) */
void cpusb_ncm_viva(void);                                      /* ya entran tramas: no esperar por las notificaciones */

#endif
