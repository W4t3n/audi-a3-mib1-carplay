/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ckl_session.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HEARTBEAT_MS     2000u
#define FRAME_REQ_MS     5000u  /* CarPlay: pedir IDR periódicamente */
#define WIFI_CONNECT_MS  1000u  /* tras el arranque */
#define RX_CHUNK         (64u * 1024u)

static void logf_(ckl_session *s, const char *fmt, ...)
{
    char line[256];
    va_list ap;
    if (!s->cb.on_log)
        return;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    s->cb.on_log(s->user, line);
}

void ckl_config_defaults(ckl_config *c)
{
    memset(c, 0, sizeof *c);
    /* 800x480 es un buen punto de partida para la pantalla del A3 8V
     * (se ajustará cuando conozcamos el decodificador de la MMI). */
    c->width = 800;
    c->height = 480;
    c->fps = 30;
    c->dpi = 160;
    c->packet_max = 49152;
    c->media_delay_ms = 300;
    c->wifi_5g = 1;
    c->box_name = "MIB1-CarPlay";
}

static int tx(ckl_session *s, const uint8_t *buf, size_t n)
{
    int rc;
    if (n == 0) {
        s->tx_errors++;
        return -1;
    }
    rc = s->t.write(s->t.ctx, buf, n, 1000);
    if (rc < 0) {
        s->tx_errors++;
        logf_(s, "tx error %d (tipo 0x%02x)", rc, buf[8]);
    }
    return rc;
}

int ckl_session_send_command(ckl_session *s, uint32_t cmd)
{
    uint8_t b[CKL_HDR_LEN + 4];
    return tx(s, b, ckl_build_command(b, sizeof b, cmd));
}

int ckl_session_send_touch(ckl_session *s, ckl_touch_action a, float x, float y)
{
    uint8_t b[CKL_HDR_LEN + 16];
    return tx(s, b, ckl_build_touch(b, sizeof b, a, x, y));
}

int ckl_session_send_mic(ckl_session *s, const int16_t *pcm, size_t samples)
{
    /* payload: decode_type=5 (16 kHz mono), volumen 0.0, audio_type=3, PCM */
    size_t plen = 12 + samples * 2;
    size_t total = CKL_HDR_LEN + plen;
    uint8_t *b;
    int rc;
    if (plen > CKL_MAX_PAYLOAD)
        return -1;
    b = (uint8_t *)malloc(total);
    if (!b)
        return -1;
    ckl_hdr_encode(b, CKL_MSG_AUDIO, (uint32_t)plen);
    memset(b + CKL_HDR_LEN, 0, 12);
    b[CKL_HDR_LEN + 0] = 5;
    b[CKL_HDR_LEN + 8] = 3;
    memcpy(b + CKL_HDR_LEN + 12, pcm, samples * 2); /* asume CPU little-endian (ARM/x86) */
    rc = tx(s, b, total);
    free(b);
    return rc;
}

int ckl_session_init(ckl_session *s, const ckl_transport *t, const ckl_config *cfg,
                     const ckl_callbacks *cb, void *user)
{
    memset(s, 0, sizeof *s);
    s->t = *t;
    if (cfg)
        s->cfg = *cfg;
    else
        ckl_config_defaults(&s->cfg);
    if (cb)
        s->cb = *cb;
    s->user = user;
    s->rxcap = RX_CHUNK;
    s->rxbuf = (uint8_t *)malloc(s->rxcap);
    if (!s->rxbuf)
        return -1;
    if (ckl_reader_init(&s->reader, 512 * 1024) != 0) {
        free(s->rxbuf);
        s->rxbuf = NULL;
        return -1;
    }
    return 0;
}

void ckl_session_free(ckl_session *s)
{
    ckl_reader_free(&s->reader);
    free(s->rxbuf);
    s->rxbuf = NULL;
}

