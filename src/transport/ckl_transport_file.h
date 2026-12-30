/* SPDX-License-Identifier: GPL-3.0-or-later
 * Transporte de fichero: reproduce una captura de lo que el adaptador manda al
 * host (bytes en bruto) y descarta lo que se escribe. Sirve para probar la
 * cadena de vídeo/audio sin adaptador, en PC o en la MMI (desde la SD). */
#ifndef CKL_TRANSPORT_FILE_H
#define CKL_TRANSPORT_FILE_H

#include <stdio.h>
#include "../carlink/ckl_session.h"

typedef struct {
    FILE *in;
    FILE *tx_log; /* opcional: guarda lo que el host enviaría */
    int eof;
} ckl_file_transport;

int  ckl_file_open(ckl_file_transport *f, const char *capture, const char *tx_log);
void ckl_file_transport_bind(ckl_file_transport *f, ckl_transport *t);
void ckl_file_close(ckl_file_transport *f);

#endif
