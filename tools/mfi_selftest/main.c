/* SPDX-License-Identifier: GPL-3.0-or-later */
/* mfi_selftest - comprueba una identidad MFi (certificate.p7b + identity.pk8):
 * la carga, firma un digest de prueba con ECDSA P-256, verifica la firma contra
 * la clave publica del certificado y ensena la firma. No imprime la clave privada.
 *
 * Uso normal (PC o consola):
 *   mfi_selftest <certificate.p7b> <identity.pk8> [digest_hex_64]
 *
 * Uso desde prueba.sh de la MMI (el programa recibe la carpeta de salida y el
 * limite de segundos como primeros argumentos y escribe <carpeta>/mfi_selftest.txt):
 *   mfi_selftest <carpeta_salida> <segundos> <certificate.p7b> <identity.pk8> [digest_hex_64]
 */
#include "mfi_identity.h"
#include "mfi_sha256.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static FILE *g_out;

static void msg(const char *fmt, ...)
{
    char buf[600];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    printf("%s", buf);
    if (g_out) {
        fprintf(g_out, "%s", buf);
        fflush(g_out);
    }
}

static int hex2bin(const char *s, uint8_t *out, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        int hi, lo;
        char a = s[i * 2], b = s[i * 2 + 1];
        if (a >= '0' && a <= '9') hi = a - '0';
        else if (a >= 'a' && a <= 'f') hi = a - 'a' + 10;
        else if (a >= 'A' && a <= 'F') hi = a - 'A' + 10;
        else return 0;
        if (b >= '0' && b <= '9') lo = b - '0';
        else if (b >= 'a' && b <= 'f') lo = b - 'a' + 10;
        else if (b >= 'A' && b <= 'F') lo = b - 'A' + 10;
        else return 0;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return s[n * 2] == '\0';
}

static void print_hex(const char *label, const uint8_t *p, size_t n)
{
    char line[200];
    size_t i, pos = 0;
    int w = snprintf(line, sizeof line, "%s", label);
    if (w > 0 && (size_t)w < sizeof line) pos = (size_t)w;
    for (i = 0; i < n && pos + 3 < sizeof line; i++) {
        snprintf(line + pos, sizeof line - pos, "%02x", p[i]);
        pos += 2;
    }
    if (pos + 2 < sizeof line) {
        line[pos++] = '\n';
        line[pos] = '\0';
    }
    msg("%s", line);
}

static int solo_digitos(const char *s)
{
    if (!s || !*s) return 0;
    while (*s) {
        if (*s < '0' || *s > '9') return 0;
        s++;
    }
    return 1;
}

static void uso(const char *prog)
{
    msg("uso: %s <certificate.p7b> <identity.pk8> [digest_hex_64]\n", prog);
    msg("     %s <carpeta_salida> <segundos> <certificate.p7b> <identity.pk8> [digest_hex_64]\n", prog);
}

int main(int argc, char **argv)
{
    mfi_identity id;
    uint8_t digest[32], sig[64], sig2[64], sig_bad[64], digest_bad[32], fp[32], ai[32];
    const char *cert_path, *key_path, *digest_hex = 0;
    char err[200], ruta[400];
    const uint8_t msg_prueba[] = "mib1-carplay MFi selftest";
    int ok;

    if (argc >= 5 && solo_digitos(argv[2])) {
        /* Llamada de prueba.sh: <salida> <segundos> <cert> <clave> [digest] */
        if (argc > 6) {
            uso(argv[0]);
            return 2;
        }
        snprintf(ruta, sizeof ruta, "%s/mfi_selftest.txt", argv[1]);
        g_out = fopen(ruta, "w");
        cert_path = argv[3];
        key_path = argv[4];
        if (argc == 6) digest_hex = argv[5];
    } else {
        if (argc < 3 || argc > 4) {
            uso(argv[0]);
            return 2;
        }
        cert_path = argv[1];
        key_path = argv[2];
        if (argc == 4) digest_hex = argv[3];
    }

    if (digest_hex) {
        if (!hex2bin(digest_hex, digest, sizeof digest)) {
            msg("ERROR: el digest debe ser exactamente 64 caracteres hexadecimales\n");
            if (g_out) fclose(g_out);
            return 2;
        }
    } else {
        mfi_sha256(msg_prueba, sizeof msg_prueba - 1, digest);
    }

    memset(&id, 0, sizeof id);
    if (!mfi_identity_load(&id, cert_path, key_path, err, sizeof err)) {
        msg("ERROR: %s\n", err);
        mfi_identity_wipe(&id);
        if (g_out) fclose(g_out);
        return 1;
    }
    msg("Identidad cargada: certificado %lu bytes, clave EC P-256\n",
        (unsigned long)id.cert_len);
    mfi_sha256(id.pub, sizeof id.pub, fp);
    print_hex("Huella de la clave publica (SHA-256, 8 bytes): ", fp, 8);

    print_hex("Digest a firmar: ", digest, sizeof digest);
    ok = mfi_identity_sign_digest(&id, digest, sig);
    if (!ok) {
        msg("ERROR: la firma ha fallado\n");
        goto fail;
    }
    print_hex("Firma (r||s):     ", sig, sizeof sig);

    if (!mfi_identity_verify_digest(&id, digest, sig)) {
        msg("ERROR: la firma NO verifica con la clave del certificado (clave y certificado no casan)\n");
        goto fail;
    }
    msg("Firma verificada contra la clave publica del certificado: OK\n");

    if (!mfi_identity_sign_digest(&id, digest, sig2) || memcmp(sig, sig2, sizeof sig) != 0) {
        msg("ERROR: la firma no es determinista (dos firmas distintas)\n");
        goto fail;
    }
    msg("Firma determinista (misma entrada -> misma firma): OK\n");

    memcpy(digest_bad, digest, sizeof digest_bad);
    digest_bad[0] ^= 0x01;
    if (mfi_identity_verify_digest(&id, digest_bad, sig)) {
        msg("ERROR: una firma valida para otro digest\n");
        goto fail;
    }
    memcpy(sig_bad, sig, sizeof sig_bad);
    sig_bad[63] ^= 0x01;
    if (mfi_identity_verify_digest(&id, digest, sig_bad)) {
        msg("ERROR: una firma manipulada verifica\n");
        goto fail;
    }
    msg("Pruebas negativas (digest/firma manipulados): OK\n");

    /* Digest de auth-setup de AirPlay con dos claves de ejemplo */
    memset(ai, 0x11, sizeof ai);
    {
        uint8_t peer[32];
        memset(peer, 0x22, sizeof peer);
        mfi_airplay_auth_digest(ai, peer, digest_bad);
        print_hex("Digest auth-setup (ejemplo 0x11..||0x22..): ", digest_bad, 32);
    }

    msg("RESULTADO: TODO OK\n");
    mfi_identity_wipe(&id);
    if (g_out) fclose(g_out);
    return 0;

fail:
    mfi_identity_wipe(&id);
    if (g_out) fclose(g_out);
    return 1;
}
