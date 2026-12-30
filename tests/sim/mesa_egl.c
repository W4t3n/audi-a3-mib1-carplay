/* SPDX-License-Identifier: GPL-3.0-or-later
 * libEGL.so + libKD.so para PC sobre Mesa (sin pantalla): la "ventana" es un pbuffer real, asi se
 * prueban los shaders de verdad. SIM_PPM=<prefijo> guarda una de cada SIM_CADA (100) imagenes. */
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void *E, *D; static int ini, tam, tit, n;
#define R(n) dlsym(E ? E : (E = dlopen("libEGL.so.1", RTLD_NOW)), n)
int kdInitializeNV(void) { ini = 1; return 0; }
int kdGetError(void) { return 0; }
int kdPumpEvents(void) { return 0; }
static int abiertas;
void *kdCreateWindow(void *d, void *c, void *u) { (void)u; D = c; abiertas++; return ini && d && c ? &D : 0; }
int kdSetWindowPropertyiv(void *w, int p, const int *v) { (void)w; return p == 66 && v[0] == 800 && v[1] == 480 ? tam = 1, 0 : -1; }
int kdSetWindowPropertycv(void *w, int p, const char *s) { (void)w; return p == 69 && atoi(s) && strlen(s) < 16 ? tit = 1, 0 : -1; }
int kdRealizeWindow(void *w, void **h) { (void)w; *h = &D; return tam && tit ? 0 : -1; }
extern void abort(void);
static int abiertas;
int kdDestroyWindow(void *w) { (void)w; if (--abiertas < 0) abort(); return 0; }   /* dos veces = fallo, como en el coche */
void *eglGetDisplay(void *x) { void *(*f)(unsigned, void *, void *) = R("eglGetPlatformDisplay"); (void)x; return f(0x31DD, 0, 0); }
int eglInitialize(void *d, int *a, int *b) { int (*f)(void *, int *, int *) = R("eglInitialize"); return f(d, a, b); }
int eglTerminate(void *d) { int (*f)(void *) = R("eglTerminate"); return f(d); }
int eglGetError(void) { int (*f)(void) = R("eglGetError"); return f(); }
const char *eglQueryString(void *d, int q) { const char *(*f)(void *, int) = R("eglQueryString"); return f(d, q); }
int eglGetConfigs(void *d, void *c, int s, int *k) { int (*f)(void *, void *, int, int *) = R("eglGetConfigs"); return f(d, c, s, k); }
int eglChooseConfig(void *d, const int *a, void **c, int s, int *k)
{ int (*f)(void *, const int *, void **, int, int *) = R("eglChooseConfig"); int b[32], i; for (i = 0; a[i] != 0x3038; i += 2) { b[i] = a[i]; b[i + 1] = a[i] == 0x3033 ? 1 : a[i + 1]; } b[i] = 0x3038; return f(d, b, c, s, k); }
void *eglCreateWindowSurface(void *d, void *c, void *h, const int *a)
{ void *(*f)(void *, void *, const int *) = R("eglCreatePbufferSurface"); static const int t[] = { 0x3057, 800, 0x3056, 480, 0x3038 }; (void)a; return h ? f(d, c, t) : 0; }
void *eglCreateContext(void *d, void *c, void *s, const int *a)
{ int (*b)(unsigned) = R("eglBindAPI"); void *(*f)(void *, void *, void *, const int *) = R("eglCreateContext"); b(0x30A0); return f(d, c, s, a); }
int eglMakeCurrent(void *d, void *a, void *b, void *c) { int (*f)(void *, void *, void *, void *) = R("eglMakeCurrent"); return f(d, a, b, c); }
int eglDestroySurface(void *d, void *s) { int (*f)(void *, void *) = R("eglDestroySurface"); return f(d, s); }
int eglDestroyContext(void *d, void *s) { int (*f)(void *, void *) = R("eglDestroyContext"); return f(d, s); }
int eglSwapBuffers(void *d, void *s)
{
    void (*rp)(int, int, int, int, unsigned, unsigned, void *) = dlsym(dlopen("libGLESv2.so.2", RTLD_NOW), "glReadPixels");
    const char *p = getenv("SIM_PPM"); (void)d; (void)s;
    if (p && n % (getenv("SIM_CADA") ? atoi(getenv("SIM_CADA")) : 100) == 0) {
        static unsigned char b[800 * 480 * 4]; char r[256]; FILE *f; int x, y;
        rp(0, 0, 800, 480, 0x1908, 0x1401, b); snprintf(r, sizeof r, "%s%04d.ppm", p, n); f = fopen(r, "wb"); fprintf(f, "P6\n800 480\n255\n");
        for (y = 479; y >= 0; y--) for (x = 0; x < 800; x++) fwrite(b + (y * 800 + x) * 4, 1, 3, f);
        fclose(f);
    }
    n++; return 1;
}
