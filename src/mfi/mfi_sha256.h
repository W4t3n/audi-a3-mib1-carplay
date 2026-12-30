/* SPDX-License-Identifier: GPL-3.0-or-later */
/* mib1-carplay - SHA-256 mínimo y portable (sin dependencias) para la identidad MFi. */
#ifndef MIB1_MFI_SHA256_H
#define MIB1_MFI_SHA256_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t h[8];
    uint64_t total;      /* bytes ya procesados */
    uint8_t buf[64];
    size_t buf_len;
} mfi_sha256_ctx;

void mfi_sha256_init(mfi_sha256_ctx *ctx);
void mfi_sha256_update(mfi_sha256_ctx *ctx, const uint8_t *data, size_t len);
void mfi_sha256_final(mfi_sha256_ctx *ctx, uint8_t out[32]);
void mfi_sha256(const uint8_t *data, size_t len, uint8_t out[32]);

#endif
