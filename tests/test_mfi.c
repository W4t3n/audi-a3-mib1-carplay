/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Pruebas de la identidad MFi: SHA-256, parseo PKCS#8 y PKCS#7, firma y verificación. */
#include "mfi_identity.h"
#include "mfi_sha256.h"

#include <stdio.h>
#include <string.h>

static int fallos;

#define CHECK(cond, msg) do { \
    if (cond) { printf("  ok: %s\n", msg); } \
    else { printf("  FALLO: %s (linea %d)\n", msg, __LINE__); fallos++; } \
} while (0)

/* --------------------------- mini constructor DER --------------------------- */

typedef struct {
    uint8_t b[2048];
    size_t n;
} derbuf;

static void b_put(derbuf *d, const void *p, size_t n)
{
    if (d->n + n > sizeof d->b) {
        fprintf(stderr, "derbuf desbordado\n");
        return;
    }
    memcpy(d->b + d->n, p, n);
    d->n += n;
}

/* Añade un TLV con contenido crudo. */
static void b_tlv(derbuf *d, uint8_t tag, const void *val, size_t len)
{
    uint8_t h[4];
    size_t hn;
    h[0] = tag;
    if (len < 0x80) {
        h[1] = (uint8_t)len;
        hn = 2;
    } else if (len < 0x100) {
        h[1] = 0x81;
        h[2] = (uint8_t)len;
        hn = 3;
    } else {
        h[1] = 0x82;
        h[2] = (uint8_t)(len >> 8);
        h[3] = (uint8_t)len;
        hn = 4;
    }
    b_put(d, h, hn);
    b_put(d, val, len);
}

static void b_oid(derbuf *d, const uint8_t *oid, size_t len)
{
    b_tlv(d, 0x06, oid, len);
}

/* TLV construido cuyo contenido es otro derbuf. */
static void b_nest(derbuf *d, uint8_t tag, const derbuf *content)
{
    b_tlv(d, tag, content->b, content->n);
}

/* --------------------------- vectores de prueba --------------------------- */

static const uint8_t OID_EC[] = {0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01};
static const uint8_t OID_P256[] = {0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07};
static const uint8_t OID_P384[] = {0x2b, 0x81, 0x04, 0x00, 0x22};
static const uint8_t OID_SIGNED_DATA[] = {
    0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x07, 0x02};
static const uint8_t OID_DATA[] = {0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x07, 0x01};
static const uint8_t OID_SHA256_ECDSA[] = {0x2a, 0x86, 0x48, 0xce, 0x3d, 0x04, 0x03, 0x02};

/* Clave privada de prueba (inventada, no vale para nada): d = 010203...1f20.
 * Su clave publica se calculo de forma independiente con Python (P-256).
 * No se usa d=1 porque uECC_verify de micro-ecc 1.1 no sabe verificar cuando
 * la clave publica coincide con el generador G (caso degenerado de Shamir). */
static const uint8_t TEST_D[32] = {
    0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10,
    0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20
};
static const uint8_t TEST_PUB[64] = {
    0x51, 0x5c, 0x3d, 0x6e, 0xb9, 0xe3, 0x96, 0xb9, 0x04, 0xd3, 0xfe, 0xca, 0x7f, 0x54, 0xfd, 0xcd,
    0x0c, 0xc1, 0xe9, 0x97, 0xbf, 0x37, 0x5d, 0xca, 0x51, 0x5a, 0xd0, 0xa6, 0xc3, 0xb4, 0x03, 0x5f,
    0x45, 0x36, 0xbe, 0x3a, 0x50, 0xf3, 0x18, 0xfb, 0xf9, 0xa5, 0x47, 0x59, 0x02, 0xa2, 0x21, 0x50,
    0x2b, 0xef, 0x0d, 0x57, 0xe0, 0x8c, 0x53, 0xb2, 0xcc, 0x0a, 0x56, 0xf1, 0x7d, 0x9f, 0x93, 0x54
};

