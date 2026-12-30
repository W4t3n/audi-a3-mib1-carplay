/* SPDX-License-Identifier: GPL-3.0-only
 * mib1-carplay - receptor AirPlay de CarPlay por cable (N7), sin hilos, sobre red.h. Ver airplay.c. */
#ifndef MIB1_AIRPLAY_H
#define MIB1_AIRPLAY_H

typedef struct {
    int ancho, alto, fps, ancho_mm, alto_mm;
    const char *device_id;                                  /* "aa:bb:cc:dd:ee:ff" */
    const char *fichero;                                    /* identidad y moviles emparejados (secreto: solo en la SD) */
    const unsigned char *cert; unsigned cert_n;             /* certificado MFi (p7b) */
    int  (*firma)(const unsigned char nuestra[32], const unsigned char suya[32], unsigned char sig[64]);   /* 1 = bien */
    void (*azar)(unsigned char *d, unsigned n);
    void (*log)(const char *linea);
    long long (*ms)(void);                                  /* reloj que no salta */
    void (*video)(const unsigned char *h264, unsigned n, int clave);      /* una imagen en Annex B */
    int sin_sonido;                                         /* 1: decirle al iPhone que no tocamos sonido */
    int clave_quieta;                                       /* 1: pedir una imagen completa cada 3 s con la pantalla quieta */
} ap_cfg;

int  ap_identidad(const ap_cfg *c);                         /* carga o crea la identidad. 0 = bien */
const char *ap_publica_hex(void);                           /* la clave que va en CarPlayStartSession */
int  ap_escucha(unsigned short puerto);                     /* 0 = bien */
void ap_atiende(void);                                      /* una vez por vuelta del bucle */
void ap_acaba(void);                                        /* cierra todo */

enum { AP_NADA, AP_CONECTA, AP_INFO, AP_EMPAREJADO, AP_VERIFICADO, AP_MFI, AP_SESION, AP_PANTALLA, AP_VIDEO };
int  ap_fase(void);                                         /* hasta donde se ha llegado */
const char *ap_fase_texto(int fase);
unsigned ap_imagenes(void);
void ap_pide_clave(void);                                   /* forceKeyFrame */
void ap_hid(unsigned uid, const unsigned char *informe, unsigned n);
#define AP_HID_RULETA 0x2a2a2a2bu
#define AP_HID_MEDIOS 0x2a2a2a2cu
#endif
