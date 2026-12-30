/* SPDX-License-Identifier: GPL-3.0-or-later
 * El iPhone por el cable, en modo "pantalla" (interfaz FF/2A que solo aparece si se le pide).
 *   iph_inicia(log)     una vez
 *   iph_gestion()       un paso: busca el movil, le pide el modo pantalla, espera a que vuelva y abre el canal
 *                       de gestion. 1 = abierto; 0 = todavia no (volver a llamar); -1 = no hay manera (iph_fallo())
 *   iph_pantalla()      despues, abre el canal de pantalla (mismos valores). El iPhone saluda en cuanto se abre
 *                       y, si no confia en el ordenador, se bloquea hasta reiniciarlo: antes hay que tener su confianza
 *   iph_lee / iph_escribe    pantalla          iph_glee / iph_gescribe    gestion
 *   iph_cierra()        suelta la pantalla     iph_suelta(1)    lo suelta todo y lo devuelve a su modo normal */
#ifndef IPHONE_QNX_H
#define IPHONE_QNX_H
#include <stdint.h>
int  iph_inicia(void (*log)(const char *));
int  iph_gestion(void);
int  iph_pantalla(void);
int  iph_sigue(void);                                        /* 0 si se ha ido desde que se abrio */
void iph_espera_otro(int de_entrada);                       /* no hacer caso al enchufado hasta que lo quiten y vuelva */
void iph_otra_vez(void);                                     /* en la proxima iph_gestion(), elegir otra vez la configuracion */
int  iph_lee(uint8_t *d, unsigned n, int timeout);           /* <0 si se va o falla, 0 si no hay nada */
int  iph_escribe(const uint8_t *d, unsigned n);              /* 0 = bien */
int  iph_glee(void *, uint8_t *d, unsigned n, int timeout);
int  iph_gescribe(void *, const uint8_t *d, unsigned n);
void iph_empujon(void);                                      /* orden 0x40: despierta al movil si no saluda */
void iph_cierra(void);
void iph_suelta(int normal);
int  iph_reinicia(void);                                     /* reinicia la conexion USB del movil; 1 si se ha podido */
int  iph_hay(void);                                          /* 1 si ahora mismo hay un iPhone enchufado */
void iph_cuentas(unsigned *lecturas, unsigned *vacias);      /* lecturas con datos y agotadas por tiempo */
const char *iph_fallo(void);
int  iph_visto(void);                                        /* 1 si ha habido algun iPhone enchufado */
#endif
