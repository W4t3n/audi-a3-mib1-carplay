/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - dsi_teclas: ruleta y botones de la MMI, leidos del servicio dsi.keypanel.DSIKeyPanel.
 *
 * Es un cliente mas del RCC (MIBRoot, 10.0.0.16:21400), al lado del menu de Audi: no lo para, no lo
 * reinicia y no cambia nada; solo pide avisos. Todo va por UNA conexion TCP:
 *   trama = [longitud u32 BE][tipo u8][datos]     la longitud cuenta el tipo y los datos
 *   -> 00 INIT            revision u8, agente u16, epoca u16
 *   <- 01 ANNOUNCE        agente u16, serializador u8, epoca u16
 *   -> 02 SET_FEATURE     01 (numeros en big-endian)
 *   -> 0c CREATE_RRSTUB   agente u16, proxy u16, UUID servicio + instancia u32,
 *                         UUID respuesta + instancia u32, stub de respuesta u16
 *   <- 0d RRSTUB_CREATED  proxy u16, stub u16, proxy de respuesta u16
 *   -> 07 PROXY_ALIVE     stub u16                 (hay que mandarlo enseguida: el RCC lo espera)
 *   -> 06 CALL            stub u16, metodo u16, argumentos     setNotification
 *   <- 06 CALL            stub de respuesta u16, metodo u16, argumentos     updateKey / updateEncoder
 *
 * De donde sale: UUID, metodos y numeros de tecla, del analisis de nuestra MMI. El orden de los
 * mensajes, contrastado con mhi2-myaudi-dsi (binarybase, MIT), que lo usa en un Audi MIB2 High, y con
 * el emulador mlb-evo/qemu. El codigo es propio.
 *
 * C99 puro, sin sistema operativo: los bytes entran por dsit_recibe() y salen por cb.envia(). */
#ifndef DSI_TECLAS_H
#define DSI_TECLAS_H
#include <stdint.h>

#define DSIT_IP      "10.0.0.16"
#define DSIT_PUERTO  21400
#define DSIT_AGENTE  503        /* "testclient": hueco de pruebas, libre en framework.json */

enum { DSIT_T_PREV = 10, DSIT_T_BACK = 13, DSIT_T_NEXT = 14, DSIT_T_TUN = 15, DSIT_T_RULETA = 16,
       DSIT_T_VOLUMEN = 17, DSIT_T_MENU = 78 };
enum { DSIT_SOLTADA = 0, DSIT_PULSADA = 1, DSIT_DOBLE = 2, DSIT_LARGA = 3 };

typedef enum { DSIT_PARADO, DSIT_SALUDANDO, DSIT_SALUDADO, DSIT_PIDIENDO, DSIT_CON_SERVICIO,
               DSIT_ESCUCHANDO, DSIT_ERROR } dsit_estado;
/* hasta donde llegar: permite probar en el coche paso a paso */
typedef enum { DSIT_HASTA_SALUDO, DSIT_HASTA_SERVICIO, DSIT_HASTA_AVISOS } dsit_meta;

typedef struct {
    int giro;                   /* 1 = giro (valor: clics, + derecha, - izquierda); 0 = boton (valor: estado) */
    int panel, tecla, valor, validez;
    int inicial;                /* valor que manda el RCC al apuntarse: no lo ha tocado nadie */
} dsit_evento;

typedef struct {
    void *user;
    int  (*envia)(void *user, const uint8_t *b, unsigned n);                       /* 0 si ok */
    void (*evento)(void *user, const dsit_evento *e);
    void (*traza)(void *user, char sentido, const uint8_t *m, unsigned n);         /* '>' o '<'; opcional */
    void (*aviso)(void *user, unsigned metodo, const uint8_t *args, unsigned n);   /* lo que mande otro servicio, sin interpretar */
} dsit_cb;

/* De que servicio se quieren avisos. Todos hablan igual; cambian los nombres (UUID) y los numeros.
 * DSIT_COCHE: dsi.generalvehiclestates.DSIGeneralVehicleStates, que tambien da el RCC. En MIB1 no existe el aviso de
 * marcha atras (llego con MIB2), pero si el de la ayuda de aparcamiento, que se enciende al meterla. Numeros: los del
 * MIB2 (esquema de mlb-evo/qemu); la lista de avisos de nuestro MIBRoot es la misma que la de la primera version. */
typedef struct { uint8_t uuid[16], resp[16]; unsigned met_uno; int natr, atr[4]; } dsit_servicio;
extern const dsit_servicio DSIT_TECLADO, DSIT_COCHE;
#define DSIT_COCHE_APARCA 7      /* metodo updateAcousticParkingSystem(bool activo u8, validez i32) */
#define DSIT_AGENTE2     506     /* "vdetestservice": otro hueco de pruebas, para la segunda conexion */

typedef struct {
    dsit_cb cb;
    dsit_estado estado;
    dsit_meta meta;
    const dsit_servicio *serv;  /* dsit_inicia pone DSIT_TECLADO; se puede cambiar antes de empezar */
    int agente, con_lista;      /* con_lista: pedir los avisos con setNotification(int[]) */
    int revision, epoca;        /* del saludo; dsit_inicia pone las normales y se pueden cambiar antes de empezar */
    unsigned stub;
    const char *error;          /* por que se paro, si estado == DSIT_ERROR */
    unsigned avisos;            /* llamadas recibidas del servicio, incluidos los valores iniciales */
    uint8_t buf[4096];
    unsigned lleno;
} dsit;

void dsit_inicia(dsit *d, const dsit_cb *cb, int agente, dsit_meta meta, int con_lista);
int  dsit_empieza(dsit *d);                                   /* manda INIT. 0 si ok */
int  dsit_recibe(dsit *d, const uint8_t *b, unsigned n);      /* trozos de cualquier tamano. -1 si hay que cerrar */

const char *dsit_nombre_tecla(int tecla);

/* De evento de la MMI a orden de CarPlay (ckl_cmd). Devuelve cuantas veces hay que mandarla (0: nada).
 * Guarda si la ruleta esta pulsada, para no mandar nunca un "soltar" sin su "pulsar". */
typedef struct { int pulsada; } dsit_mapa;
int dsit_a_carplay(dsit_mapa *m, const dsit_evento *e, uint32_t *orden);
#endif
