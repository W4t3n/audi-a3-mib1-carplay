/* SPDX-License-Identifier: GPL-3.0-only
 * Banco de PC del receptor AirPlay: corre src/carplay/airplay.c sobre lwIP (red_lwip.c, igual que en el coche) y deja
 * entrar al iPhone simulado (iphone_airplay.py) por 127.0.0.1:7000: los 2 primeros bytes dicen a que puerto de lwIP va.
 * uso: banco <video.h264> <identidad.txt> */
#include <arpa/inet.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "lwip/init.h"
#include "lwip/tcp.h"
#include "lwip/timeouts.h"
#include "lwip/ethip6.h"
#include "airplay.h"
#include "red.h"
#include "mfi_identity.h"

static long long ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }
static void nota(const char *s) { fputs(s, stdout); fflush(stdout); }
static void azar(unsigned char *d, unsigned n) { FILE *f = fopen("/dev/urandom", "r"); if (fread(d, 1, n, f) != n) abort(); fclose(f); }
static mfi_identity g_mfi;
static int firma(const unsigned char a[32], const unsigned char b[32], unsigned char s[64]) { uint8_t d[32]; mfi_airplay_auth_digest(a, b, d); return mfi_identity_sign_digest(&g_mfi, d, s); }
static FILE *g_v;
static int g_giro;
static void video(const unsigned char *d, unsigned n, int clave) { (void)clave; fwrite(d, 1, n, g_v); fflush(g_v); if (!g_giro++) { static const unsigned char r[4] = { 0, 0, 0, 1 }; ap_hid(AP_HID_RULETA, r, 4); } }

static struct netif nif;
static err_t tira(struct netif *n, struct pbuf *p) { (void)n; (void)p; return ERR_OK; }
static err_t prepara(struct netif *n) { n->name[0] = 'b'; n->name[1] = 'c'; n->hwaddr_len = 6; memcpy(n->hwaddr, "\2\1\2\3\4\5", 6); n->mtu = 1500; n->flags = NETIF_FLAG_ETHERNET | NETIF_FLAG_MLD6 | NETIF_FLAG_LINK_UP; n->output_ip6 = ethip6_output; n->linkoutput = tira; return ERR_OK; }

