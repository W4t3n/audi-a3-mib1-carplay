/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ckl_proto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------- utilidades little-endian (independientes del procesador) ---------- */

static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static float get_f32(const uint8_t *p)
{
    uint32_t u = get_u32(p);
    float f;
    memcpy(&f, &u, sizeof f);
    return f;
}

/* ---------- cabecera ---------- */

void ckl_hdr_encode(uint8_t out[CKL_HDR_LEN], uint32_t type, uint32_t len)
{
    put_u32(out + 0, CKL_MAGIC);
    put_u32(out + 4, len);
    put_u32(out + 8, type);
    put_u32(out + 12, ~type);
}

int ckl_hdr_decode(const uint8_t in[CKL_HDR_LEN], ckl_hdr *h)
{
    uint32_t type;
    if (get_u32(in) != CKL_MAGIC)
        return -1;
    type = get_u32(in + 8);
    if (get_u32(in + 12) != (uint32_t)~type)
        return -2;
    h->len = get_u32(in + 4);
    h->type = type;
    if (h->len > CKL_MAX_PAYLOAD)
        return -3;
    return 0;
}

/* ---------- construcción ---------- */

static size_t begin(uint8_t *buf, size_t cap, uint32_t type, size_t payload)
{
    if (payload > CKL_MAX_PAYLOAD || cap < CKL_HDR_LEN + payload)
        return 0;
    ckl_hdr_encode(buf, type, (uint32_t)payload);
    return CKL_HDR_LEN + payload;
}

size_t ckl_build_empty(uint8_t *buf, size_t cap, uint32_t type)
{
    return begin(buf, cap, type, 0);
}

size_t ckl_build_u32(uint8_t *buf, size_t cap, uint32_t type, uint32_t value)
{
    size_t n = begin(buf, cap, type, 4);
    if (n)
        put_u32(buf + CKL_HDR_LEN, value);
    return n;
}

size_t ckl_build_command(uint8_t *buf, size_t cap, uint32_t cmd)
{
    return ckl_build_u32(buf, cap, CKL_MSG_COMMAND, cmd);
}

size_t ckl_build_open(uint8_t *buf, size_t cap, const ckl_open_cfg *c)
{
    size_t n = begin(buf, cap, CKL_MSG_OPEN, 28);
    uint8_t *p = buf + CKL_HDR_LEN;
    if (!n)
        return 0;
    put_u32(p + 0, c->width);
    put_u32(p + 4, c->height);
    put_u32(p + 8, c->fps);
    put_u32(p + 12, c->format);
    put_u32(p + 16, c->packet_max);
    put_u32(p + 20, c->ibox_version);
    put_u32(p + 24, c->phone_work_mode);
    return n;
}

static uint32_t norm_to_10000(float v)
{
    if (!(v > 0.0f)) /* también atrapa NaN */
        return 0;
    if (v >= 1.0f)
        return 10000;
    return (uint32_t)(v * 10000.0f + 0.5f);
}

size_t ckl_build_touch(uint8_t *buf, size_t cap, ckl_touch_action a, float x, float y)
{
    size_t n = begin(buf, cap, CKL_MSG_TOUCH, 16);
    uint8_t *p = buf + CKL_HDR_LEN;
    if (!n)
        return 0;
    put_u32(p + 0, (uint32_t)a);
    put_u32(p + 4, norm_to_10000(x));
    put_u32(p + 8, norm_to_10000(y));
    put_u32(p + 12, 0);
    return n;
}

size_t ckl_build_file(uint8_t *buf, size_t cap, const char *path,
                      const void *data, uint32_t data_len)
{
    size_t plen = strlen(path) + 1; /* con el '\0' */
    size_t n = begin(buf, cap, CKL_MSG_SEND_FILE, 4 + plen + 4 + data_len);
    uint8_t *p = buf + CKL_HDR_LEN;
    if (!n)
        return 0;
    put_u32(p, (uint32_t)plen);
    memcpy(p + 4, path, plen);
    put_u32(p + 4 + plen, data_len);
    if (data_len)
        memcpy(p + 8 + plen, data, data_len);
    return n;
}

