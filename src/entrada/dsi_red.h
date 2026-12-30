/* SPDX-License-Identifier: GPL-3.0-or-later
 * Conexion TCP con el RCC para dsi_teclas (la MMI no tiene cabeceras de sockets: se cargan a mano). */
#ifndef DSI_RED_H
#define DSI_RED_H
/* devuelve el descriptor, o -1 (*por dice por que). ip: "10.0.0.16" */
int dsir_conecta(const char *ip, int puerto, const char **por);
int dsir_error(void);           /* numero del ultimo error del sistema; -1: no se sabe */
#endif