/* puente: socket del PC <-> cliente TCP de lwIP */
#define NP 8
static struct puente { int s; struct tcp_pcb *p; int listo, puerto; unsigned char cola[70000]; unsigned n; } P[NP];
static err_t p_rx(void *a, struct tcp_pcb *p, struct pbuf *b, err_t e)
{
    struct puente *q = a; struct pbuf *i; (void)e;
    if (!b) { close(q->s); q->s = -1; tcp_close(p); q->p = NULL; return ERR_OK; }
    for (i = b; i; i = i->next) { const char *d = i->payload; unsigned k = i->len; while (k) { ssize_t w = send(q->s, d, k, MSG_NOSIGNAL); if (w <= 0) { if (w < 0) { usleep(200); if (q->s < 0) break; } continue; } d += w; k -= (unsigned)w; } }
    tcp_recved(p, b->tot_len); pbuf_free(b); return ERR_OK;
}
static err_t p_ok(void *a, struct tcp_pcb *p, err_t e) { (void)p; (void)e; ((struct puente *)a)->listo = 1; return ERR_OK; }
static void p_mal(void *a, err_t e) { struct puente *q = a; printf("banco: puente a %d cortado (%d)\n", q->puerto, e); q->p = NULL; if (q->s >= 0) close(q->s); q->s = -1; }
static void puentes(int oye)
{
    int i, c = accept(oye, NULL, NULL);
    if (c >= 0) for (i = 0; i < NP; i++) if (P[i].s < 0 && !P[i].p) {
        unsigned char b[2];
        if (recv(c, b, 2, MSG_WAITALL) != 2) { close(c); break; }
        fcntl(c, F_SETFL, O_NONBLOCK);
        P[i].s = c; P[i].n = 0; P[i].listo = 0; P[i].puerto = b[0] << 8 | b[1];
        P[i].p = tcp_new_ip_type(IPADDR_TYPE_V6);
        tcp_arg(P[i].p, &P[i]); tcp_recv(P[i].p, p_rx); tcp_err(P[i].p, p_mal);
        tcp_connect(P[i].p, netif_ip6_addr(&nif, 0), (u16_t)P[i].puerto, p_ok);
        break;
    }
    for (i = 0; i < NP; i++) {
        struct puente *q = &P[i];
        if (q->s < 0 || !q->p || !q->listo) continue;
        if (q->n < sizeof q->cola) { ssize_t r = recv(q->s, q->cola + q->n, sizeof q->cola - q->n, 0); if (r > 0) q->n += (unsigned)r; else if (!r && !q->n) { close(q->s); q->s = -1; tcp_close(q->p); q->p = NULL; continue; } }
        if (q->n) { unsigned k = q->n, h = tcp_sndbuf(q->p); if (k > h) k = h; if (k > 11520) k = 11520; if (k && tcp_write(q->p, q->cola, (u16_t)k, TCP_WRITE_FLAG_COPY) == ERR_OK) { memmove(q->cola, q->cola + k, q->n - k); q->n -= k; tcp_output(q->p); } }
    }
}
/* el reloj del iPhone: 5 s adelantado */
static red_udp *g_hora; static unsigned g_preguntas;
static void hora(void *u, const unsigned char *m, unsigned n, const red_dir *de)
{
    unsigned char a[32]; unsigned long long s = (unsigned long long)ms() / 1000 + 2208988800ULL + 5; int i; (void)u;
    if (n != 32 || m[1] != 210) return;
    memset(a, 0, 32); a[0] = 0x80; a[1] = 211; a[3] = 7; memcpy(a + 8, m + 24, 8);
    for (i = 0; i < 4; i++) a[16 + i] = a[24 + i] = (unsigned char)(s >> (24 - 8 * i));
    g_preguntas++; red_udp_manda(g_hora, a, 32, de);
}
int main(int argc, char **argv)
{
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(7000), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    int i, uno = 1, oye = socket(AF_INET, SOCK_STREAM, 0);
    unsigned short ph = 0;
    ap_cfg c = { 800, 480, 30, 152, 91, "02:01:02:03:04:05", argv[2], (const unsigned char *)"certificado de prueba", 21, firma, azar, nota, ms, video, 0, 1 };
    if (argc != 3) return 2;
    memset(g_mfi.key, 0x11, 32);                     /* clave de prueba, no la de nadie */
    g_v = fopen(argv[1], "wb");
    for (i = 0; i < NP; i++) P[i].s = -1;
    setsockopt(oye, SOL_SOCKET, SO_REUSEADDR, &uno, sizeof uno);
    if (bind(oye, (void *)&a, sizeof a) || listen(oye, 8)) { perror("7000"); return 1; }
    fcntl(oye, F_SETFL, O_NONBLOCK);
    lwip_init();
    netif_add_noaddr(&nif, NULL, prepara, netif_input);
    netif_set_default(&nif); netif_set_up(&nif); netif_set_link_up(&nif);
    netif_create_ip6_linklocal_address(&nif, 1); netif_ip6_addr_set_state(&nif, 0, IP6_ADDR_PREFERRED);
    if (ap_identidad(&c) || ap_escucha(7000)) return 1;
    g_hora = red_udp_abre(&ph, hora, NULL);
    printf("banco: listo hora=%u clave=%s\n", ph, ap_publica_hex()); fflush(stdout);
    for (;;) {
        static unsigned dichas;
        puentes(oye); netif_poll(&nif); sys_check_timeouts(); ap_atiende();
        if (g_preguntas != dichas) { dichas = g_preguntas; printf("banco: hora preguntada %u\n", dichas); fflush(stdout); }
        usleep(50);
    }
}
