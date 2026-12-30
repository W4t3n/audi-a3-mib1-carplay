/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - TCP y UDP para el receptor AirPlay, sobre lwIP sin hilos (API raw).
 * Todo corre en el bucle principal. Dentro de un aviso NO se cierra nada de golpe: red_cierra
 * solo lo apunta y red_atiende() (una vez por vuelta) lo hace. */
#ifndef MIB1_RED_H
#define MIB1_RED_H

typedef struct red_tcp red_tcp;          /* una conexion */
typedef struct red_oye red_oye;          /* un puerto TCP que escucha */
typedef struct red_udp red_udp;
typedef struct { unsigned char ip[32]; unsigned short puerto; } red_dir;      /* ip: opaca */

typedef struct {
    void (*datos)(void *u, const unsigned char *d, unsigned n);
    void (*fin)(void *u);                /* se ha cerrado (la otra parte o por error); despues c ya no vale */
} red_cb;

red_oye *red_escucha(unsigned short puerto, unsigned short *real, void (*llega)(void *u, red_tcp *c), void *u);
void     red_no_escucha(red_oye *o);
void     red_pon(red_tcp *c, const red_cb *cb, void *u);
int      red_manda(red_tcp *c, const unsigned char *d, unsigned n);           /* 0 = en cola */
void     red_cierra(red_tcp *c);         /* no vuelve a avisar */
void     red_quien(const red_tcp *c, red_dir *d);

red_udp *red_udp_abre(unsigned short *real, void (*datos)(void *u, const unsigned char *d, unsigned n, const red_dir *de), void *u);
void     red_udp_manda(red_udp *s, const unsigned char *d, unsigned n, const red_dir *a);
void     red_udp_cierra(red_udp *s);

void     red_atiende(void);              /* cierra lo pendiente y reintenta lo que no cabia */
#endif
