/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay — protocolo de los adaptadores USB "Carlinkit"/"Autokit" (CPC200).
 *
 * Todo el tráfico es una secuencia de mensajes:
 *   cabecera de 16 bytes (little-endian):
 *     u32 magic      = 0x55AA55AA
 *     u32 longitud   = bytes de payload que siguen
 *     u32 tipo       = ckl_msg_type
 *     u32 tipo_check = ~tipo
 *   payload (longitud bytes)
 *
 * Este fichero es puro C99, sin dependencias de SO: se compila igual en Linux
 * (pruebas en PC) y en QNX (MMI). */
#ifndef CKL_PROTO_H
#define CKL_PROTO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CKL_MAGIC        0x55AA55AAu
#define CKL_HDR_LEN      16u
#define CKL_MAX_PAYLOAD  (2u * 1024u * 1024u) /* límite de cordura */

/* Identificadores USB conocidos de los adaptadores. */
#define CKL_USB_VID      0x1314
#define CKL_USB_PID_A    0x1520
#define CKL_USB_PID_B    0x1521

typedef enum {
    CKL_MSG_OPEN            = 0x01, /* host -> adaptador: configuración de pantalla */
    CKL_MSG_PLUGGED         = 0x02, /* adaptador -> host: teléfono conectado */
    CKL_MSG_PHASE           = 0x03,
    CKL_MSG_UNPLUGGED       = 0x04,
    CKL_MSG_TOUCH           = 0x05,
    CKL_MSG_VIDEO           = 0x06,
    CKL_MSG_AUDIO           = 0x07,
    CKL_MSG_COMMAND         = 0x08,
    CKL_MSG_LOGO_TYPE       = 0x09,
    CKL_MSG_BT_ADDRESS      = 0x0A,
    CKL_MSG_BT_PIN          = 0x0C,
    CKL_MSG_BT_NAME         = 0x0D,
    CKL_MSG_WIFI_NAME       = 0x0E,
    CKL_MSG_DISCONNECT      = 0x0F,
    CKL_MSG_BT_PAIRED_LIST  = 0x12,
    CKL_MSG_MANUFACTURER    = 0x14,
    CKL_MSG_CLOSE           = 0x15,
    CKL_MSG_MULTI_TOUCH     = 0x17,
    CKL_MSG_HICAR_LINK      = 0x18,
    CKL_MSG_BOX_SETTINGS    = 0x19,
    CKL_MSG_MEDIA_DATA      = 0x2A,
    CKL_MSG_SEND_FILE       = 0x99,
    CKL_MSG_HEARTBEAT       = 0xAA,
    CKL_MSG_SW_VERSION      = 0xCC
} ckl_msg_type;