size_t ckl_build_file_u32(uint8_t *buf, size_t cap, const char *path, uint32_t v)
{
    uint8_t d[4];
    put_u32(d, v);
    return ckl_build_file(buf, cap, path, d, 4);
}

size_t ckl_build_box_settings(uint8_t *buf, size_t cap, uint32_t media_delay_ms,
                              uint64_t sync_time_ms, uint32_t aa_w, uint32_t aa_h)
{
    char json[160];
    int len = snprintf(json, sizeof json,
                       "{\"mediaDelay\":%u,\"syncTime\":%llu,"
                       "\"androidAutoSizeW\":%u,\"androidAutoSizeH\":%u}",
                       (unsigned)media_delay_ms, (unsigned long long)sync_time_ms,
                       (unsigned)aa_w, (unsigned)aa_h);
    size_t n;
    if (len <= 0 || (size_t)len >= sizeof json)
        return 0;
    n = begin(buf, cap, CKL_MSG_BOX_SETTINGS, (size_t)len);
    if (n)
        memcpy(buf + CKL_HDR_LEN, json, (size_t)len);
    return n;
}

/* ---------- lectura ---------- */

int ckl_parse_u32(const uint8_t *p, size_t len, uint32_t *out)
{
    if (len < 4)
        return -1;
    *out = get_u32(p);
    return 0;
}

int ckl_parse_video(const uint8_t *p, size_t len, ckl_video *v)
{
    if (len < 20)
        return -1;
    v->width = get_u32(p + 0);
    v->height = get_u32(p + 4);
    v->flags = get_u32(p + 8);
    v->length = get_u32(p + 12);
    v->unknown = get_u32(p + 16);
    v->h264 = p + 20;
    v->h264_len = len - 20;
    return 0;
}

int ckl_parse_audio(const uint8_t *p, size_t len, ckl_audio *a)
{
    size_t rest;
    if (len < 12)
        return -1;
    memset(a, 0, sizeof *a);
    a->decode_type = get_u32(p + 0);
    a->volume = get_f32(p + 4);
    a->audio_type = get_u32(p + 8);
    a->command = -1;
    rest = len - 12;
    if (rest == 1) {
        a->command = (int)(int8_t)p[12];
    } else if (rest == 4) {
        a->volume_duration = get_f32(p + 12);
        a->has_volume_duration = 1;
    } else if (rest > 0) {
        a->pcm_bytes = p + 12;
        a->pcm = (const int16_t *)(const void *)(p + 12);
        a->pcm_len = rest;
    }
    return 0;
}

int ckl_parse_plugged(const uint8_t *p, size_t len, uint32_t *phone, int *wifi)
{
    if (len < 4)
        return -1;
    *phone = get_u32(p);
    *wifi = (len >= 8) ? (int)get_u32(p + 4) : -1;
    return 0;
}

int ckl_audio_format(uint32_t t, ckl_pcm_format *f)
{
    switch (t) {
    case 1: case 2: f->rate = 44100; f->channels = 2; return 0;
    case 3:         f->rate = 8000;  f->channels = 1; return 0;
    case 4:         f->rate = 48000; f->channels = 2; return 0;
    case 5:         f->rate = 16000; f->channels = 1; return 0;
    case 6:         f->rate = 24000; f->channels = 1; return 0;
    case 7:         f->rate = 16000; f->channels = 2; return 0;
    default:        return -1;
    }
}

