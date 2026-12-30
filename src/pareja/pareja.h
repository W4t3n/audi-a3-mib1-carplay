/* SPDX-License-Identifier: GPL-3.0-or-later
 * "Confiar en este ordenador": el emparejamiento normal del iPhone con un ordenador (lockdown, puerto 62078
 * del canal de gestion), como lo hace libimobiledevice. El programa crea SUS propias claves, el movil pregunta
 * al usuario y, si acepta y pone el codigo, se quedan guardados los dos. No tiene nada que ver con los
 * certificados MFi de los accesorios.
 *
 * El fichero de la pareja lleva una clave privada: quien lo tenga y enchufe el movil DESBLOQUEADO pasa por este
 * ordenador. Se queda en la SD del coche; no copiarlo a ningun sitio. Se anula en el movil con Ajustes > General >
 * Transferir o restablecer > Restablecer > Restablecer localizacion y privacidad. */
#ifndef PAREJA_H
#define PAREJA_H
#include "mux_apple.h"

typedef struct {
    const char *fichero;                 /* donde se guarda la pareja */
    const char *semilla;                 /* fichero con azar hecho en casa (la MMI puede no tener /dev/urandom) */
    void (*nota)(const char *);          /* al informe; nunca lleva claves ni numeros de serie */
    void (*aviso)(const char *);         /* para el usuario, corto */
    int  (*sigue)(void);                 /* 0 = hay que parar */
    void (*duerme)(int ms);
    unsigned (*ahora)(void);
} par_cb;

enum { PAR_OK = 1, PAR_OTRA = 0, PAR_SE_FUE = -1, PAR_NEGADO = -2, PAR_MAL = -3 };

int  pareja_claves(const par_cb *cb);              /* carga las claves o las crea (tarda unos segundos). 1 = bien */
int  pareja_confia(mux_t *m, int espera_ms);       /* saluda, empareja si hace falta y deja la sesion segura abierta */
int  pareja_nueva(void);                           /* 1 si el "Confiar" se acaba de dar en esta ejecucion */
void pareja_servicio(const char *nombre);          /* solo para averiguar: apunta si el movil ofrece ese servicio */

/* com.apple.carkit.service: abre el stream (TLS) sobre el que corre iAP2. 1 = listo.
 * Requiere una sesion ya confiada (pareja_confia == PAR_OK). */
int  pareja_carkit(void);
int  carkit_manda(const unsigned char *d, unsigned n);          /* 0 = bien */
int  carkit_recibe(unsigned char *d, unsigned n, int ms);       /* >0 bytes, 0 nada, -1 */
/* azar bueno (CTR-DRBG) para las claves de AirPlay; despues de pareja_claves. 1 = bien, hasta 1024 bytes */
int  pareja_azar(unsigned char *d, unsigned n);
/* lo que espera cada lectura cifrada cuando no hay nada (50 ms de fabrica); con video en marcha, menos */
void pareja_espera(int ms);
#endif
