/* SPDX-License-Identifier: GPL-3.0-or-later
 * Lo que pide FFmpeg (compilado con las cabeceras de glibc) y no hay en la MMI. Casi todo es para cosas que el
 * descodificador H.264 no usa nunca (fechas, ficheros, numero de procesadores): basta con que existan. */
#include "mini_libc.h"
typedef unsigned int u32;
static int g_errno;
void *stderr;                                                        /* los avisos van por av_log_set_callback */
int *__errno_location(void) { return &g_errno; }
u32 getauxval(u32 t) { (void)t; return 0; }
int sched_getaffinity(int p, size_t n, void *m) { (void)p; (void)n; (void)m; return -1; }
int __sched_cpucount(size_t n, const void *m) { (void)n; (void)m; return 1; }
int __clock_gettime64(int r, void *t) { (void)r; memset(t, 0, 16); return -1; }
int __gettimeofday64(void *t, void *z) { (void)z; memset(t, 0, 16); return -1; }
int __nanosleep64(const void *a, void *b) { (void)a; (void)b; return -1; }
void *__gmtime64_r(const void *a, void *b) { (void)a; (void)b; return NULL; }
void *__localtime64_r(const void *a, void *b) { (void)a; (void)b; return NULL; }
long long __mktime64(void *a) { (void)a; return -1; }
int __fcntl_time64(int f, int c, ...) { (void)f; (void)c; return -1; }
int open64(const char *f, int m, ...) { (void)f; (void)m; return -1; }
void *fopen64(const char *f, const char *m) { (void)f; (void)m; return NULL; }
int mkstemp64(char *f) { (void)f; return -1; }
int __isoc99_sscanf(const char *s, const char *f, ...) { (void)s; (void)f; return 0; }
int __xpg_strerror_r(int e, char *b, size_t n) { (void)e; if (n) b[0] = 0; return 0; }
/* de otros descodificadores que esta version enlaza aunque no se pidan */
void ff_aom_uninit_film_grain_params(void *s) { (void)s; }
int raise(int s) { (void)s; __builtin_trap(); }                      /* dividir por cero */
/* numeros: solo los que se usan al preparar el descodificador */
double fabs(double x) { return x < 0 ? -x : x; }
double trunc(double x) { return fabs(x) < 4503599627370496.0 ? (double)(long long)x : x; }
double floor(double x) { double t = trunc(x); return t > x ? t - 1 : t; }
double ceil(double x) { double t = trunc(x); return t < x ? t + 1 : t; }
double round(double x) { return x < 0 ? -floor(0.5 - x) : floor(x + 0.5); }
long long llrint(double x) { double f = floor(x), d = x - f; long long n = (long long)f; return d > 0.5 || (d == 0.5 && (n & 1)) ? n + 1 : n; }
double scalbn(double x, int n) { while (n > 0) { x *= 2; n--; } while (n < 0) { x /= 2; n++; } return x; }
double frexp(double x, int *e) { *e = 0; if (x == 0) return x; while (fabs(x) >= 1) { x /= 2; ++*e; } while (fabs(x) < 0.5) { x *= 2; --*e; } return x; }
/* y los del interprete de formulas de FFmpeg, que aqui no se usa: si alguien los llama, que se note */
#define NUNCA1(f) double f(double x) { (void)x; __builtin_trap(); }
#define NUNCA2(f) double f(double x, double y) { (void)x; (void)y; __builtin_trap(); }
NUNCA1(acos) NUNCA1(asin) NUNCA1(atan) NUNCA1(cos) NUNCA1(cosh) NUNCA1(exp) NUNCA1(exp2) NUNCA1(log) NUNCA1(sin) NUNCA1(sinh) NUNCA1(tan) NUNCA1(tanh)
NUNCA2(atan2) NUNCA2(fmod) NUNCA2(hypot) NUNCA2(pow)
void sincos(double x, double *s, double *c) { (void)x; (void)s; (void)c; __builtin_trap(); }
