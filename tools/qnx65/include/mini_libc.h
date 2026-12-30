/* SPDX-License-Identifier: GPL-3.0-or-later
 * Declaraciones minimas de la libc de QNX 6.5 (sin cabeceras del SDK).
 * Solo funciones con punteros opacos o tipos basicos, para no depender
 * de la disposicion de estructuras de QNX. */
#ifndef MINI_LIBC_H
#define MINI_LIBC_H
typedef unsigned int size_t;
typedef struct _QNX_FILE FILE;
typedef int pid_t;
#ifndef NULL
#define NULL ((void *)0)
#endif
int printf(const char *, ...);
int fprintf(FILE *, const char *, ...);
int snprintf(char *, size_t, const char *, ...);
int vsnprintf(char *, size_t, const char *, __builtin_va_list);
int puts(const char *);
int fflush(FILE *);
FILE *fopen(const char *, const char *);
int fclose(FILE *);
size_t fread(void *, size_t, size_t, FILE *);
char *fgets(char *, int, FILE *);
long ftell(FILE *);
int fseek(FILE *, long, int);
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
void exit(int);
void _exit(int);
unsigned int alarm(unsigned int);
unsigned int clock(void);          /* CPU gastada por el proceso, en microsegundos */
void sync(void);
void (*signal(int, void (*)(int)))(int);
typedef int pthread_t;
typedef struct { long long opaco[32]; } pthread_attr_t;      /* mayor que la real: solo se pasa su direccion */
int pthread_attr_init(pthread_attr_t *);
int pthread_attr_setstacksize(pthread_attr_t *, size_t);
int pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
int pthread_join(pthread_t, void **);
pid_t getpid(void);
char *getenv(const char *);
unsigned int sleep(unsigned int);
int usleep(unsigned int);
void *memset(void *, int, size_t);
void *memcpy(void *, const void *, size_t);
size_t strlen(const char *);
void *malloc(size_t);
void free(void *);
void *realloc(void *, size_t);
void *memmove(void *, const void *, size_t);
int memcmp(const void *, const void *, size_t);
void *dlopen(const char *, int);
void *dlsym(void *, const char *);
char *dlerror(void);
int dlclose(void *);
int *__get_errno_ptr(void);
#define errno (*__get_errno_ptr())
char *strerror(int);
struct timespec { long tv_sec; long tv_nsec; };
int clock_gettime(int, struct timespec *);
int unlink(const char *);
int read(int, void *, size_t);
int write(int, const void *, size_t);
#define SIG_IGN ((void (*)(int))1)
int close(int);
size_t fwrite(const void *, size_t, size_t, FILE *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
char *strstr(const char *, const char *);
char *strchr(const char *, int);
char *strncpy(char *, const char *, size_t);
char *strcpy(char *, const char *);
void *calloc(size_t, size_t);
#define RTLD_NOW 0x0002
#endif
