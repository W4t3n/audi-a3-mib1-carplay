/* SPDX-License-Identifier: GPL-3.0-only
 * Criptografia de AirPlay. De nbt-android-auto (cp_crypto.h, Copyright (C) 2026 Valentin Radu), adaptada a
 * mib1-carplay: el azar lo pone quien llama; ChaCha20-Poly1305 y HKDF con Monocypher (asi no cambia Mbed TLS). */
#ifndef AP_CRIPTO_H
#define AP_CRIPTO_H
extern void (*ap_azar)(unsigned char *d, unsigned n);
void hkdf512(const unsigned char *ikm, unsigned n, const char *sal, const char *info, unsigned char *out, unsigned outn);
void aead_seal(const unsigned char key[32], const unsigned char nonce[12], const unsigned char *aad, unsigned aadn, const unsigned char *in, unsigned n, unsigned char *out);
int  aead_open(const unsigned char key[32], const unsigned char nonce[12], const unsigned char *aad, unsigned aadn, const unsigned char *in, unsigned n, unsigned char *out);
void nonce_label(unsigned char nonce[12], const char *label);
void nonce_counter(unsigned char nonce[12], unsigned long long c);
void sha1_2(unsigned char out[20], const void *a, unsigned an, const void *b, unsigned bn);
int  aes128_ctr(const unsigned char key[16], const unsigned char iv[16], const unsigned char *in, unsigned n, unsigned char *out);
struct srp { unsigned char salt[16], B[384], b[32], v[384]; char user[32]; };
int  srp_start(struct srp *s, const char *user, const char *password);
int  srp_verify(struct srp *s, const unsigned char *A, unsigned An, const unsigned char *M1, unsigned M1n, unsigned char K[64], unsigned char M2[64]);
#endif
