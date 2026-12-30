/* SPDX-License-Identifier: GPL-3.0-or-later
 * Clang compila para ARM EABI las copias/borrados de estructuras como llamadas
 * a __aeabi_memcpy4 / __aeabi_memset4, que la libc.so.3 de QNX 6.5 no exporta
 * (el GCC 4.4 del fabricante genera memcpy/memset normales). Se las damos aqui
 * para poder usar clang en lugar del compilador de QNX.
 * El orden de argumentos de __aeabi_memset es (destino, tamano, byte).
 * Se compila con -fno-builtin: memcpy/memset son las de la libc. */
#include <string.h>

void *__aeabi_memcpy(void *dst, const void *src, size_t n)
{
    return memcpy(dst, src, n);
}
void *__aeabi_memcpy4(void *dst, const void *src, size_t n)
{
    return memcpy(dst, src, n);
}
void *__aeabi_memcpy8(void *dst, const void *src, size_t n)
{
    return memcpy(dst, src, n);
}
void *__aeabi_memmove(void *dst, const void *src, size_t n)
{
    return memmove(dst, src, n);
}
void *__aeabi_memmove4(void *dst, const void *src, size_t n)
{
    return memmove(dst, src, n);
}
void *__aeabi_memmove8(void *dst, const void *src, size_t n)
{
    return memmove(dst, src, n);
}
void *__aeabi_memset(void *dst, size_t n, int c)
{
    return memset(dst, c, n);
}
void *__aeabi_memset4(void *dst, size_t n, int c)
{
    return memset(dst, c, n);
}
void *__aeabi_memset8(void *dst, size_t n, int c)
{
    return memset(dst, c, n);
}
void *__aeabi_memclr(void *dst, size_t n)
{
    return memset(dst, 0, n);
}
void *__aeabi_memclr4(void *dst, size_t n)
{
    return memset(dst, 0, n);
}
void *__aeabi_memclr8(void *dst, size_t n)
{
    return memset(dst, 0, n);
}
