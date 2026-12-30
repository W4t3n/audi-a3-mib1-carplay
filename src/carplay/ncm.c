/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - enlace CDC-NCM del iPhone sobre lwIP, modo NO_SYS (un solo bucle, sin hilos).
 *
 * El iPhone ofrece una función CDC-NCM en la config de CarPlay. CarPlay corre sobre IPv6
 * link-local en ella: la nuestra se forma con la MAC (el iMACAddress del descriptor NCM) y
 * se la decimos al iPhone en CarPlayStartSession. Las tramas viajan en bloques NTB16 (una
 * trama Ethernet por bloque; si el bloque mide múltiplo de 512 se añade un byte de relleno
 * para que acabe con un paquete USB corto). Los bloques entrantes se trocean en tramas y se
 * entregan a lwIP.
 *
 * A diferencia de la referencia (que usa hilos: un hilo emisor y tcpip_input bajo cerrojo),
 * aquí NO hay hilos: link_output escribe al USB en el acto y la entrada va por netif_input.
 * Hechos del protocolo NTB16 de la referencia GPL jayjay3071/nbt-android-auto (cp_ncm.c,
 * Copyright (C) 2026 Valentin Radu); código propio. */
#include "mini_libc.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/ethip6.h"
#include "lwip/ip6_addr.h"
#include "netif/ethernet.h"
#include "ncm.h"

#define NTH16 0x484d434eu   /* "NCMH" */
#define NDP16 0x304d434eu   /* "NCM0" */

static struct netif g_netif;
static unsigned char g_mac[6];
static ncm_send_fn   g_send;
static void         *g_ctx;
static unsigned      g_seq;
static char          g_address[48];
static unsigned char g_rx[65536 + 2048];
static unsigned      g_rxn;
static unsigned long long g_in, g_out;

static void put16le(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
static void put32le(unsigned char *p, unsigned v) { p[0]=(unsigned char)v; p[1]=(unsigned char)(v>>8); p[2]=(unsigned char)(v>>16); p[3]=(unsigned char)(v>>24); }
static unsigned get16le(const unsigned char *p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }
static unsigned get32le(const unsigned char *p) { return (unsigned)p[0] | ((unsigned)p[1]<<8) | ((unsigned)p[2]<<16) | ((unsigned)p[3]<<24); }

#define NTB_HEAD 28u          /* NTH16 (12) + NDP16 con un datagrama y su terminador (16) */
#define FRAME_MAX 1600u

/* lwIP -> un bloque NTB16 -> USB (en el acto; no hay hilo emisor) */
static err_t link_output(struct netif *netif, struct pbuf *p)
{
    static unsigned char block[NTB_HEAD + FRAME_MAX + 1];
    const unsigned n = p->tot_len;
    unsigned len;
    (void)netif;
    if (n > FRAME_MAX) return ERR_BUF;
    pbuf_copy_partial(p, block + NTB_HEAD, (u16_t)n, 0);
    len = NTB_HEAD + n;
    put32le(block, NTH16);
    put16le(block + 4, 12);
    put16le(block + 6, g_seq++ & 0xffff);
    put16le(block + 8, len);
    put16le(block + 10, 12);
    put32le(block + 12, NDP16);
    put16le(block + 16, 16);
    put16le(block + 18, 0);
    put16le(block + 20, NTB_HEAD);
    put16le(block + 22, n);
    put16le(block + 24, 0);
    put16le(block + 26, 0);
    if (len % 512 == 0) block[len++] = 0;
    if (g_send(g_ctx, block, len) == 0) g_out++;
    return ERR_OK;
}

static err_t netif_setup(struct netif *netif)
{
    netif->name[0] = 'n';
    netif->name[1] = 'c';
    netif->hwaddr_len = 6;
    memcpy(netif->hwaddr, g_mac, 6);
    netif->mtu = 1500;
    netif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHERNET | NETIF_FLAG_MLD6 | NETIF_FLAG_LINK_UP;
    netif->output_ip6 = ethip6_output;
    netif->linkoutput = link_output;
    return ERR_OK;
}

int ncm_start(const unsigned char mac[6], ncm_send_fn send, void *ctx)
{
    const char *a;
    char *c;
    memcpy(g_mac, mac, 6);
    g_send = send;
    g_ctx = ctx;
    /* en NO_SYS la entrada va por netif_input (reparte a ethernet_input por el flag ETHERNET) */
    if (!netif_add_noaddr(&g_netif, NULL, netif_setup, netif_input))
        return -1;
    netif_set_default(&g_netif);
    netif_set_up(&g_netif);
    netif_set_link_up(&g_netif);
    netif_create_ip6_linklocal_address(&g_netif, 1);
    netif_ip6_addr_set_state(&g_netif, 0, IP6_ADDR_PREFERRED);
    a = ip6addr_ntoa(netif_ip6_addr(&g_netif, 0));
    { unsigned i; for (i = 0; a[i] && i < sizeof g_address - 1; i++) g_address[i] = a[i]; g_address[i] = 0; }
    for (c = g_address; *c; ++c) if (*c >= 'A' && *c <= 'F') *c = (char)(*c - 'A' + 'a');
    return 0;
}

const char *ncm_address(void) { return g_address; }
void ncm_counts(unsigned long long *in, unsigned long long *out) { *in = g_in; *out = g_out; }

static void frame_in(const unsigned char *f, unsigned n)
{
    struct pbuf *p;
    if (n < 14 || n > 1600) return;
    g_in++;
    p = pbuf_alloc(PBUF_RAW, (u16_t)n, PBUF_POOL);
    if (!p) return;
    pbuf_take(p, f, (u16_t)n);
    if (g_netif.input(p, &g_netif) != ERR_OK) pbuf_free(p);
}

/* las tramas de un bloque NTB16 */
static void block_in(const unsigned char *b, unsigned n)
{
    unsigned ndp = get16le(b + 10), hops = 0;
    while (ndp && hops++ < 16) {
        unsigned len, next, e;
        if (ndp + 12 > n || (get32le(b + ndp) & 0x00ffffffu) != (NDP16 & 0x00ffffffu)) return;
        len = get16le(b + ndp + 4);
        next = get16le(b + ndp + 6);
        for (e = ndp + 8; e + 4 <= ndp + len && e + 4 <= n; e += 4) {
            const unsigned at = get16le(b + e), dl = get16le(b + e + 2);
            if (!at || !dl) break;
            if (at + dl <= n) frame_in(b + at, dl);
        }
        ndp = next;
    }
}

void ncm_input(const unsigned char *data, unsigned n)
{
    if (n > sizeof(g_rx) - g_rxn) { g_rxn = 0; if (n > sizeof(g_rx)) return; }
    memcpy(g_rx + g_rxn, data, n);
    g_rxn += n;
    for (;;) {
        unsigned len, used, i;
        if (g_rxn < 12) return;
        if (get32le(g_rx) != NTH16) {   /* resincronizar al siguiente "NCMH" */
            for (i = 1; i + 4 <= g_rxn && get32le(g_rx + i) != NTH16; ++i) {}
            memmove(g_rx, g_rx + i, g_rxn - i);
            g_rxn -= i;
            continue;
        }
        len = get16le(g_rx + 8);
        if (len < 12 || len > sizeof(g_rx)) { g_rxn = 0; return; }
        if (g_rxn < len) return;
        block_in(g_rx, len);
        used = len;
        if (len % 512 == 0 && g_rxn > len && g_rx[len] == 0) used = len + 1;
        memmove(g_rx, g_rx + used, g_rxn - used);
        g_rxn -= used;
    }
}
