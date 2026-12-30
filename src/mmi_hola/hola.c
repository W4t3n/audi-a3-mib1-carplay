/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - hola: primer programa propio para la MMI (MMX, QNX 6.5 ARM).
 * Solo LEE y escribe un informe en la carpeta que se le pase (en la SD).
 * Comprueba: que arranca, printf (incluido double/softfp) y que se pueden
 * cargar las librerias que necesitara el puente CarPlay (USB, red, video). */
#include "mini_libc.h"

static FILE *g_out;

/* los argumentos se evaluan UNA sola vez: antes iban a printf y a fprintf, y un
 * LOG(..., cerrar_ventana()) la cerraba dos veces y bloqueaba la pantalla (22-12-2026) */
#define LOG(...) do { char log_[1200]; snprintf(log_, sizeof log_, __VA_ARGS__); printf("%s", log_); \
    if (g_out) { fprintf(g_out, "%s", log_); fflush(g_out); } } while (0)

static void probar_lib(const char *lib, const char *sym)
{
    void *h = dlopen(lib, RTLD_NOW);
    if (!h) {
        const char *e = dlerror();
        LOG("  %-22s NO  (%s)\n", lib, e ? e : "?");
        return;
    }
    LOG("  %-22s SI  %s=%s\n", lib, sym, dlsym(h, sym) ? "encontrado" : "NO");
    /* no se hace dlclose: algunas librerias no lo soportan bien */
}

int main(int argc, char **argv)
{
    char ruta[256];
    const char *dir = argc > 1 ? argv[1] : "/net/mmx/fs/sda0/mib1_prueba";
    int i;

    snprintf(ruta, sizeof ruta, "%s/hola.txt", dir);
    g_out = fopen(ruta, "w");

    LOG("HOLA desde mib1-carplay (programa propio en la MMI)\n");
    LOG("pid=%d argc=%d\n", (int)getpid(), argc);
    for (i = 0; i < argc; i++)
        LOG("  argv[%d]=%s\n", i, argv[i]);
    LOG("prueba de decimales: %.3f (debe salir 3.142)\n", 3.14159);
    LOG("informe en: %s (%s)\n", ruta, g_out ? "ok" : "NO se pudo crear");

    LOG("librerias:\n");
    probar_lib("libusbdi.so.2", "usbd_connect");
    probar_lib("libsocket.so.3", "socket");
    probar_lib("libsocket.so.2", "socket");
    probar_lib("libscreen.so.1", "screen_create_context");
    probar_lib("libWFD.so.1", "wfdCreateDevice");
    probar_lib("libEGL.so.1", "eglGetDisplay");
    probar_lib("libOpenMAXAL.so", "xaCreateEngine");
    probar_lib("libnvomx.so", "OMX_Init");   /* el ultimo: es el mas pesado */

    LOG("FIN hola\n");
    if (g_out)
        fclose(g_out);
    return 0;
}
