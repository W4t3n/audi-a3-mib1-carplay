/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ckl_transport_file.h"

#include <string.h>

static int f_write(void *c, const uint8_t *d, size_t n, int timeout_ms)
{
    ckl_file_transport *f = (ckl_file_transport *)c;
    (void)timeout_ms;
    if (f->tx_log && fwrite(d, 1, n, f->tx_log) != n)
        return -1;
    return 0;
}

static int f_read(void *c, uint8_t *d, size_t n, int timeout_ms)
{
    ckl_file_transport *f = (ckl_file_transport *)c;
    size_t got;
    (void)timeout_ms;
    if (f->eof)
        return 0;
    got = fread(d, 1, n, f->in);
    if (got == 0)
        f->eof = 1;
    return (int)got;
}

int ckl_file_open(ckl_file_transport *f, const char *capture, const char *tx_log)
{
    memset(f, 0, sizeof *f);
    f->in = fopen(capture, "rb");
    if (!f->in)
        return -1;
    if (tx_log) {
        f->tx_log = fopen(tx_log, "wb");
        if (!f->tx_log) {
            fclose(f->in);
            f->in = NULL;
            return -1;
        }
    }
    return 0;
}

void ckl_file_transport_bind(ckl_file_transport *f, ckl_transport *t)
{
    t->ctx = f;
    t->write = f_write;
    t->read = f_read;
}

void ckl_file_close(ckl_file_transport *f)
{
    if (f->in)
        fclose(f->in);
    if (f->tx_log)
        fclose(f->tx_log);
    memset(f, 0, sizeof *f);
}
