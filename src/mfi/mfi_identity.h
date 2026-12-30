/* SPDX-License-Identifier: GPL-3.0-or-later */
/* mib1-carplay - identidad MFi en software (certificado del usuario + clave EC P-256).
 *
 * La identidad son dos ficheros que nunca deben ir al repositorio:
 *   certificate.p7b  certificado de accesorio PKCS#7 (DER)
 *   identity.pk8     clave privada PKCS#8 (DER), EC P-256 (prime256v1)
 *
 * Con ellos se firman los retos del iPhone igual que lo haría el chip MFi:
 *   - iAP2:       firma directa del reto de 32 bytes (0xAA02) -> r||s (0xAA03)
 *   - AirPlay:    firma de SHA-256(pub_local || pub_iphone) en auth-setup
 */
#ifndef MIB1_MFI_IDENTITY_H
#define MIB1_MFI_IDENTITY_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MFI_CERT_MAX 4096

typedef struct {
    uint8_t cert[MFI_CERT_MAX];   /* p7b tal cual se envía al iPhone (0xAA01) */
    size_t cert_len;
    uint8_t key[32];              /* escalar privado big-endian (secreto) */
    uint8_t pub[64];              /* punto público X||Y sin el 0x04, sacado del certificado */
} mfi_identity;

/* Parseo de bajo nivel (útil para pruebas). Devuelven 1 si todo está bien; 0 y el motivo en err. */
int mfi_parse_pkcs8(const uint8_t *der, size_t len, uint8_t out_key[32], char *err, size_t err_len);
int mfi_parse_p7b_pubkey(const uint8_t *der, size_t len, uint8_t out_pub[64], char *err, size_t err_len);

/* Carga la identidad desde los ficheros. Devuelve 1 si todo está bien. */
int mfi_identity_load(mfi_identity *out, const char *cert_path, const char *key_path,
                      char *err, size_t err_len);

/* Igual, pero desde memoria (p. ej. la identidad que se lleva en la SD). */
int mfi_identity_parse(const uint8_t *cert_der, size_t cert_len,
                       const uint8_t *pkcs8_der, size_t pkcs8_len,
                       mfi_identity *out, char *err, size_t err_len);

/* Borra la clave privada de la estructura. */
void mfi_identity_wipe(mfi_identity *id);

/* Firma un digest SHA-256 de 32 bytes (ECDSA P-256, determinista RFC 6979).
 * Devuelve 1 y escribe 64 bytes: r (32, big-endian) || s (32, big-endian). */
int mfi_identity_sign_digest(const mfi_identity *id, const uint8_t digest[32],
                             uint8_t signature[64]);

/* Comprueba una firma contra la clave pública del certificado. Devuelve 1 si es válida. */
int mfi_identity_verify_digest(const mfi_identity *id, const uint8_t digest[32],
                               const uint8_t signature[64]);

/* Digest que firma auth-setup de AirPlay (chip 3.0 / P-256):
 * SHA-256(nuestra clave pública X25519 efímera || la del iPhone). */
void mfi_airplay_auth_digest(const uint8_t our_pub[32], const uint8_t peer_pub[32],
                             uint8_t digest[32]);

#ifdef __cplusplus
}
#endif

#endif
