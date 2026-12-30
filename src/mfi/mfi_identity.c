/* SPDX-License-Identifier: GPL-3.0-or-later */
/* mib1-carplay - identidad MFi en software: parseo y firma ECDSA P-256. */
#include "mfi_identity.h"

#include "mfi_sha256.h"
#include "uECC.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* OIDs DER (contenido, sin la etiqueta 0x06 ni la longitud) */
static const uint8_t OID_EC_PUBLIC_KEY[] = {0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01};
static const uint8_t OID_PRIME256V1[] = {0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07};
static const uint8_t OID_SIGNED_DATA[] = {
    0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x07, 0x02};

/* Orden del grupo de P-256 (n), big-endian */
static const uint8_t P256_N[32] = {
    0xff, 0xff, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xbc, 0xe6, 0xfa, 0xad, 0xa7, 0x17, 0x9e, 0x84,
    0xf3, 0xb9, 0xca, 0xc2, 0xfc, 0x63, 0x25, 0x51
};

static void set_err(char *err, size_t err_len, const char *msg)
{
    if (err && err_len)
        snprintf(err, err_len, "%s", msg);
}

static void wipe(void *p, size_t n)
{
    volatile uint8_t *v = (volatile uint8_t *)p;
    while (n--)
        *v++ = 0;
}

/* ------------------------------------------------------------------ */
/* Lector DER mínimo                                                   */
/* ------------------------------------------------------------------ */

typedef struct {
    const uint8_t *p;
    const uint8_t *end;
} der;

/* Lee un TLV: etiqueta, valor y longitud. 1 = bien, 0 = mal formado. */
static int der_tlv(der *d, uint8_t *tag, const uint8_t **val, size_t *len)
{
    const uint8_t *p = d->p;
    size_t l, i, n;

    if (p >= d->end)
        return 0;
    *tag = *p++;
    if ((*tag & 0x1f) == 0x1f)       /* etiquetas de alta forma: no se usan */
        return 0;
    if (p >= d->end)
        return 0;
    l = *p++;
    if (l & 0x80) {
        n = l & 0x7f;
        if (n == 0 || n > 4 || (size_t)(d->end - p) < n)
            return 0;
        l = 0;
        for (i = 0; i < n; i++)
            l = (l << 8) | *p++;
    }
    if (l > (size_t)(d->end - p))
        return 0;
    *val = p;
    *len = l;
    d->p = p + l;
    return 1;
}

/* Lee un TLV y exige su etiqueta. */
static int der_expect(der *d, uint8_t want, const uint8_t **val, size_t *len)
{
    uint8_t tag;
    if (!der_tlv(d, &tag, val, len) || tag != want)
        return 0;
    return 1;
}

/* Lee un TLV construido y devuelve una vista de su contenido. */
static int der_enter(der *parent, uint8_t want, der *child)
{
    const uint8_t *val;
    size_t len;
    if (!der_expect(parent, want, &val, &len))
        return 0;
    child->p = val;
    child->end = val + len;
    return 1;
}

static int der_oid_is(der *d, const uint8_t *oid, size_t oid_len)
{
    const uint8_t *val;
    size_t len;
    if (!der_expect(d, 0x06, &val, &len))
        return 0;
    return len == oid_len && memcmp(val, oid, oid_len) == 0;
}

static int der_skip(der *d)
{
    uint8_t tag;
    const uint8_t *val;
    size_t len;
    return der_tlv(d, &tag, &val, &len);
}

/* ------------------------------------------------------------------ */
/* PKCS#8: clave privada EC P-256                                      */
/* ------------------------------------------------------------------ */

