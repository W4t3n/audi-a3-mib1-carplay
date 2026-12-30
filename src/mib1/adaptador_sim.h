/* SPDX-License-Identifier: GPL-3.0-or-later
 * Adaptador Carlinkit de mentira: habla el mismo protocolo que el real, pero dentro del programa.
 * Ensena un menu inventado de 8 botones (tools/media/gen_sim.py) y contesta a la ruleta: girar
 * mueve la seleccion, pulsar entra y vuelve, BACK o MENU vuelven. Sirve para probar en la MMI toda la cadena
 * (ruleta -> orden -> mensaje -> H.264 -> chip -> pantalla) sin tener el aparato. */
#ifndef ADAPTADOR_SIM_H
#define ADAPTADOR_SIM_H
#include "../carlink/ckl_session.h"
typedef struct sim_adaptador sim_adaptador;
sim_adaptador *sim_abre(const char *fichero, const char **error);
void sim_transporte(sim_adaptador *s, ckl_transport *t);
void sim_cierra(sim_adaptador *s);
/* ordenes de manejo (100..200) recibidas; el mensaje de video lleva en "unknown" el numero de la
 * que cambio la imagen, y asi se mide cuanto tarda un giro en verse */
#endif