const char *ckl_msg_name(uint32_t t)
{
    switch (t) {
    case CKL_MSG_OPEN: return "OPEN";
    case CKL_MSG_PLUGGED: return "PLUGGED";
    case CKL_MSG_PHASE: return "PHASE";
    case CKL_MSG_UNPLUGGED: return "UNPLUGGED";
    case CKL_MSG_TOUCH: return "TOUCH";
    case CKL_MSG_VIDEO: return "VIDEO";
    case CKL_MSG_AUDIO: return "AUDIO";
    case CKL_MSG_COMMAND: return "COMMAND";
    case CKL_MSG_LOGO_TYPE: return "LOGO_TYPE";
    case CKL_MSG_BT_ADDRESS: return "BT_ADDRESS";
    case CKL_MSG_BT_PIN: return "BT_PIN";
    case CKL_MSG_BT_NAME: return "BT_NAME";
    case CKL_MSG_WIFI_NAME: return "WIFI_NAME";
    case CKL_MSG_DISCONNECT: return "DISCONNECT";
    case CKL_MSG_BT_PAIRED_LIST: return "BT_PAIRED_LIST";
    case CKL_MSG_MANUFACTURER: return "MANUFACTURER";
    case CKL_MSG_CLOSE: return "CLOSE";
    case CKL_MSG_MULTI_TOUCH: return "MULTI_TOUCH";
    case CKL_MSG_HICAR_LINK: return "HICAR_LINK";
    case CKL_MSG_BOX_SETTINGS: return "BOX_SETTINGS";
    case CKL_MSG_MEDIA_DATA: return "MEDIA_DATA";
    case CKL_MSG_SEND_FILE: return "SEND_FILE";
    case CKL_MSG_HEARTBEAT: return "HEARTBEAT";
    case CKL_MSG_SW_VERSION: return "SW_VERSION";
    default: return "?";
    }
}

/* ---------- reensamblado ---------- */

int ckl_reader_init(ckl_reader *r, size_t initial_cap)
{
    memset(r, 0, sizeof *r);
    if (initial_cap == 0)
        initial_cap = 64 * 1024;
    r->buf = (uint8_t *)malloc(initial_cap);
    if (!r->buf)
        return -1;
    r->cap = initial_cap;
    return 0;
}

void ckl_reader_free(ckl_reader *r)
{
    free(r->buf);
    memset(r, 0, sizeof *r);
}

static int ensure_cap(ckl_reader *r, size_t need)
{
    uint8_t *nb;
    size_t nc = r->cap ? r->cap : 1024;
    if (need <= r->cap)
        return 0;
    while (nc < need)
        nc *= 2;
    nb = (uint8_t *)realloc(r->buf, nc);
    if (!nb)
        return -1;
    r->buf = nb;
    r->cap = nc;
    return 0;
}

int ckl_reader_feed(ckl_reader *r, const uint8_t *data, size_t len,
                    ckl_msg_cb cb, void *user)
{
    int delivered = 0;

    while (len > 0) {
        if (!r->have_hdr) {
            size_t take = CKL_HDR_LEN - r->hdr_fill;
            if (take > len)
                take = len;
            memcpy(r->hdr_buf + r->hdr_fill, data, take);
            r->hdr_fill += take;
            data += take;
            len -= take;
            if (r->hdr_fill < CKL_HDR_LEN)
                break;
            if (ckl_hdr_decode(r->hdr_buf, &r->hdr) != 0) {
                /* Basura o desincronización: avanzar un byte y seguir buscando. */
                memmove(r->hdr_buf, r->hdr_buf + 1, CKL_HDR_LEN - 1);
                r->hdr_fill = CKL_HDR_LEN - 1;
                r->errors++;
                continue;
            }
            r->have_hdr = 1;
            r->fill = 0;
            if (ensure_cap(r, r->hdr.len ? r->hdr.len : 1) != 0)
                return -1;
        }

        if (r->fill < r->hdr.len) {
            size_t take = r->hdr.len - r->fill;
            if (take > len)
                take = len;
            memcpy(r->buf + r->fill, data, take);
            r->fill += take;
            data += take;
            len -= take;
        }

        if (r->fill == r->hdr.len) {
            if (cb)
                cb(user, &r->hdr, r->buf);
            delivered++;
            r->have_hdr = 0;
            r->hdr_fill = 0;
            r->fill = 0;
        }
    }
    return delivered;
}