int mfi_parse_pkcs8(const uint8_t *der_in, size_t len, uint8_t out_key[32],
                    char *err, size_t err_len)
{
    der top, content, alg, ec, inner;
    const uint8_t *v;
    size_t vl;
    int rc = 0;

    top.p = der_in;
    top.end = der_in + len;

    if (!der_enter(&top, 0x30, &content) || top.p != top.end) {
        set_err(err, err_len, "identity.pk8: no es un SEQUENCE DER valido");
        return 0;
    }
    if (!der_expect(&content, 0x02, &v, &vl) || vl != 1 || v[0] > 1) {
        set_err(err, err_len, "identity.pk8: version PKCS#8 no soportada");
        return 0;
    }
    if (!der_enter(&content, 0x30, &alg)) {
        set_err(err, err_len, "identity.pk8: falta AlgorithmIdentifier");
        return 0;
    }
    if (!der_oid_is(&alg, OID_EC_PUBLIC_KEY, sizeof OID_EC_PUBLIC_KEY)) {
        set_err(err, err_len, "identity.pk8: la clave no es EC (id-ecPublicKey)");
        return 0;
    }
    if (!der_oid_is(&alg, OID_PRIME256V1, sizeof OID_PRIME256V1)) {
        set_err(err, err_len, "identity.pk8: la curva no es P-256 (prime256v1)");
        return 0;
    }
    if (!der_expect(&content, 0x04, &v, &vl)) {
        set_err(err, err_len, "identity.pk8: falta la clave privada (PrivateKey OCTET STRING)");
        return 0;
    }

    ec.p = v;
    ec.end = v + vl;
    if (!der_enter(&ec, 0x30, &inner) || ec.p != ec.end) {
        set_err(err, err_len, "identity.pk8: la clave privada no es una ECPrivateKey DER");
        return 0;
    }
    if (!der_expect(&inner, 0x02, &v, &vl) || vl != 1 || v[0] != 1) {
        set_err(err, err_len, "identity.pk8: ECPrivateKey.version no es 1");
        return 0;
    }
    if (!der_expect(&inner, 0x04, &v, &vl) || vl != 32) {
        set_err(err, err_len, "identity.pk8: la clave privada no mide 32 bytes");
        return 0;
    }

    /* Campos opcionales [0] parametros (curva) y [1] clave publica */
    while (inner.p < inner.end) {
        uint8_t tag;
        const uint8_t *cv;
        size_t cl;
        if (!der_tlv(&inner, &tag, &cv, &cl)) {
            set_err(err, err_len, "identity.pk8: ECPrivateKey truncada");
            return 0;
        }
        if (tag == 0xa0) {
            der pd;
            pd.p = cv;
            pd.end = cv + cl;
            if (!der_oid_is(&pd, OID_PRIME256V1, sizeof OID_PRIME256V1)) {
                set_err(err, err_len, "identity.pk8: parametros [0] no son P-256");
                return 0;
            }
        } else if (tag == 0xa1) {
            /* clave publica opcional: se ignora, la sacamos del certificado */
        } else {
            set_err(err, err_len, "identity.pk8: campo inesperado en ECPrivateKey");
            return 0;
        }
    }

    /* 0 < d < n */
    {
        int nonzero = 0, i, less = 0;
        for (i = 0; i < 32; i++)
            nonzero |= v[i];
        for (i = 0; i < 32 && !less; i++) {
            if (v[i] < P256_N[i])
                less = 1;
            else if (v[i] > P256_N[i])
                break;
        }
        if (!nonzero || !less) {
            set_err(err, err_len, "identity.pk8: clave privada fuera de rango (P-256)");
            return 0;
        }
    }

    memcpy(out_key, v, 32);
    rc = 1;
    return rc;
}

/* ------------------------------------------------------------------ */
/* PKCS#7 (.p7b): certificado del accesorio -> clave publica P-256     */
/* ------------------------------------------------------------------ */

