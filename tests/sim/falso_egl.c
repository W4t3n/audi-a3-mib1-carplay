/* SPDX-License-Identifier: GPL-3.0-or-later
 * libEGL.so + libKD.so + libGLESv2.so de mentira (PC): comprueban orden y argumentos */
#include <string.h>
static int ini, tam, tit, real, cur; static char x;
int kdInitializeNV(void) { ini = 1; return 0; }
int kdGetError(void) { return 0; }
int kdPumpEvents(void) { return 0; }
static int abiertas;
void *kdCreateWindow(void *d, void *c, void *u) { abiertas++; (void)u; return ini && d && c ? &x : 0; }
int kdSetWindowPropertyiv(void *w, int p, const int *v) { (void)w; if (p != 66 || v[0] != 800) return -1; tam = 1; return 0; }
int kdSetWindowPropertycv(void *w, int p, const char *s) { (void)w; if (p != 69 || strlen(s) > 15) return -1; tit = 1; return 0; }
int kdRealizeWindow(void *w, void **n) { (void)w; if (!tam || !tit) return -1; *n = &x; real = 1; return 0; }
extern void abort(void);
int kdDestroyWindow(void *w) { (void)w; if (--abiertas < 0) abort(); return 0; }   /* cerrar de mas = fallo, como en el coche */
void *eglGetDisplay(void *n) { (void)n; return &x; }
int eglInitialize(void *d, int *a, int *b) { (void)d; *a = 1; *b = 4; return 1; }
int eglTerminate(void *d) { (void)d; return 1; }
int eglGetError(void) { return 0x3000; }
const char *eglQueryString(void *d, int n) { (void)d; (void)n; return "falso"; }
int eglGetConfigs(void *d, void *c, int s, int *n) { (void)d; (void)c; (void)s; *n = 7; return 1; }
int eglChooseConfig(void *d, const int *a, void **c, int s, int *n) { (void)d; (void)a; (void)s; *c = &x; *n = 1; return 1; }
void *eglCreateWindowSurface(void *d, void *c, void *n, const int *a) { (void)d; (void)c; (void)a; return n && real ? &x : 0; }
void *eglCreateContext(void *d, void *c, void *s, const int *a) { (void)d; (void)c; (void)s; return a[0] == 0x3098 ? &x : 0; }
int eglMakeCurrent(void *d, void *a, void *b, void *c) { (void)d; (void)b; cur = a && c; return 1; }
int eglSwapBuffers(void *d, void *s) { (void)d; return cur && s; }
int eglDestroySurface(void *d, void *s) { (void)d; (void)s; return 1; }
int eglDestroyContext(void *d, void *s) { (void)d; (void)s; return 1; }
void glClearColor(float r, float g, float b, float a) { (void)r; (void)g; (void)b; (void)a; }
void glClear(unsigned m) { (void)m; }
/* el resto de OpenGL ES que enlaza ver_video.c: aqui solo tiene que existir */
#define V(n) void gl##n(void) {}
#define Z(n) int gl##n(void) { return 0; }
V(Scissor) V(Enable) V(Disable) V(Viewport) V(GenTextures) V(BindTexture) V(ActiveTexture) V(TexParameteri) V(PixelStorei)
V(TexImage2D) V(TexSubImage2D) V(ShaderSource) V(CompileShader) V(GetShaderInfoLog) V(AttachShader)
V(BindAttribLocation) V(LinkProgram) V(GetProgramInfoLog) V(UseProgram) V(Uniform1i) V(VertexAttribPointer)
V(EnableVertexAttribArray) V(DrawArrays) V(ReadPixels) Z(GetError) Z(GetUniformLocation) Z(GetString)
int glCreateShader(void) { return 1; }
int glCreateProgram(void) { return 1; }
void glGetShaderiv(unsigned s, unsigned q, int *v) { (void)s; (void)q; *v = 1; }
void glGetProgramiv(unsigned s, unsigned q, int *v) { (void)s; (void)q; *v = 1; }
