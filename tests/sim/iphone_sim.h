/* SPDX-License-Identifier: GPL-3.0-or-later
 * iPhone de mentira para el PC: habla el protocolo de src/espejo con un video H.264 (Annex-B) de fichero.
 * Comprueba todo lo que le manda el programa; iph_mal() dice que hizo mal (NULL si nada).
 * En el nombre del fichero, %u se cambia por el ancho pedido en HPD1. */
#ifndef IPHONE_SIM_H
#define IPHONE_SIM_H
#include <stdint.h>
typedef struct iphone_sim iphone_sim;
/* modo: "" normal | mudo (ni saluda) | espera (no saluda hasta recibir PING) | sin_confianza (saluda y nada mas) | callado (saluda y se calla hasta otro PING) | raro (mete mensajes desconocidos) | hevc */
iphone_sim *iph_abre(const char *h264, const char *modo);
void iph_cierra(iphone_sim *s);
void iph_recibe(iphone_sim *s, const uint8_t *d, unsigned n);       /* del programa */
int  iph_lee(iphone_sim *s, uint8_t *d, unsigned n);                /* hacia el programa; 0 = nada ahora */
const char *iph_mal(const iphone_sim *s);
void iph_datos(const iphone_sim *s, unsigned *ancho, unsigned *alto, int *demo, unsigned *imagenes, unsigned *permisos, int *parado);
#endif
