/* SPDX-License-Identifier: GPL-3.0-or-later
 * Protocolo con el que un iPhone manda su pantalla por el cable (el que usa QuickTime en un Mac).
 * Portable y sin dependencias: recibe los bytes del canal USB y contesta por una funcion.
 *
 * Conversacion:  PING <-> PING;  SYNC CWPA -> HPD1 (tamano que queremos) + RPLY;
 *   SYNC CVRP -> NEED + RPLY;  SYNC CLOK/TIME/AFMT/SKEW/OG/STOP -> RPLY;
 *   ASYN FEED = una imagen H.264. Cada NEED es el permiso para mandar otra: retrasarlo frena al movil
 *   sin perder imagenes. No se pide el sonido (HPA1): se queda en el movil o en el Bluetooth.
 *
 * Escrito desde cero a partir de la documentacion de danielpaulus/quicktime_video_hack (MIT) y de las
 * medidas publicadas en RayrenSX/iPhoneMirror (iPhone18,3 con iOS 26 y 27). */
#ifndef QT_PROTO_H
#define QT_PROTO_H
#include <stdint.h>

typedef struct {
    unsigned ancho, alto;            /* lo que dice el movil */
    unsigned an_cod, al_cod;         /* lo que dice el H.264: con relleno a multiplos de 16 */
    unsigned rec_izq, rec_arr;       /* recorte por la izquierda y por arriba */
    unsigned an_vis, al_vis;         /* parte visible */
    unsigned perfil, nivel, refs, cabac, croma, entrelazado;
    unsigned rango_completo, matriz; /* color: Y de 0 a 255; matriz 1 = BT.709, 5/6 = BT.601, 2 = no lo dice */
    unsigned espera_orden;           /* 1 si no avisa de que las imagenes van en orden (el chip se guardaria varias) */
    char codec[5];                   /* "avc1", "hvc1"... */
    int vale;                        /* 1 si hay SPS y PPS de H.264 y se entienden */
} qt_formato;

typedef struct {
    const uint8_t *h264; unsigned len;   /* Annex-B; las imagenes completas llevan SPS y PPS delante */
    int clave;                           /* imagen completa (IDR) */
    int giro;                            /* grados en sentido horario para verla derecha; -1 si no lo dice */
} qt_imagen;

typedef struct {
    void *u;
    int  (*envia)(void *u, const uint8_t *d, unsigned n);       /* 0 = bien */
    uint64_t (*reloj_ns)(void *u);
    void (*formato)(void *u, const qt_formato *f);
    void (*imagen)(void *u, const qt_imagen *i);
    void (*nota)(void *u, const char *que, const uint8_t *trama, unsigned n);   /* puede ser NULL */
} qt_cb;

typedef enum { QT_ESPERA_PING, QT_ESPERA_RELOJ, QT_NEGOCIA, QT_VIDEO, QT_PARANDO, QT_PARADO, QT_MAL } qt_estado;

typedef struct {
    qt_cb cb;
    unsigned pide_ancho, pide_alto; int demo;   /* demo: la hora y la bateria salen inventadas (Valeria) */
    int sps_tal_cual;                           /* 1: no tocar el SPS */
    qt_estado estado;
    const char *error;
    uint8_t *buf; unsigned cap, n;              /* trama a medio llegar */
    uint8_t *img; unsigned cimg;                /* imagen ya convertida */
    uint8_t csd[512]; unsigned ncsd, tam_nal;
    qt_formato fmt;
    uint64_t reloj_video, t0;
    int hay_video;
    unsigned tramas, imagenes, claves, pedidas, sonidos, raras;
    int perdido; unsigned tirados, saltos;      /* ha llegado algo sin sentido: bytes tirados y cuantas veces */
} qt_sesion;

void qt_inicia(qt_sesion *s, const qt_cb *cb, unsigned ancho, unsigned alto, int demo);
void qt_libera(qt_sesion *s);
int  qt_recibe(qt_sesion *s, const uint8_t *d, unsigned n);     /* 0 bien, -1 dejarlo (s->error) */
int  qt_pide(qt_sesion *s);                                     /* permiso para otra imagen */
int  qt_ping(qt_sesion *s);                                     /* por si el movil espera que empecemos nosotros */
int  qt_para(qt_sesion *s);
int  qt_lee_sps(const uint8_t *nal, unsigned n, qt_formato *f); /* 1 si se entiende */
/* copia el SPS avisando de que las imagenes van en orden y con un nivel acorde al tamano: el iPhone
 * declara nivel 5.1 y no dice nada del orden, y un chip antiguo se guardaria hasta 16 imagenes antes
 * de soltar la primera. Devuelve la longitud, o 0 si no hay nada que arreglar o no se puede */
unsigned qt_arregla_sps(const uint8_t *nal, unsigned n, uint8_t *d, unsigned cap);
const char *qt_nombre_estado(qt_estado e);
#endif
