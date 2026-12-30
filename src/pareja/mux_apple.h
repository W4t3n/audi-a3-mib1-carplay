/* SPDX-License-Identifier: GPL-3.0-or-later
 * Canal de gestion del iPhone por USB (interfaz FF/FE, "Apple USB Multiplexor"): lleva dentro conexiones
 * parecidas a TCP. Formato segun libimobiledevice/usbmuxd (src/device.c). Aqui, una conexion cada vez.
 * El saludo VERSION es de una sola vez por cada configuracion USB: no cerrar y volver a abrir sin motivo. */
#ifndef MUX_APPLE_H
#define MUX_APPLE_H
#include <stdint.h>

typedef struct {
    void *yo;
    int  (*lee)(void *yo, uint8_t *d, unsigned n, int ms);          /* <0 si se ha ido, 0 si no hay nada */
    int  (*escribe)(void *yo, const uint8_t *d, unsigned n);        /* 0 = bien */
    unsigned (*ahora)(void);                                        /* milisegundos */
    void (*nota)(const char *t);
} mux_cb;

enum { MUX_CERRADA, MUX_LLAMANDO, MUX_ABIERTA };

typedef struct {
    mux_cb cb;
    int version, roto;
    uint16_t tx, rx, puerto_sig;
    /* la conexion */
    int estado, rechazada;
    uint16_t mio, suyo;
    uint32_t seq, ack, su_ack, su_ventana;
    uint8_t ent[66 * 1024]; unsigned nent;        /* paquetes a medio llegar */
    uint8_t dat[64 * 1024]; unsigned ndat;        /* datos recibidos sin entregar */
} mux_t;

void mux_prepara(mux_t *m, const mux_cb *cb);
int  mux_saluda(mux_t *m, int ms);                                  /* 1 = bien, 0 = no contesta, -1 = se ha ido */
void mux_supon(mux_t *m);                                           /* no contesta: puede que ya le saludaran en esta configuracion */
int  mux_llama(mux_t *m, uint16_t puerto, int ms);                  /* 1, 0 (rechazada o no contesta), -1 */
int  mux_manda(mux_t *m, const uint8_t *d, unsigned n);             /* 0 = bien */
int  mux_recibe(mux_t *m, uint8_t *d, unsigned n, int ms);          /* >0; 0 = nada todavia; -1 = cerrada o se ha ido */
int  mux_atiende(mux_t *m);                                         /* sin esperar: contesta a lo que haya; -1 = se ha ido */
void mux_cuelga(mux_t *m);
#endif
