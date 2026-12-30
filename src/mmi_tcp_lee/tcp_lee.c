/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - tcp_lee: se conecta a uno o varios puertos TCP de la propia MMI y apunta lo que
 * llega, con la hora en milisegundos. SOLO ESCUCHA: nunca envia nada.
 * Uso: tcp_lee <dir> <segundos> <ip> <puerto> [puerto...]
 * Informe: <dir>/tcp_lee.txt y, en crudo, <dir>/tcp_<puerto>.bin
 */
#include "mini_libc.h"
typedef unsigned char u8;
typedef unsigned int u32;

static FILE *g_out;
#define LOG(...) do { char log_[1200]; snprintf(log_, sizeof log_, __VA_ARGS__); printf("%s", log_); \
    if (g_out) { fprintf(g_out, "%s", log_); fflush(g_out); } } while (0)

/* sockaddr_in de QNX (estilo BSD) y de Linux: solo cambia el primer campo */
#ifndef __linux__
struct dir4 { u8 len, fam; u8 puerto[2]; u8 ip[4]; u8 cero[8]; };
#else
struct dir4 { u8 fam, len; u8 puerto[2]; u8 ip[4]; u8 cero[8]; };
#endif

static int (*g_socket)(int, int, int);
static int (*g_connect)(int, const void *, unsigned);
static u8 g_ip[4];
static const char *g_dir;
static long g_t0;

static long ahora_ms(void)
{
    struct timespec t;
    clock_gettime(0, &t);
    return (long)(t.tv_sec % 100000) * 1000 + t.tv_nsec / 1000000;
}

static int numero(const char **p)
{
    int n = 0;
    while (**p >= '0' && **p <= '9') n = n * 10 + (*(*p)++ - '0');
    return n;
}

static void *escucha(void *arg)
{
    int puerto = (int)(long)arg, s, n, i, k, total = 0;
    struct dir4 a;
    static const char hx[] = "0123456789abcdef";
    u8 b[256];
    char l[1100], ruta[256];
    FILE *f;

    memset(&a, 0, sizeof a);
    a.fam = 2;
#ifndef __linux__
    a.len = sizeof a;
#endif
    a.puerto[0] = (u8)(puerto >> 8); a.puerto[1] = (u8)puerto;
    for (i = 0; i < 4; i++) a.ip[i] = g_ip[i];
    s = g_socket(2, 1, 0);
    if (s < 0) { LOG("[%5d] socket: fallo\n", puerto); return NULL; }
    if (g_connect(s, &a, sizeof a)) { LOG("[%5d] no conecta\n", puerto); close(s); return NULL; }
    LOG("[%5d] conectado\n", puerto);
    snprintf(ruta, sizeof ruta, "%s/tcp_%d.bin", g_dir, puerto);
    f = fopen(ruta, "w");
    while ((n = read(s, b, sizeof b)) > 0) {
        total += n;
        if (f) { fwrite(b, 1, n, f); fflush(f); }
        for (i = k = 0; i < n; i++) {
            if (b[i] >= 32 && b[i] < 127 && b[i] != '\\') l[k++] = (char)b[i];
            else { l[k++] = '\\'; l[k++] = hx[b[i] >> 4]; l[k++] = hx[b[i] & 15]; }
        }
        l[k] = 0;
        LOG("[%5d] %6ld ms %3d: %s\n", puerto, ahora_ms() - g_t0, n, l);
    }
    LOG("[%5d] la MMI ha cerrado la conexion (%d bytes)\n", puerto, total);
    if (f) fclose(f);
    close(s);
    return NULL;
}

int main(int argc, char **argv)
{
    pthread_t h;
    const char *p;
    char ruta[256];
    void *l;
    int i, seg;

    if (argc < 5) { printf("uso: tcp_lee <dir> <segundos> <ip> <puerto>...\n"); return 1; }
    g_dir = argv[1];
    p = argv[2]; seg = numero(&p);
    if (seg < 1 || seg > 300) seg = 30;
    p = argv[3];
    for (i = 0; i < 4; i++) { g_ip[i] = (u8)numero(&p); if (*p == '.') p++; }
    snprintf(ruta, sizeof ruta, "%s/tcp_lee.txt", g_dir);
    g_out = fopen(ruta, "w");
    LOG("tcp_lee (mib1-carplay): %s, %d s\n", argv[3], seg);
    l = dlopen("libsocket.so.3", RTLD_NOW);
#ifdef __linux__
    if (!l) l = dlopen(NULL, RTLD_NOW);
#endif
    if (l) { *(void **)&g_socket = dlsym(l, "socket"); *(void **)&g_connect = dlsym(l, "connect"); }
    if (!g_socket || !g_connect) { LOG("ERROR: no hay sockets\n"); return 1; }
    g_t0 = ahora_ms();
    for (i = 4; i < argc; i++) {
        p = argv[i];
        if (pthread_create(&h, NULL, escucha, (void *)(long)numero(&p))) LOG("ERROR: no puedo crear el hilo\n");
    }
    sleep(seg);
    LOG("FIN tcp_lee\n");
    fflush(NULL);
    _exit(0);
    return 0;
}