static size_t build_pkcs8(uint8_t *out, const uint8_t d[32], int curve_p384)
{
    derbuf alg, ver, key, ecbody, ec, pk8;
    const uint8_t one = 1;

    memset(&alg, 0, sizeof alg);
    b_oid(&alg, OID_EC, sizeof OID_EC);
    b_oid(&alg, curve_p384 ? OID_P384 : OID_P256, curve_p384 ? sizeof OID_P384 : sizeof OID_P256);

    memset(&ver, 0, sizeof ver);
    b_tlv(&ver, 0x02, &one, 1);

    memset(&key, 0, sizeof key);
    b_tlv(&key, 0x04, d, 32);

    /* ECPrivateKey ::= SEQUENCE { version INTEGER, privateKey OCTET STRING } */
    memset(&ecbody, 0, sizeof ecbody);
    b_put(&ecbody, ver.b, ver.n);
    b_put(&ecbody, key.b, key.n);
    memset(&ec, 0, sizeof ec);
    b_nest(&ec, 0x30, &ecbody);

    memset(&pk8, 0, sizeof pk8);
    b_put(&pk8, ver.b, ver.n);
    b_nest(&pk8, 0x30, &alg);
    b_tlv(&pk8, 0x04, ec.b, ec.n);

    memset(out, 0, 512);
    {
        derbuf top;
        memset(&top, 0, sizeof top);
        b_nest(&top, 0x30, &pk8);
        memcpy(out, top.b, top.n);
        return top.n;
    }
}

/* PKCS#7 SignedData mínimo con un certificado cuyo SPKI lleva la clave G. */
static size_t build_p7b(uint8_t *out, const uint8_t pub64[64])
{
    derbuf alg, bits, spki, ver, serial, alg_sha, vacio, tbs, tbs_body, cert, certs;
    derbuf sd, sd_body, a0, ci, ci_body, oid_sd;
    uint8_t bitraw[66];
    const uint8_t one = 1, two = 2;

    /* AlgorithmIdentifier de SPKI: SEQUENCE { OID EC, OID P-256 } */
    memset(&alg, 0, sizeof alg);
    b_oid(&alg, OID_EC, sizeof OID_EC);
    b_oid(&alg, OID_P256, sizeof OID_P256);

    /* BIT STRING: 00 || 04 || X || Y */
    bitraw[0] = 0;
    bitraw[1] = 0x04;
    memcpy(bitraw + 2, pub64, 64);
    memset(&bits, 0, sizeof bits);
    b_tlv(&bits, 0x03, bitraw, sizeof bitraw);

    {
        derbuf alg_seq, spki_body;
        memset(&alg_seq, 0, sizeof alg_seq);
        b_nest(&alg_seq, 0x30, &alg);
        memset(&spki_body, 0, sizeof spki_body);
        b_put(&spki_body, alg_seq.b, alg_seq.n);
        b_put(&spki_body, bits.b, bits.n);
        memset(&spki, 0, sizeof spki);
        b_nest(&spki, 0x30, &spki_body);
    }

    /* tbsCertificate */
    memset(&ver, 0, sizeof ver);
    b_tlv(&ver, 0x02, &two, 1);
    memset(&a0, 0, sizeof a0);
    b_nest(&a0, 0xa0, &ver);           /* [0] EXPLICIT version v3 */

    memset(&serial, 0, sizeof serial);
    b_tlv(&serial, 0x02, &one, 1);

    memset(&alg_sha, 0, sizeof alg_sha);
    b_oid(&alg_sha, OID_SHA256_ECDSA, sizeof OID_SHA256_ECDSA);
    memset(&vacio, 0, sizeof vacio);

    memset(&tbs_body, 0, sizeof tbs_body);
    b_put(&tbs_body, a0.b, a0.n);
    b_put(&tbs_body, serial.b, serial.n);
    b_nest(&tbs_body, 0x30, &alg_sha);   /* signature */
    b_nest(&tbs_body, 0x30, &vacio);     /* issuer (vacío, no se valida) */
    b_nest(&tbs_body, 0x30, &vacio);     /* validity */
    b_nest(&tbs_body, 0x30, &vacio);     /* subject */
    b_put(&tbs_body, spki.b, spki.n);

    memset(&tbs, 0, sizeof tbs);
    b_nest(&tbs, 0x30, &tbs_body);

    /* Certificate = SEQUENCE { tbs, signatureAlgorithm, signatureValue } */
    memset(&cert, 0, sizeof cert);
    b_put(&cert, tbs.b, tbs.n);
    b_nest(&cert, 0x30, &alg_sha);
    b_put(&cert, bits.b, bits.n);
    {
        derbuf certseq;
        memset(&certseq, 0, sizeof certseq);
        b_nest(&certseq, 0x30, &cert);
        memset(&certs, 0, sizeof certs);
        b_nest(&certs, 0xa0, &certseq);   /* [0] IMPLICIT certificates */
    }

    /* SignedData */
    memset(&sd_body, 0, sizeof sd_body);
    b_tlv(&sd_body, 0x02, &one, 1);       /* version */
    {
        derbuf set_vacio, encap, oid_data_der;
        memset(&set_vacio, 0, sizeof set_vacio);
        b_nest(&set_vacio, 0x31, &vacio);
        b_put(&sd_body, set_vacio.b, set_vacio.n);

        memset(&oid_data_der, 0, sizeof oid_data_der);
        b_oid(&oid_data_der, OID_DATA, sizeof OID_DATA);
        memset(&encap, 0, sizeof encap);
        b_nest(&encap, 0x30, &oid_data_der);
        b_put(&sd_body, encap.b, encap.n);
    }
    b_put(&sd_body, certs.b, certs.n);
    memset(&sd, 0, sizeof sd);
    b_nest(&sd, 0x30, &sd_body);

    memset(&a0, 0, sizeof a0);
    b_nest(&a0, 0xa0, &sd);

    memset(&oid_sd, 0, sizeof oid_sd);
    b_oid(&oid_sd, OID_SIGNED_DATA, sizeof OID_SIGNED_DATA);
    memset(&ci_body, 0, sizeof ci_body);
    b_put(&ci_body, oid_sd.b, oid_sd.n);
    b_put(&ci_body, a0.b, a0.n);
    memset(&ci, 0, sizeof ci);
    b_nest(&ci, 0x30, &ci_body);

    memcpy(out, ci.b, ci.n);
    return ci.n;
}