int ckl_session_start(ckl_session *s, uint64_t now_ms)
{
    uint8_t b[512];
    ckl_open_cfg oc;
    const char *name = s->cfg.box_name ? s->cfg.box_name : "MIB1-CarPlay";
    size_t nlen = strlen(name);
    int rc = 0;

    if (nlen > 16)
        nlen = 16;

    oc.width = s->cfg.width;
    oc.height = s->cfg.height;
    oc.fps = s->cfg.fps;
    oc.format = 5;
    oc.packet_max = s->cfg.packet_max;
    oc.ibox_version = 2;
    oc.phone_work_mode = 2;

    rc |= tx(s, b, ckl_build_file_u32(b, sizeof b, CKL_FILE_DPI, s->cfg.dpi));
    rc |= tx(s, b, ckl_build_open(b, sizeof b, &oc));
    rc |= tx(s, b, ckl_build_file_u32(b, sizeof b, CKL_FILE_NIGHT_MODE, s->cfg.night_mode ? 1 : 0));
    rc |= tx(s, b, ckl_build_file_u32(b, sizeof b, CKL_FILE_HAND_DRIVE, s->cfg.right_hand_drive ? 1 : 0));
    rc |= tx(s, b, ckl_build_file_u32(b, sizeof b, CKL_FILE_CHARGE_MODE, 1));
    rc |= tx(s, b, ckl_build_file(b, sizeof b, CKL_FILE_BOX_NAME, name, (uint32_t)nlen));
    rc |= tx(s, b, ckl_build_box_settings(b, sizeof b, s->cfg.media_delay_ms, now_ms,
                                          s->cfg.width, s->cfg.height));
    rc |= ckl_session_send_command(s, CKL_CMD_WIFI_ENABLE);
    rc |= ckl_session_send_command(s, s->cfg.wifi_5g ? CKL_CMD_WIFI_5G : CKL_CMD_WIFI_24G);
    rc |= ckl_session_send_command(s, s->cfg.mic_on_box ? CKL_CMD_MIC_BOX : CKL_CMD_MIC_HOST);
    rc |= ckl_session_send_command(s, CKL_CMD_AUDIO_TO_PHONE_OFF);

    s->start_ms = now_ms;
    s->last_heartbeat_ms = now_ms;
    s->last_frame_ms = now_ms;
    s->wifi_connect_sent = 0;
    logf_(s, "arranque enviado: %ux%u@%u dpi=%u", (unsigned)oc.width,
          (unsigned)oc.height, (unsigned)oc.fps, (unsigned)s->cfg.dpi);
    return rc < 0 ? -1 : 0;
}

static void dispatch(void *user, const ckl_hdr *h, const uint8_t *p)
{
    ckl_session *s = (ckl_session *)user;
    uint32_t v;
    int wifi;

    switch (h->type) {
    case CKL_MSG_VIDEO: {
        ckl_video vid;
        if (ckl_parse_video(p, h->len, &vid) == 0 && s->cb.on_video)
            s->cb.on_video(s->user, &vid);
        break;
    }
    case CKL_MSG_AUDIO: {
        ckl_audio a;
        if (ckl_parse_audio(p, h->len, &a) == 0 && s->cb.on_audio)
            s->cb.on_audio(s->user, &a);
        break;
    }
    case CKL_MSG_PLUGGED:
        if (ckl_parse_plugged(p, h->len, &v, &wifi) == 0) {
            s->phone_type = v;
            logf_(s, "telefono conectado: tipo=%u wifi=%d", (unsigned)v, wifi);
            if (s->cb.on_plugged)
                s->cb.on_plugged(s->user, v, wifi);
        }
        break;
    case CKL_MSG_UNPLUGGED:
        s->phone_type = 0;
        logf_(s, "telefono desconectado");
        if (s->cb.on_unplugged)
            s->cb.on_unplugged(s->user);
        break;
    case CKL_MSG_COMMAND:
        if (ckl_parse_u32(p, h->len, &v) == 0 && s->cb.on_command)
            s->cb.on_command(s->user, v);
        break;
    case CKL_MSG_PHASE:
        if (ckl_parse_u32(p, h->len, &v) == 0) {
            logf_(s, "fase %u", (unsigned)v);
            if (s->cb.on_phase)
                s->cb.on_phase(s->user, v);
        }
        break;
    default:
        if (s->cb.on_other)
            s->cb.on_other(s->user, h, p);
        break;
    }
}

int ckl_session_poll(ckl_session *s, uint64_t now_ms, int timeout_ms)
{
    int n, delivered = 0;

    n = s->t.read(s->t.ctx, s->rxbuf, s->rxcap, timeout_ms);
    if (n < 0)
        return n;
    if (n > 0) {
        delivered = ckl_reader_feed(&s->reader, s->rxbuf, (size_t)n, dispatch, s);
        if (delivered < 0)
            return -1;
    }

    if (!s->wifi_connect_sent && now_ms - s->start_ms >= WIFI_CONNECT_MS) {
        ckl_session_send_command(s, CKL_CMD_WIFI_CONNECT);
        s->wifi_connect_sent = 1;
    }
    if (now_ms - s->last_heartbeat_ms >= HEARTBEAT_MS) {
        uint8_t b[CKL_HDR_LEN];
        tx(s, b, ckl_build_empty(b, sizeof b, CKL_MSG_HEARTBEAT));
        s->last_heartbeat_ms = now_ms;
    }
    if (s->phone_type == CKL_PHONE_CARPLAY && now_ms - s->last_frame_ms >= FRAME_REQ_MS) {
        ckl_session_send_command(s, CKL_CMD_FRAME);
        s->last_frame_ms = now_ms;
    }
    return delivered;
}
