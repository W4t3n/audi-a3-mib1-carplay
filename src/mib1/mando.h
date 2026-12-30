/* SPDX-License-Identifier: GPL-3.0-or-later
 * El hilo que oye la ruleta y los botones (carplay y espejo). Se incluye en un solo .c, despues de chip.h.
 * El programa tiene que tener al_tecla(). */
#ifndef MANDO_H
#define MANDO_H
#include "../entrada/dsi_teclas.h"
#include "../entrada/dsi_red.h"
static char g_ip[32] = DSIT_IP;
static int g_puerto = DSIT_PUERTO, g_con_ruleta = 1;
static volatile int g_salir;             /* se acabo el tiempo o hubo un fallo grave */
static int g_sd;
static volatile u32 g_teclas, g_ruleta_ok;
static int envia(void *u, const uint8_t *b, unsigned n) { (void)u; return write(g_sd, b, n) == (int)n ? 0 : -1; }
static void al_tecla(void *u, const dsit_evento *e);

/* La MMI no avisa de que se mantiene BACK, solo de pulsar y soltar (visto en el coche, ronda 15): el
 * tiempo se mide aqui. back_tecla(): 1 si ha sido un toque corto (al soltar). back_mantenido(): hay que
 * preguntarlo a menudo; da 1 una vez por cada pulsacion larga, sin esperar a que se suelte. */
#define LARGO_MS 900u
static volatile u32 g_back_t;
static volatile int g_back_largo, g_back_hecho;
static int back_tecla(const dsit_evento *e)
{
    u32 t = g_back_t;
    if (e->valor == DSIT_SOLTADA) {
        g_back_t = 0;
        if (!t || g_back_hecho) return 0;
        if (ya() - t < LARGO_MS) return 1;
        g_back_largo = 1; g_back_hecho = 1;
    } else if (e->valor == DSIT_PULSADA) { g_back_hecho = 0; BARRERA(); t = ya(); g_back_t = t ? t : 1; }
    else if (e->valor == DSIT_LARGA && t && !g_back_hecho) { g_back_hecho = 1; g_back_largo = 1; }
    return 0;
}
static int back_mantenido(void)
{
    u32 t = g_back_t;
    if (t && !g_back_hecho && ya() - t >= LARGO_MS) { g_back_hecho = 1; g_back_largo = 1; }
    if (!g_back_largo) return 0;
    g_back_largo = 0;
    return 1;
}
static void *hilo_ruleta(void *nada)
{
    static const dsit_cb cb = { NULL, envia, al_tecla, NULL };
    static dsit d;
    static u8 b[1024];
    const char *por = "";
    int n, i;
    (void)nada;
    for (i = 0; !g_salir; i++) {
        g_sd = dsir_conecta(g_ip, g_puerto, &por);
        if (g_sd >= 0) {
            dsit_inicia(&d, &cb, DSIT_AGENTE, DSIT_HASTA_AVISOS, 0);
            if (!dsit_empieza(&d))
                while ((n = read(g_sd, b, sizeof b)) > 0 && !dsit_recibe(&d, b, (unsigned)n)) if (d.estado == DSIT_ESCUCHANDO) g_ruleta_ok = 1;
            por = d.error ? d.error : "el RCC ha cerrado la conexion";
            close(g_sd);
        }
        if (i < 5) LOG("%7u ms  RULETA: %s\n", ya(), por);
        for (n = 0; n < (i < 5 ? 20 : 300) && !g_salir; n++) espera_ms(100);     /* al principio cada 2 s; luego cada 30 */
    }
    return NULL;
}

/* entiende "ruleta=no" y "ruleta=ip:puerto"; 1 si el argumento era suyo */
static int arg_ruleta(const char *a)
{
    const char *p = a + 7;
    int k;
    if (strncmp(a, "ruleta=", 7)) return 0;
    if (!strcmp(p, "no")) { g_con_ruleta = 0; return 1; }
    for (k = 0; p[k] && p[k] != ':' && k < 31; k++) g_ip[k] = p[k];
    g_ip[k] = 0;
    if (p[k] == ':') g_puerto = entero(p + k + 1);
    return 1;
}
#endif