/* Valores del mensaje COMMAND (en ambos sentidos). */
typedef enum {
    CKL_CMD_START_RECORD_AUDIO = 1,
    CKL_CMD_STOP_RECORD_AUDIO  = 2,
    CKL_CMD_REQUEST_HOST_UI    = 3,  /* el usuario pulsó "volver al coche" en CarPlay */
    CKL_CMD_SIRI               = 5,
    CKL_CMD_MIC_HOST           = 7,
    CKL_CMD_FRAME              = 12, /* pide un fotograma completo (IDR) */
    CKL_CMD_MIC_BOX            = 15,
    CKL_CMD_NIGHT_ON           = 16,
    CKL_CMD_NIGHT_OFF          = 17,
    CKL_CMD_AUDIO_TO_PHONE_ON  = 22,
    CKL_CMD_AUDIO_TO_PHONE_OFF = 23,
    CKL_CMD_WIFI_24G           = 24,
    CKL_CMD_WIFI_5G            = 25,
    CKL_CMD_LEFT               = 100, /* ruleta a la izquierda */
    CKL_CMD_RIGHT              = 101, /* ruleta a la derecha */
    CKL_CMD_SELECT_DOWN        = 104,
    CKL_CMD_SELECT_UP          = 105,
    CKL_CMD_BACK               = 106,
    CKL_CMD_UP                 = 113,
    CKL_CMD_DOWN               = 114,
    CKL_CMD_HOME               = 200,
    CKL_CMD_PLAY               = 201,
    CKL_CMD_PAUSE              = 202,
    CKL_CMD_PLAY_PAUSE         = 203,
    CKL_CMD_NEXT               = 204,
    CKL_CMD_PREV               = 205,
    CKL_CMD_ACCEPT_CALL        = 300,
    CKL_CMD_REJECT_CALL        = 301,
    CKL_CMD_VIDEO_FOCUS        = 500,
    CKL_CMD_VIDEO_UNFOCUS      = 501,
    CKL_CMD_WIFI_ENABLE        = 1000,
    CKL_CMD_AUTOCONNECT        = 1001,
    CKL_CMD_WIFI_CONNECT       = 1002,
    CKL_CMD_SCANNING           = 1003,
    CKL_CMD_DEVICE_FOUND       = 1004,
    CKL_CMD_DEVICE_NOT_FOUND   = 1005,
    CKL_CMD_CONNECT_FAILED     = 1006,
    CKL_CMD_BT_CONNECTED       = 1007,
    CKL_CMD_BT_DISCONNECTED    = 1008,
    CKL_CMD_WIFI_CONNECTED     = 1009,
    CKL_CMD_WIFI_DISCONNECTED  = 1010,
    CKL_CMD_BT_PAIR_START      = 1011,
    CKL_CMD_WIFI_PAIR          = 1012
} ckl_cmd;

typedef enum {
    CKL_PHONE_ANDROID_MIRROR = 1,
    CKL_PHONE_CARPLAY        = 3,
    CKL_PHONE_IPHONE_MIRROR  = 4,
    CKL_PHONE_ANDROID_AUTO   = 5,
    CKL_PHONE_HICAR          = 6
} ckl_phone_type;

typedef enum {
    CKL_TOUCH_DOWN = 14,
    CKL_TOUCH_MOVE = 15,
    CKL_TOUCH_UP   = 16
} ckl_touch_action;

/* Mensajes de control de audio (payload de AUDIO de 13 bytes). */
typedef enum {
    CKL_AUDIO_OUTPUT_START = 1,  CKL_AUDIO_OUTPUT_STOP = 2,
    CKL_AUDIO_INPUT_CONFIG = 3,
    CKL_AUDIO_CALL_START   = 4,  CKL_AUDIO_CALL_STOP   = 5,
    CKL_AUDIO_NAVI_START   = 6,  CKL_AUDIO_NAVI_STOP   = 7,
    CKL_AUDIO_SIRI_START   = 8,  CKL_AUDIO_SIRI_STOP   = 9,
    CKL_AUDIO_MEDIA_START  = 10, CKL_AUDIO_MEDIA_STOP  = 11,
    CKL_AUDIO_ALERT_START  = 12, CKL_AUDIO_ALERT_STOP  = 13
} ckl_audio_cmd;

/* Rutas de "ficheros" que entiende el adaptador (mensaje SEND_FILE). */
#define CKL_FILE_DPI          "/tmp/screen_dpi"
#define CKL_FILE_NIGHT_MODE   "/tmp/night_mode"
#define CKL_FILE_HAND_DRIVE   "/tmp/hand_drive_mode"
#define CKL_FILE_CHARGE_MODE  "/tmp/charge_mode"
#define CKL_FILE_BOX_NAME     "/etc/box_name"
#define CKL_FILE_ANDROID_MODE "/etc/android_work_mode"

typedef struct {
    uint32_t type;
    uint32_t len;
} ckl_hdr;

typedef struct {
    uint32_t width, height, fps;
    uint32_t format;          /* 5 en todas las implementaciones conocidas */
    uint32_t packet_max;      /* tamaño máx. de transferencia, p. ej. 49152 */
    uint32_t ibox_version;    /* 2 */
    uint32_t phone_work_mode; /* 2 */
} ckl_open_cfg;

typedef struct {
    uint32_t width, height, flags, length, unknown;
    const uint8_t *h264;      /* H.264 Annex-B, apunta dentro del payload */
    size_t h264_len;
} ckl_video;