/* --------------------------- pruebas --------------------------- */

static void test_sha256(void)
{
    static const uint8_t vacio_esp[32] = {
        0xe3, 0xb0, 0xc4, 0x42, 0x98, 0xfc, 0x1c, 0x14, 0x9a, 0xfb, 0xf4, 0xc8, 0x99, 0x6f, 0xb9, 0x24,
        0x27, 0xae, 0x41, 0xe4, 0x64, 0x9b, 0x93, 0x4c, 0xa4, 0x95, 0x99, 0x1b, 0x78, 0x52, 0xb8, 0x55};
    static const uint8_t abc_esp[32] = {
        0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea, 0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
        0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c, 0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad};
    static const char *dos = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    static const uint8_t dos_esp[32] = {
        0x24, 0x8d, 0x6a, 0x61, 0xd2, 0x06, 0x38, 0xb8, 0xe5, 0xc0, 0x26, 0x93, 0x0c, 0x3e, 0x60, 0x39,
        0xa3, 0x3c, 0xe4, 0x59, 0x64, 0xff, 0x21, 0x67, 0xf6, 0xec, 0xed, 0xd4, 0x19, 0xdb, 0x06, 0xc1};
    uint8_t out[32], out2[32];
    mfi_sha256_ctx ctx;

    printf("SHA-256\n");
    mfi_sha256((const uint8_t *)"", 0, out);
    CHECK(memcmp(out, vacio_esp, 32) == 0, "SHA-256(\"\")");
    mfi_sha256((const uint8_t *)"abc", 3, out);
    CHECK(memcmp(out, abc_esp, 32) == 0, "SHA-256(\"abc\")");
    mfi_sha256((const uint8_t *)dos, strlen(dos), out);
    CHECK(memcmp(out, dos_esp, 32) == 0, "SHA-256(vector de 56 bytes)");

    mfi_sha256_init(&ctx);
    mfi_sha256_update(&ctx, (const uint8_t *)dos, 1);
    mfi_sha256_update(&ctx, (const uint8_t *)dos + 1, 10);
    mfi_sha256_update(&ctx, (const uint8_t *)dos + 11, strlen(dos) - 11);
    mfi_sha256_final(&ctx, out2);
    CHECK(memcmp(out, out2, 32) == 0, "SHA-256 incremental = de una vez");
}