int mfi_parse_p7b_pubkey(const uint8_t *der_in, size_t len, uint8_t out_pub[64],
                         char *err, size_t err_len)
{
    der top, ci, a0, sd, certset, cert, tbs, spki, alg;
    const uint8_t *v;
    size_t vl;
    int i, found = 0;

    top.p = der_in;
    top.end = der_in + len;

    if (!der_enter(&top, 0x30, &ci) || top.p != top.end) {
        set_err(err, err_len, "certificate.p7b: no es un ContentInfo DER valido");
        return 0;
    }
    if (!der_oid_is(&ci, OID_SIGNED_DATA, sizeof OID_SIGNED_DATA)) {
        set_err(err, err_len, "certificate.p7b: no es PKCS#7 SignedData");
        return 0;
    }
    if (!der_enter(&ci, 0xa0, &a0) || !der_enter(&a0, 0x30, &sd)) {
        set_err(err, err_len, "certificate.p7b: falta el bloque SignedData");
        return 0;
    }

    /* SignedData: version, digestAlgorithms, encapContentInfo, [0] certs, ... */
    if (!der_expect(&sd, 0x02, &v, &vl)) {
        set_err(err, err_len, "certificate.p7b: SignedData sin version");
        return 0;
    }
    if (!der_skip(&sd) || !der_skip(&sd)) {   /* SET digestAlgorithms + SEQUENCE encapContentInfo */
        set_err(err, err_len, "certificate.p7b: SignedData incompleto");
        return 0;
    }

    for (i = 0; i < 8 && sd.p < sd.end; i++) {
        uint8_t tag;
        const uint8_t *cv;
        size_t cl;
        if (!der_tlv(&sd, &tag, &cv, &cl))
            break;
        if (tag == 0xa0) {
            certset.p = cv;
            certset.end = cv + cl;
            found = 1;
            break;
        }
    }
    if (!found) {
        set_err(err, err_len, "certificate.p7b: no contiene ningun certificado");
        return 0;
    }
    if (!der_enter(&certset, 0x30, &cert)) {
        set_err(err, err_len, "certificate.p7b: el certificado no es un SEQUENCE");
        return 0;
    }

    /* Certificate: tbsCertificate, signatureAlgorithm, signatureValue */
    if (!der_enter(&cert, 0x30, &tbs)) {
        set_err(err, err_len, "certificate.p7b: falta tbsCertificate");
        return 0;
    }
    /* version [0] opcional (v3) */
    if (tbs.p < tbs.end && tbs.p[0] == 0xa0) {
        if (!der_skip(&tbs)) {
            set_err(err, err_len, "certificate.p7b: version [0] mal formada");
            return 0;
        }
    }
    /* serialNumber, signature, issuer, validity, subject */
    if (!der_skip(&tbs) || !der_skip(&tbs) || !der_skip(&tbs) ||
        !der_skip(&tbs) || !der_skip(&tbs)) {
        set_err(err, err_len, "certificate.p7b: tbsCertificate incompleto");
        return 0;
    }
    if (!der_enter(&tbs, 0x30, &spki)) {
        set_err(err, err_len, "certificate.p7b: falta subjectPublicKeyInfo");
        return 0;
    }
    if (!der_enter(&spki, 0x30, &alg) ||
        !der_oid_is(&alg, OID_EC_PUBLIC_KEY, sizeof OID_EC_PUBLIC_KEY) ||
        !der_oid_is(&alg, OID_PRIME256V1, sizeof OID_PRIME256V1)) {
        set_err(err, err_len, "certificate.p7b: la clave publica no es EC P-256");
        return 0;
    }
    if (!der_expect(&spki, 0x03, &v, &vl) || vl != 66 || v[0] != 0 || v[1] != 0x04) {
        set_err(err, err_len, "certificate.p7b: clave publica no es un punto P-256 sin comprimir");
        return 0;
    }

    memcpy(out_pub, v + 2, 64);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Identidad                                                           */
/* ------------------------------------------------------------------ */

int mfi_identity_parse(const uint8_t *cert_der, size_t cert_len,
                       const uint8_t *pkcs8_der, size_t pkcs8_len,
                       mfi_identity *out, char *err, size_t err_len)
{
    mfi_identity tmp;
    uint8_t key[32];

    if (!out || !cert_der || !pkcs8_der) {
        set_err(err, err_len, "argumentos nulos");
        return 0;
    }
    if (cert_len == 0 || cert_len > sizeof tmp.cert) {
        set_err(err, err_len, "certificate.p7b: tamano no valido");
        return 0;
    }
    memset(&tmp, 0, sizeof tmp);
    if (!mfi_parse_p7b_pubkey(cert_der, cert_len, tmp.pub, err, err_len))
        return 0;
    if (!mfi_parse_pkcs8(pkcs8_der, pkcs8_len, key, err, err_len)) {
        wipe(key, sizeof key);
        return 0;
    }
    memcpy(tmp.cert, cert_der, cert_len);
    tmp.cert_len = cert_len;
    memcpy(tmp.key, key, sizeof tmp.key);
    wipe(key, sizeof key);

    *out = tmp;
    wipe(&tmp, sizeof tmp);
    return 1;
}

static int leer_fichero(const char *path, uint8_t *buf, size_t max, size_t *out_len,
                        char *err, size_t err_len)
{
    FILE *f = fopen(path, "rb");
    long n;
    if (!f) {
        if (err && err_len)
            snprintf(err, err_len, "no se puede abrir %s", path);
        return 0;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        if (err && err_len)
            snprintf(err, err_len, "no se puede leer %s", path);
        return 0;
    }
    if ((size_t)n == 0 || (size_t)n > max) {
        fclose(f);
        if (err && err_len)
            snprintf(err, err_len, "%s: tamano %ld fuera de rango (1..%lu)", path, n,
                     (unsigned long)max);
        return 0;
    }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        if (err && err_len)
            snprintf(err, err_len, "lectura incompleta de %s", path);
        return 0;
    }
    fclose(f);
    *out_len = (size_t)n;
    return 1;
}