typedef struct {
    uint32_t decode_type;     /* formato PCM, ver ckl_audio_format() */
    float    volume;
    uint32_t audio_type;      /* 1 = media, 2 = navegación, ... */
    int      command;         /* ckl_audio_cmd o -1 si no es un mensaje de control */
    float    volume_duration; /* solo si has_volume_duration */
    int      has_volume_duration;
    const int16_t *pcm;       /* puede no estar alineado: usar memcpy si hace falta */
    const uint8_t *pcm_bytes;
    size_t pcm_len;           /* en bytes */
} ckl_audio;

typedef struct {
    uint32_t rate;
    uint32_t channels;
} ckl_pcm_format;

/* --- Cabecera --- */
void ckl_hdr_encode(uint8_t out[CKL_HDR_LEN], uint32_t type, uint32_t len);
/* 0 si es válida; -1 magic incorrecto; -2 check de tipo incorrecto; -3 longitud absurda */
int  ckl_hdr_decode(const uint8_t in[CKL_HDR_LEN], ckl_hdr *h);

/* --- Construcción de mensajes ---
 * Todas devuelven el tamaño total escrito (cabecera + payload) o 0 si no cabe. */
size_t ckl_build_empty(uint8_t *buf, size_t cap, uint32_t type);
size_t ckl_build_u32(uint8_t *buf, size_t cap, uint32_t type, uint32_t value);
size_t ckl_build_open(uint8_t *buf, size_t cap, const ckl_open_cfg *cfg);
size_t ckl_build_command(uint8_t *buf, size_t cap, uint32_t cmd);
/* x, y normalizados 0..1 */
size_t ckl_build_touch(uint8_t *buf, size_t cap, ckl_touch_action a, float x, float y);
size_t ckl_build_file(uint8_t *buf, size_t cap, const char *path,
                      const void *data, uint32_t data_len);
size_t ckl_build_file_u32(uint8_t *buf, size_t cap, const char *path, uint32_t v);
size_t ckl_build_box_settings(uint8_t *buf, size_t cap, uint32_t media_delay_ms,
                              uint64_t sync_time_ms, uint32_t aa_w, uint32_t aa_h);

/* --- Lectura de payloads --- 0 si ok, -1 si el payload es demasiado corto. */
int ckl_parse_video(const uint8_t *p, size_t len, ckl_video *out);
int ckl_parse_audio(const uint8_t *p, size_t len, ckl_audio *out);
int ckl_parse_u32(const uint8_t *p, size_t len, uint32_t *out);
/* PLUGGED: tipo de teléfono y, si viene, si hay WiFi (-1 si no viene). */
int ckl_parse_plugged(const uint8_t *p, size_t len, uint32_t *phone, int *wifi);
/* 0 si el decode_type es conocido */
int ckl_audio_format(uint32_t decode_type, ckl_pcm_format *out);

const char *ckl_msg_name(uint32_t type);

/* --- Reensamblado de flujo ---
 * Admite los bytes en trozos de cualquier tamaño (lecturas USB parciales,
 * ficheros de captura, etc.) y entrega mensajes completos. */
typedef void (*ckl_msg_cb)(void *user, const ckl_hdr *h, const uint8_t *payload);

typedef struct {
    uint8_t  hdr_buf[CKL_HDR_LEN];
    size_t   hdr_fill;
    int      have_hdr;
    ckl_hdr  hdr;
    uint8_t *buf;     /* propiedad del lector */
    size_t   cap;
    size_t   fill;
    uint32_t errors;  /* cabeceras inválidas descartadas */
} ckl_reader;

int  ckl_reader_init(ckl_reader *r, size_t initial_cap);
void ckl_reader_free(ckl_reader *r);
/* Devuelve el número de mensajes entregados, o -1 si no hay memoria. */
int  ckl_reader_feed(ckl_reader *r, const uint8_t *data, size_t len,
                     ckl_msg_cb cb, void *user);

#ifdef __cplusplus
}
#endif
#endif
