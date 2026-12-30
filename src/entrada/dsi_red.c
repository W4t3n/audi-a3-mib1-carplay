/* SPDX-License-Identifier: GPL-3.0-or-later
 * Ver dsi_red.h */
#include "mini_libc.h"
#include "dsi_red.h"

/* sockaddr_in de QNX (estilo BSD) y de Linux: solo cambia el principio */
#ifndef __linux__
struct dir4 { unsigned char len, fam, puerto[2], ip[4], cero[8]; };
#define LIBC "libc.so.3"
#define ERRNO "__get_errno_ptr"
#else
struct dir4 { unsigned char fam, len, puerto[2], ip[4], cero[8]; };
#define LIBC "libc.so.6"
#define ERRNO "__errno_location"
#endif

int dsir_error(void)
{
    void *l = dlopen(LIBC, RTLD_NOW);
    int *(*f)(void) = NULL;
    if (l) *(void **)&f = dlsym(l, ERRNO);
    return f ? *f() : -1;
}

int dsir_conecta(const char *ip, int puerto, const char **por)
{
    void *l = dlopen("libsocket.so.3", RTLD_NOW);
    int (*soc)(int, int, int) = NULL, (*con)(int, const void *, unsigned) = NULL;
    struct dir4 a;
    int i, sd;
#ifdef __linux__
    if (!l) l = dlopen(NULL, RTLD_NOW);
#endif
    if (l) { *(void **)&soc = dlsym(l, "socket"); *(void **)&con = dlsym(l, "connect"); }
    if (!soc || !con) { *por = "no hay sockets"; return -1; }
    memset(&a, 0, sizeof a);
    a.fam = 2;
#ifndef __linux__
    a.len = sizeof a;
#endif
    a.puerto[0] = (unsigned char)(puerto >> 8); a.puerto[1] = (unsigned char)puerto;
    for (i = 0; i < 4; i++) {
        int n = 0;
        while (*ip >= '0' && *ip <= '9') n = n * 10 + (*ip++ - '0');
        a.ip[i] = (unsigned char)n;
        if (*ip == '.') ip++;
    }
    sd = soc(2, 1, 0);
    if (sd < 0) { *por = "no puedo crear el socket"; return -1; }
    if (con(sd, &a, sizeof a)) { *por = "no conecta"; close(sd); return -1; }
    return sd;
}
