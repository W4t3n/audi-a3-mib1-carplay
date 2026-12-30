/* SPDX-License-Identifier: GPL-3.0-or-later
 * src/pareja solo, hablando por TCP con falso_lockdown.py. Se compila para el PC y tambien para ARM con las mismas
 * opciones que en la MMI (qemu-arm), que es donde pueden fallar las divisiones y los numeros grandes.
 * Uso: prueba_pareja <puerto> <fichero pareja> <semilla> */
#include <arpa/inet.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "../../src/pareja/pareja.h"
static int s;
static unsigned ahora(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (unsigned)(t.tv_sec * 1000u + t.tv_nsec / 1000000); }
static int lee(void *y, uint8_t *d, unsigned n, int ms) { struct pollfd q = { s, POLLIN, 0 }; int r; (void)y; if (poll(&q, 1, ms) != 1) return 0; r = (int)recv(s, d, n > 4096 ? 4096 : n, 0); return r > 0 ? r : -1; }
static int escribe(void *y, const uint8_t *d, unsigned n) { (void)y; return send(s, d, n, MSG_NOSIGNAL) != (int)n; }
static void nota(const char *t) { fputs(t, stdout); fflush(stdout); }
static void aviso(const char *t) { printf("AVISO: %s\n", t); }
static int sigue(void) { return 1; }
static void duerme(int ms) { usleep(ms * 1000); }
int main(int c, char **v)
{
    static mux_t m;
    mux_cb k = { NULL, lee, escribe, ahora, nota };
    par_cb p = { NULL, NULL, nota, aviso, sigue, duerme, ahora };
    struct sockaddr_in a;
    int r;
    if (c < 4) return 2;
    p.fichero = v[2]; p.semilla = v[3];
    if (!pareja_claves(&p)) return 1;
    memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(atoi(v[1])); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    s = socket(AF_INET, SOCK_STREAM, 0);
    if (connect(s, (void *)&a, sizeof a)) return 1;
    mux_prepara(&m, &k);
    if (mux_saluda(&m, 5000) != 1) return 1;
    r = pareja_confia(&m, 60000);
    pareja_servicio("com.apple.coremedia.valeria.allow");
    printf("RESULTADO PAREJA: %d\n", r);
    return r != PAR_OK;
}
