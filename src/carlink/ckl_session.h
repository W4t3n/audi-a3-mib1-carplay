/* SPDX-License-Identifier: GPL-3.0-or-later
 * Sesión con el adaptador: secuencia de arranque, latido, petición periódica
 * de fotograma completo y reparto de mensajes a callbacks.
 *
 * Modelo de uso (un solo hilo):
 *     ckl_session_init(&s, &transporte, &cfg, &callbacks, usuario);
 *     ckl_session_start(&s, ahora_ms);
 *     for (;;) ckl_session_poll(&s, ahora_ms, 50);
 * Si se llama a ckl_session_send_*() desde otro hilo, el transporte debe
 * serializar las escrituras. */
#ifndef CKL_SESSION_H
#define CKL_SESSION_H

#include "ckl_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Transporte abstracto: USB con libusb (PC), io-usb (QNX), fichero, pruebas... */
typedef struct {
    void *ctx;
    /* Escribe todo el buffer. Devuelve 0 o <0 en error. */
    int (*write)(void *ctx, const uint8_t *data, size_t len, int timeout_ms);
    /* Lee hasta len bytes. Devuelve bytes leídos, 0 si venció el tiempo, <0 en error. */
    int (*read)(void *ctx, uint8_t *data, size_t len, int timeout_ms);
} ckl_transport;

typedef struct {
    uint32_t width, height, fps, dpi;
    uint32_t packet_max;
    uint32_t media_delay_ms;
    int      night_mode;
    int      right_hand_drive;
    int      wifi_5g;
    int      mic_on_box;        /* micrófono del adaptador en vez del coche */
    const char *box_name;       /* nombre visible en el iPhone (máx. 16) */
} ckl_config;

typedef struct {
    void (*on_video)(void *user, const ckl_video *v);
    void (*on_audio)(void *user, const ckl_audio *a);
    void (*on_plugged)(void *user, uint32_t phone_type, int wifi);
    void (*on_unplugged)(void *user);
    void (*on_command)(void *user, uint32_t cmd);
    void (*on_phase)(void *user, uint32_t phase);
    /* Cualquier otro mensaje (Bluetooth, versión, metadatos...). */
    void (*on_other)(void *user, const ckl_hdr *h, const uint8_t *payload);
    void (*on_log)(void *user, const char *msg);
} ckl_callbacks;

typedef struct {
    ckl_transport t;
    ckl_config cfg;
    ckl_callbacks cb;
    void *user;
    ckl_reader reader;
    uint8_t *rxbuf;
    size_t rxcap;
    uint64_t last_heartbeat_ms;
    uint64_t last_frame_ms;
    uint64_t start_ms;
    int wifi_connect_sent;
    uint32_t phone_type; /* 0 = ninguno */
    uint32_t tx_errors;
} ckl_session;

void ckl_config_defaults(ckl_config *c);

int  ckl_session_init(ckl_session *s, const ckl_transport *t, const ckl_config *cfg,
                      const ckl_callbacks *cb, void *user);
void ckl_session_free(ckl_session *s);
/* Envía la secuencia de arranque. */
int  ckl_session_start(ckl_session *s, uint64_t now_ms);
/* Lee lo disponible (espera hasta timeout_ms), reparte mensajes y hace las
 * tareas periódicas. Devuelve mensajes recibidos o <0 en error de transporte. */
int  ckl_session_poll(ckl_session *s, uint64_t now_ms, int timeout_ms);

int  ckl_session_send_command(ckl_session *s, uint32_t cmd);
int  ckl_session_send_touch(ckl_session *s, ckl_touch_action a, float x, float y);
/* PCM 16 bits del micrófono del coche (llamadas, Siri). */
int  ckl_session_send_mic(ckl_session *s, const int16_t *pcm, size_t samples);

#ifdef __cplusplus
}
#endif
#endif
