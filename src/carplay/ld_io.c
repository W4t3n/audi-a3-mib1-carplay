/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - ld_io.c  (ver ld_io.h) */
#include "ld_io.h"

#ifdef MIB1_MMI
#include "mini_libc.h"
#else
#include <stdlib.h>
#include <string.h>
#endif

#define LD_MAX (1u << 20)   /* 1 MiB de tope por respuesta */

int ld_exchange(mux_tcp *c, const plist *req, plist **resp, unsigned ms)
{
    size_t n = 0;
    unsigned char *frame, hdr[4], *body;
    unsigned len;
    plist *p;

    if (!c || !req || !resp) return -1;
    *resp = NULL;

    frame = ld_encode(req, &n);          /* [len BE32][xml] */
    if (!frame) return -1;
    if (mux_tcp_write(c, frame, (unsigned)n)) { free(frame); return -1; }
    free(frame);

    if (mux_tcp_read(c, hdr, 4, ms)) return -1;
    len = ((unsigned)hdr[0] << 24) | ((unsigned)hdr[1] << 16) |
          ((unsigned)hdr[2] << 8) | hdr[3];
    if (len == 0 || len > LD_MAX) return -1;

    body = (unsigned char *)malloc(len);
    if (!body) return -1;
    if (mux_tcp_read(c, body, len, ms)) { free(body); return -1; }

    p = pl_parse_xml((const char *)body, len);
    free(body);
    if (!p) return -1;
    *resp = p;
    return 0;
}