int mfi_identity_load(mfi_identity *out, const char *cert_path, const char *key_path,
                      char *err, size_t err_len)
{
    uint8_t cert[MFI_CERT_MAX];
    uint8_t keyder[512];
    size_t cert_len = 0, key_len = 0;
    int rc;

    if (!out || !cert_path || !key_path) {
        set_err(err, err_len, "argumentos nulos");
        return 0;
    }
    if (!leer_fichero(cert_path, cert, sizeof cert, &cert_len, err, err_len))
        return 0;
    if (!leer_fichero(key_path, keyder, sizeof keyder, &key_len, err, err_len)) {
        wipe(cert, sizeof cert);
        return 0;
    }
    rc = mfi_identity_parse(cert, cert_len, keyder, key_len, out, err, err_len);
    wipe(cert, sizeof cert);
    wipe(keyder, sizeof keyder);
    return rc;
}

void mfi_identity_wipe(mfi_identity *id)
{
    if (id)
        wipe(id, sizeof *id);
}

/* ------------------------------------------------------------------ */
/* Firma ECDSA P-256 (micro-ecc + SHA-256 propio)                      */
/* ------------------------------------------------------------------ */

typedef struct {
    uECC_HashContext uECC;   /* debe ir primero: micro-ecc hace cast a esto */
    mfi_sha256_ctx sha;
    uint8_t tmp[128];        /* 2*32 + 64 */
} mfi_hash_ctx;

static void hash_init(const uECC_HashContext *base)
{
    mfi_hash_ctx *c = (mfi_hash_ctx *)base;
    mfi_sha256_init(&c->sha);
}

static void hash_update(const uECC_HashContext *base, const uint8_t *msg, unsigned len)
{
    mfi_hash_ctx *c = (mfi_hash_ctx *)base;
    mfi_sha256_update(&c->sha, msg, len);
}

static void hash_finish(const uECC_HashContext *base, uint8_t *result)
{
    mfi_hash_ctx *c = (mfi_hash_ctx *)base;
    mfi_sha256_final(&c->sha, result);
}

int mfi_identity_sign_digest(const mfi_identity *id, const uint8_t digest[32],
                             uint8_t signature[64])
{
    mfi_hash_ctx hc;
    uECC_Curve curve = uECC_secp256r1();
    int ok;

    if (!id || !digest || !signature)
        return 0;
    memset(&hc, 0, sizeof hc);
    hc.uECC.init_hash = hash_init;
    hc.uECC.update_hash = hash_update;
    hc.uECC.finish_hash = hash_finish;
    hc.uECC.block_size = 64;
    hc.uECC.result_size = 32;
    hc.uECC.tmp = hc.tmp;

    ok = uECC_sign_deterministic(id->key, digest, 32, &hc.uECC, signature, curve);
    if (!ok) {
        /* Si la fuente de aleatoriedad para el cegado (blinding) falla, la firma
         * determinista sigue siendo valida: se desactiva y se reintenta. */
        uECC_set_rng(0);
        ok = uECC_sign_deterministic(id->key, digest, 32, &hc.uECC, signature, curve);
    }
    wipe(&hc, sizeof hc);
    return ok ? 1 : 0;
}

int mfi_identity_verify_digest(const mfi_identity *id, const uint8_t digest[32],
                               const uint8_t signature[64])
{
    if (!id || !digest || !signature)
        return 0;
    return uECC_verify(id->pub, digest, 32, signature, uECC_secp256r1()) ? 1 : 0;
}

void mfi_airplay_auth_digest(const uint8_t our_pub[32], const uint8_t peer_pub[32],
                             uint8_t digest[32])
{
    mfi_sha256_ctx ctx;
    mfi_sha256_init(&ctx);
    mfi_sha256_update(&ctx, our_pub, 32);
    mfi_sha256_update(&ctx, peer_pub, 32);
    mfi_sha256_final(&ctx, digest);
}
