/* SPDX-License-Identifier: GPL-3.0-or-later
 * Solo sirve para ENLAZAR: genera un libc.so.3 "vacio" con los nombres de
 * las funciones. En la MMI se usa la libc.so.3 real. No se copia a la MMI. */
#define F(n) void n(void) {}
F(_init_libc) F(exit) F(_exit) F(atexit)
F(printf) F(fprintf) F(sprintf) F(snprintf) F(vsnprintf) F(puts) F(fputs) F(fflush)
F(fopen) F(fclose) F(fwrite) F(fread) F(fgets) F(fseek) F(ftell)
F(open) F(close) F(read) F(write) F(lseek) F(unlink) F(mkdir) F(stat) F(fstat)
F(malloc) F(calloc) F(realloc) F(free)
F(memcpy) F(memset) F(memcmp) F(memmove) F(strlen) F(strcmp) F(strncmp) F(strcpy) F(strncpy) F(strchr) F(strstr) F(strerror)
F(getpid) F(getenv) F(sleep) F(usleep) F(time) F(clock_gettime) F(nanosleep)
F(alarm) F(clock) F(sync) F(pthread_create) F(pthread_join) F(pthread_attr_init) F(pthread_attr_setstacksize) F(dlopen) F(dlsym) F(dlerror) F(dlclose)
F(__get_errno_ptr) F(signal) F(kill)
F(abort) F(fdopen) F(setvbuf) F(isatty) F(strtol) F(strtoul) F(strtoll) F(strtoull) F(strtod) F(strspn) F(strcspn) F(strrchr) F(memchr) F(posix_memalign)
