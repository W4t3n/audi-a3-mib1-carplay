/* SPDX-License-Identifier: GPL-3.0-or-later
 * Divisiones enteras que el compilador da por hecho en ARM y aqui no hay (no se enlaza
 * libgcc). Solo lo necesitan los programas que llevan Mbed TLS. Las copias y borrados
 * (aeabi memcpy y memclr) los pone aeabi_compat.c, que qcc65.sh enlaza siempre: no se
 * repiten aqui para no duplicar simbolos. */
#include "mini_libc.h"
typedef unsigned int u32;
typedef unsigned long long u64;
static u64 divide(u32 n, u32 d)          /* cociente en la parte baja, resto en la alta */
{
    u32 q = 0;
    int k;
    if (!d) return ~0ull;
    if (n >= d) {
        k = __builtin_clz(d) - __builtin_clz(n);
        for (d <<= k; k >= 0; k--, d >>= 1) { q <<= 1; if (n >= d) { n -= d; q |= 1; } }
    }
    return ((u64)n << 32) | q;
}
u64 __aeabi_uidivmod(u32 n, u32 d) { return divide(n, d); }
u32 __aeabi_uidiv(u32 n, u32 d) { return (u32)divide(n, d); }

/* División de 64 bits sin signo. La usan el formateo de %llu (mini_libc) y argon2 de
 * Monocypher (aunque CarPlay no llama a argon2). __udivmoddi4: cociente devuelto, resto por
 * puntero. El envoltorio __aeabi_uldivmod sigue la convención AEABI (cociente r0:r1,
 * resto r2:r3), igual que compiler-rt. */
u64 __udivmoddi4(u64 n, u64 d, u64 *rem)
{
    u64 q = 0, r = 0;
    int i;
    if (d == 0) { if (rem) *rem = 0; return ~0ull; }
    for (i = 63; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1ull);
        if (r >= d) { r -= d; q |= (1ull << i); }
    }
    if (rem) *rem = r;
    return q;
}
u64 __udivdi3(u64 n, u64 d) { return __udivmoddi4(n, d, 0); }
u64 __umoddi3(u64 n, u64 d) { u64 r; __udivmoddi4(n, d, &r); return r; }

__attribute__((naked)) void __aeabi_uldivmod(void)
{
    __asm__ volatile(
        "push {r11, lr}\n"
        "sub  sp, sp, #16\n"
        "add  r12, sp, #8\n"
        "str  r12, [sp]\n"
        "bl   __udivmoddi4\n"
        "ldr  r2, [sp, #8]\n"
        "ldr  r3, [sp, #12]\n"
        "add  sp, sp, #16\n"
        "pop  {r11, pc}\n");
}

/* con signo: cociente en r0:r1 y resto (con el signo del dividendo) en r2:r3 */
typedef long long s64;
s64 mib1_divmoddi4(s64 n, s64 d, s64 *rem)
{
    u64 r, q = __udivmoddi4(n < 0 ? 0 - (u64)n : (u64)n, d < 0 ? 0 - (u64)d : (u64)d, &r);
    *rem = n < 0 ? (s64)(0 - r) : (s64)r;
    return (n < 0) != (d < 0) ? (s64)(0 - q) : (s64)q;
}
__attribute__((naked)) void __aeabi_ldivmod(void)
{
    __asm__ volatile(
        "push {r11, lr}\n"
        "sub  sp, sp, #16\n"
        "add  r12, sp, #8\n"
        "str  r12, [sp]\n"
        "bl   mib1_divmoddi4\n"
        "ldr  r2, [sp, #8]\n"
        "ldr  r3, [sp, #12]\n"
        "add  sp, sp, #16\n"
        "pop  {r11, pc}\n");
}
/* enteros de 64 bits <-> double (los usa la plist binaria) */
double __aeabi_ul2d(u64 v) { return (double)(u32)(v >> 32) * 4294967296.0 + (double)(u32)v; }
double __aeabi_l2d(s64 v) { return v < 0 ? -__aeabi_ul2d(0 - (u64)v) : __aeabi_ul2d((u64)v); }
u64 __aeabi_d2ulz(double x) { u32 h; if (!(x > 0)) return 0; h = (u32)(x / 4294967296.0); return (u64)h << 32 | (u32)(x - (double)h * 4294967296.0); }
s64 __aeabi_d2lz(double x) { return x < 0 ? -(s64)__aeabi_d2ulz(-x) : (s64)__aeabi_d2ulz(x); }
