/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - opciones de lwIP para CarPlay nativo en la MMI.
 * NO_SYS=1: sin hilos ni sockets; API "raw" (callbacks) y un solo bucle.
 * Solo IPv6 (CarPlay usa link-local sobre NCM). Heap propio de lwIP (sin libc malloc). */
#ifndef MIB1_LWIPOPTS_H
#define MIB1_LWIPOPTS_H

#define NO_SYS                      1
#define SYS_LIGHTWEIGHT_PROT        0
#define LWIP_TCPIP_CORE_LOCKING     0
#define LWIP_NETCONN                0
#define LWIP_SOCKET                 0
#define LWIP_SINGLE_NETIF           1

/* memoria: pools estáticos de lwIP, sin depender de la libc */
#define MEM_LIBC_MALLOC             0
#define MEMP_MEM_MALLOC             0
#ifndef MEM_ALIGNMENT
#define MEM_ALIGNMENT               4
#endif
#define MEM_SIZE                    (320 * 1024)
#define PBUF_POOL_SIZE              96
#define PBUF_POOL_BUFSIZE           1536
#define MEMP_NUM_PBUF               64
#ifndef MEMP_NUM_TCP_PCB
#define MEMP_NUM_TCP_PCB            12
#endif
#define MEMP_NUM_TCP_PCB_LISTEN     6
#define MEMP_NUM_TCP_SEG            96
#define MEMP_NUM_UDP_PCB            12
#define MEMP_NUM_SYS_TIMEOUT        16

/* red: solo IPv6 */
#define LWIP_IPV4                   0
#define LWIP_IPV6                   1
#define LWIP_ARP                    0
#define LWIP_ETHERNET               1
#define LWIP_ICMP6                  1
#define LWIP_IPV6_MLD               1
#define LWIP_IPV6_AUTOCONFIG        0
#define LWIP_IPV6_DHCP6             0
#define LWIP_IPV6_SEND_ROUTER_SOLICIT 0
#define LWIP_IPV6_DUP_DETECT_ATTEMPTS 0
#define LWIP_ND6_ALLOW_RA_UPDATES   0
#define LWIP_IPV6_NUM_ADDRESSES     3
#define LWIP_DNS                    0
#define LWIP_DHCP                   0
#define LWIP_AUTOIP                 0
#define LWIP_IGMP                   0
#define LWIP_RAW                    0
#define LWIP_UDP                    1
#define LWIP_TCP                    1
#ifndef LWIP_NETIF_LOOPBACK
#define LWIP_NETIF_LOOPBACK         0
#endif
#define LWIP_HAVE_LOOPIF            0
#define LWIP_STATS                  0
#define LWIP_NETIF_STATUS_CALLBACK  0
#define LWIP_NETIF_LINK_CALLBACK    0

/* TCP: buffers amplios para el vídeo de AirPlay */
#define TCP_MSS                     1440
#define TCP_WND                     (24 * TCP_MSS)
#define TCP_SND_BUF                 (24 * TCP_MSS)
#define TCP_SND_QUEUELEN            ((4 * TCP_SND_BUF) / TCP_MSS)
#define TCP_LISTEN_BACKLOG          1
#define LWIP_TCP_KEEPALIVE          1

#define LWIP_CHECKSUM_CTRL_PER_NETIF 0
#define LWIP_DEBUG                  0

#endif