static void test_pkcs8(void)
{
    uint8_t der[512], key[32];
    char err[160];
    size_t n;
    int ok;

    printf("PKCS#8\n");
    n = build_pkcs8(der, TEST_D, 0);
    err[0] = '\0';
    ok = mfi_parse_pkcs8(der, n, key, err, sizeof err);
    if (!ok)
        printf("    motivo pkcs8: %s\n", err);
    CHECK(ok && memcmp(key, TEST_D, 32) == 0, "clave valida P-256 (d fijo de prueba)");
    CHECK(!mfi_parse_pkcs8(der, n - 1, key, err, sizeof err), "truncada se rechaza");
    n = build_pkcs8(der, TEST_D, 1);
    ok = mfi_parse_pkcs8(der, n, key, err, sizeof err);
    CHECK(!ok, "curva P-384 se rechaza");
    {
        uint8_t cero[32];
        memset(cero, 0, sizeof cero);
        n = build_pkcs8(der, cero, 0);
        CHECK(!mfi_parse_pkcs8(der, n, key, err, sizeof err), "clave cero se rechaza");
    }
}

static void test_p7b(void)
{
    uint8_t p7b[2048], pub[64];
    char err[160];
    size_t n;

    printf("PKCS#7\n");
    n = build_p7b(p7b, TEST_PUB);
    err[0] = '\0';
    {
        int okp = mfi_parse_p7b_pubkey(p7b, n, pub, err, sizeof err);
        if (!okp)
            printf("    motivo p7b: %s\n", err);
        CHECK(okp, "p7b sintetico valido");
    }
    CHECK(memcmp(pub, TEST_PUB, 64) == 0, "clave publica extraida = TEST_PUB");
    CHECK(!mfi_parse_p7b_pubkey(p7b, n - 1, pub, err, sizeof err), "p7b truncado se rechaza");
    p7b[0] = 0x31;
    CHECK(!mfi_parse_p7b_pubkey(p7b, n, pub, err, sizeof err), "p7b con etiqueta mala se rechaza");
}

static void test_identidad_y_firma(void)
{
    uint8_t pk8[512], p7b[2048], digest[32], sig[64], sig2[64], malo[32], air[32], air_esp[32];
    mfi_identity id;
    char err[160];
    size_t npk, np7;
    uint8_t cat[64];

    printf("Identidad y firma\n");
    npk = build_pkcs8(pk8, TEST_D, 0);
    np7 = build_p7b(p7b, TEST_PUB);
    memset(&id, 0, sizeof id);
    err[0] = '\0';
    {
        int oki = mfi_identity_parse(p7b, np7, pk8, npk, &id, err, sizeof err);
        if (!oki)
            printf("    motivo identidad: %s\n", err);
        CHECK(oki, "identidad completa se carga");
    }
    CHECK(id.cert_len == np7 && memcmp(id.cert, p7b, np7) == 0, "certificado p7b guardado tal cual");

    memset(digest, 0x5a, sizeof digest);
    CHECK(mfi_identity_sign_digest(&id, digest, sig), "firma de un digest de 32 bytes");
    CHECK(mfi_identity_verify_digest(&id, digest, sig), "la firma verifica contra la publica del certificado");
    CHECK(mfi_identity_sign_digest(&id, digest, sig2) && memcmp(sig, sig2, 64) == 0,
          "firma determinista");

    memcpy(malo, digest, 32);
    malo[31] ^= 0x80;
    CHECK(!mfi_identity_verify_digest(&id, malo, sig), "otro digest no verifica");
    memcpy(sig2, sig, 64);
    sig2[0] ^= 0x01;
    CHECK(!mfi_identity_verify_digest(&id, digest, sig2), "firma manipulada no verifica");

    memset(cat, 0x11, 32);
    memset(cat + 32, 0x22, 32);
    mfi_sha256(cat, 64, air_esp);
    mfi_airplay_auth_digest(cat, cat + 32, air);
    CHECK(memcmp(air, air_esp, 32) == 0, "digest auth-setup = SHA-256(pub_local || pub_phone)");

    mfi_identity_wipe(&id);
    CHECK(id.cert_len == 0 && id.key[0] == 0 && id.pub[0] == 0, "wipe borra la identidad");
}

int main(void)
{
    test_sha256();
    test_pkcs8();
    test_p7b();
    test_identidad_y_firma();
    printf(fallos ? "\n%d FALLOS\n" : "\nTODO OK\n", fallos);
    return fallos ? 1 : 0;
}
