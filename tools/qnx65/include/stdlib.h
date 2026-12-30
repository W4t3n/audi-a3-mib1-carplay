/* SPDX-License-Identifier: GPL-3.0-or-later
 * Cabecera de pega para compilar con qcc65.sh sin el SDK de QNX. */
#ifndef MIB1_QNX_STDLIB_H
#define MIB1_QNX_STDLIB_H
#include "mini_libc.h"

/* atoi: lo usa lwIP (netif.c). ASCII, base 10 con signo. */
static int atoi(const char *s)
{
    int n = 0, neg = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { neg = 1; s++; } else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9') n = n * 10 + (*s++ - '0');
    return neg ? -n : n;
}
#endif
