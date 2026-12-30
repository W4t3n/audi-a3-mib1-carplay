/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - enlace CDC-NCM del iPhone sobre lwIP (modo NO_SYS, sin hilos).
 * Hechos del formato NTB16 tomados de la referencia GPL jayjay3071/nbt-android-auto
 * (cp_ncm.c, Copyright Valentin Radu); implementación propia para NO_SYS. */
#ifndef MIB1_NCM_H
#define MIB1_NCM_H

/* escribe un bloque NTB entero al pipe bulk OUT de NCM; 0 = bien */
typedef int (*ncm_send_fn)(void *ctx, const unsigned char *data, unsigned n);

/* Levanta el interfaz de red con la MAC dada e IPv6 link-local. 0 = ok. */
int ncm_start(const unsigned char mac[6], ncm_send_fn send, void *ctx);

/* bytes recibidos del pipe bulk IN (uno o más bloques NTB16): los trocea en tramas */
void ncm_input(const unsigned char *data, unsigned n);

const char *ncm_address(void);                 /* "fe80::..." en minúsculas */
void ncm_counts(unsigned long long *in, unsigned long long *out);

#endif
