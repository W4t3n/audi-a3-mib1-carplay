/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - pegamento mínimo de lwIP para la MMI (modo NO_SYS):
 * el reloj (sys_now), un generador de aleatorios y el aborto de aserción.
 * No hay hilos: no hacen falta semáforos/mutex/mailboxes. */
#include "mini_libc.h"
#include "lwip/arch.h"

static long ms_now(void) { struct timespec t; clock_gettime(0, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }

u32_t sys_now(void) { return (u32_t)ms_now(); }

/* xorshift sembrado con el reloj: suficiente para ISN de TCP e IDs de IPv6 */
uint32_t cp_rand32(void)
{
    static uint32_t s;
    if (!s) { s = (uint32_t)ms_now() ^ 0x9e3779b9u; if (!s) s = 1; }
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    return s;
}

void mib1_abort(const char *msg)
{
    printf("lwip: fallo: %s\n", msg ? msg : "?");
    /* en la MMI no abortamos de golpe: el programa principal lo verá por el log */
}
