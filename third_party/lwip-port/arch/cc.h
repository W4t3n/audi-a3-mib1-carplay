/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - port de lwIP para la MMI (QNX 6.5 ARM, sin SDK).
 * Modo NO_SYS (sin hilos): evita pthread.h por completo. Un solo bucle maneja
 * el USB-NCM, lwIP y AirPlay. Solo usa lo que da mini_libc. */
#ifndef MIB1_LWIP_CC_H
#define MIB1_LWIP_CC_H

/* mini_libc trae memcpy/memset/memcmp/strlen/malloc/printf; stdint/stddef los da clang */
#include <stdint.h>
#include <stddef.h>

#ifndef BYTE_ORDER
#define LITTLE_ENDIAN 1234
#define BIG_ENDIAN    4321
#define BYTE_ORDER    LITTLE_ENDIAN
#endif

/* lwIP define su propio errno y su propia struct timeval: no hace falta errno.h ni sys/time.h */
#define LWIP_PROVIDE_ERRNO   1
#define LWIP_TIMEVAL_PRIVATE 1
#define LWIP_NO_INTTYPES_H   1

/* formatos para los mensajes de depuración (printf) */
#define X8_F  "02x"
#define U16_F "u"
#define S16_F "d"
#define X16_F "x"
#define U32_F "u"
#define S32_F "d"
#define X32_F "x"
#define SZT_F "u"

int printf(const char *, ...);
void mib1_abort(const char *);

#define LWIP_PLATFORM_DIAG(x) do { printf x; } while (0)
#define LWIP_PLATFORM_ASSERT(x) do { mib1_abort(x); } while (0)

uint32_t cp_rand32(void);
#define LWIP_RAND() ((u32_t)cp_rand32())

#endif
