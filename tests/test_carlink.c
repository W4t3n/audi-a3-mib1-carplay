/* SPDX-License-Identifier: GPL-3.0-or-later
 * Pruebas del protocolo y de la sesión con un "adaptador falso" en memoria. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ckl_proto.h"
#include "ckl_session.h"

static int g_fail, g_pass;
#define CHECK(c) do { if (c) g_pass++; else { g_fail++; \
    fprintf(stderr, "FALLO %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void test_header(void)
{
    uint8_t b[16];
    ckl_hdr h;
    ckl_hdr_encode(b, CKL_MSG_HEARTBEAT, 0);
    /* Bytes exactos: aa 55 aa 55 | 00.. | aa 00 00 00 | 55 ff ff ff */
    CHECK(b[0] == 0xaa && b[1] == 0x55 && b[2] == 0xaa && b[3] == 0x55);
    CHECK(rd32(b + 8) == 0xaa && rd32(b + 12) == 0xffffff55u);
    CHECK(ckl_hdr_decode(b, &h) == 0 && h.type == CKL_MSG_HEARTBEAT && h.len == 0);
    b[12] ^= 1;
    CHECK(ckl_hdr_decode(b, &h) == -2);
    b[0] = 0;
    CHECK(ckl_hdr_decode(b, &h) == -1);
    ckl_hdr_encode(b, CKL_MSG_VIDEO, CKL_MAX_PAYLOAD + 1);
    CHECK(ckl_hdr_decode(b, &h) == -3);
}

static void test_builders(void)
{
    uint8_t b[256];
    ckl_open_cfg oc = { 800, 480, 30, 5, 49152, 2, 2 };
    size_t n = ckl_build_open(b, sizeof b, &oc);
    CHECK(n == 16 + 28);
    CHECK(rd32(b + 16) == 800 && rd32(b + 20) == 480 && rd32(b + 24) == 30);
    CHECK(rd32(b + 32) == 49152 && rd32(b + 40) == 2);

    n = ckl_build_command(b, sizeof b, CKL_CMD_WIFI_CONNECT);
    CHECK(n == 20 && rd32(b + 8) == CKL_MSG_COMMAND && rd32(b + 16) == 1002);

    n = ckl_build_touch(b, sizeof b, CKL_TOUCH_DOWN, 0.5f, 1.5f);
    CHECK(n == 32 && rd32(b + 16) == 14 && rd32(b + 20) == 5000 && rd32(b + 24) == 10000);

    n = ckl_build_file_u32(b, sizeof b, CKL_FILE_DPI, 160);
    /* 4 (len nombre) + 16 ("/tmp/screen_dpi\0") + 4 (len datos) + 4 */
    CHECK(n == 16 + 28);
    CHECK(rd32(b + 16) == 16 && memcmp(b + 20, "/tmp/screen_dpi", 16) == 0);
    CHECK(rd32(b + 36) == 4 && rd32(b + 40) == 160);

    n = ckl_build_box_settings(b, sizeof b, 300, 12345, 800, 480);
    CHECK(n > 16 && strstr((const char *)b + 16, "\"mediaDelay\":300") != NULL);

    CHECK(ckl_build_open(b, 10, &oc) == 0); /* no cabe */
}

static void test_parsers(void)
{
    uint8_t p[32] = { 0 };
    ckl_video v;
    ckl_audio a;
    uint32_t phone;
    int wifi;
    float vol = 0.5f;

    p[0] = 0x20; p[1] = 0x03;  /* 800 */
    p[4] = 0xe0; p[5] = 0x01;  /* 480 */
    p[20] = 0; p[21] = 0; p[22] = 0; p[23] = 1; p[24] = 0x67;
    CHECK(ckl_parse_video(p, 25, &v) == 0 && v.width == 800 && v.height == 480);
    CHECK(v.h264_len == 5 && v.h264[4] == 0x67);
    CHECK(ckl_parse_video(p, 19, &v) == -1);

    memset(p, 0, sizeof p);
    p[0] = 4;
    memcpy(p + 4, &vol, 4);
    p[8] = 1;
    p[12] = 10;
    CHECK(ckl_parse_audio(p, 13, &a) == 0 && a.command == CKL_AUDIO_MEDIA_START);
    CHECK(a.volume == 0.5f && a.audio_type == 1);
    CHECK(ckl_parse_audio(p, 12 + 8, &a) == 0 && a.command == -1 && a.pcm_len == 8);
    CHECK(ckl_parse_audio(p, 16, &a) == 0 && a.has_volume_duration);

    memset(p, 0, sizeof p);
    p[0] = 3; p[4] = 1;
    CHECK(ckl_parse_plugged(p, 8, &phone, &wifi) == 0 && phone == 3 && wifi == 1);
    CHECK(ckl_parse_plugged(p, 4, &phone, &wifi) == 0 && wifi == -1);

    {
        ckl_pcm_format f;
        CHECK(ckl_audio_format(4, &f) == 0 && f.rate == 48000 && f.channels == 2);
        CHECK(ckl_audio_format(99, &f) == -1);
    }
}

/* ---- reensamblado ---- */
typedef struct { int count; uint32_t types[16]; uint32_t lens[16]; } sink_t;

static void sink_cb(void *u, const ckl_hdr *h, const uint8_t *p)
{
    sink_t *s = (sink_t *)u;
    (void)p;
    if (s->count < 16) {
        s->types[s->count] = h->type;
        s->lens[s->count] = h->len;
    }
    s->count++;
}

static size_t make_stream(uint8_t *buf)
{
    size_t n = 0;
    uint8_t vid[16 + 20 + 1000];
    n += ckl_build_empty(buf + n, 64, CKL_MSG_HEARTBEAT);
    n += ckl_build_u32(buf + n, 64, CKL_MSG_PLUGGED, CKL_PHONE_CARPLAY);
    ckl_hdr_encode(vid, CKL_MSG_VIDEO, 20 + 1000);
    memset(vid + 16, 0x11, 20 + 1000);
    memcpy(buf + n, vid, sizeof vid);
    n += sizeof vid;
    n += ckl_build_command(buf + n, 64, CKL_CMD_WIFI_CONNECTED);
    return n;
}

static void test_reader(void)
{
    uint8_t stream[4096];
    size_t n = make_stream(stream), i, step;
    ckl_reader r;

    /* Trozos de todos los tamaños: 1 byte, 7, 16, 333 y de golpe. */
    size_t steps[] = { 1, 7, 16, 333, 4096 };
    for (step = 0; step < sizeof steps / sizeof steps[0]; step++) {
        sink_t s;
        memset(&s, 0, sizeof s);
        CHECK(ckl_reader_init(&r, 16) == 0); /* capacidad mínima: obliga a crecer */
        for (i = 0; i < n; i += steps[step]) {
            size_t take = n - i < steps[step] ? n - i : steps[step];
            ckl_reader_feed(&r, stream + i, take, sink_cb, &s);
        }
        CHECK(s.count == 4);
        CHECK(s.types[0] == CKL_MSG_HEARTBEAT && s.lens[0] == 0);
        CHECK(s.types[1] == CKL_MSG_PLUGGED);
        CHECK(s.types[2] == CKL_MSG_VIDEO && s.lens[2] == 1020);
        CHECK(s.types[3] == CKL_MSG_COMMAND);
        CHECK(r.errors == 0);
        ckl_reader_free(&r);
    }

    /* Basura delante: se resincroniza. */
    {
        uint8_t dirty[4200];
        sink_t s;
        memset(&s, 0, sizeof s);
        memset(dirty, 0x42, 37);
        memcpy(dirty + 37, stream, n);
        CHECK(ckl_reader_init(&r, 0) == 0);
        ckl_reader_feed(&r, dirty, 37 + n, sink_cb, &s);
        CHECK(s.count == 4 && r.errors > 0);
        ckl_reader_free(&r);
    }
}

/* ---- sesión con adaptador falso ---- */
typedef struct {
    uint8_t tx[8192]; size_t tx_len;
    const uint8_t *rx; size_t rx_len, rx_pos;
} fake_t;

static int fake_write(void *c, const uint8_t *d, size_t n, int t)
{
    fake_t *f = (fake_t *)c;
    (void)t;
    if (f->tx_len + n > sizeof f->tx)
        return -1;
    memcpy(f->tx + f->tx_len, d, n);
    f->tx_len += n;
    return 0;
}

static int fake_read(void *c, uint8_t *d, size_t n, int t)
{
    fake_t *f = (fake_t *)c;
    size_t take = f->rx_len - f->rx_pos;
    (void)t;
    if (take > n) take = n;
    if (take > 100) take = 100; /* lecturas parciales a propósito */
    memcpy(d, f->rx + f->rx_pos, take);
    f->rx_pos += take;
    return (int)take;
}

typedef struct { int videos, plugged, cmds; size_t vbytes; } ev_t;
static void ev_video(void *u, const ckl_video *v) { ((ev_t *)u)->videos++; ((ev_t *)u)->vbytes += v->h264_len; }
static void ev_plugged(void *u, uint32_t t, int w) { (void)t; (void)w; ((ev_t *)u)->plugged++; }
static void ev_cmd(void *u, uint32_t c) { (void)c; ((ev_t *)u)->cmds++; }

/* Cuenta mensajes de un tipo (y valor de COMMAND opcional) en lo transmitido. */
static int count_tx(const fake_t *f, uint32_t type, int cmd)
{
    size_t off = 0;
    int c = 0;
    while (off + 16 <= f->tx_len) {
        ckl_hdr h;
        if (ckl_hdr_decode(f->tx + off, &h) != 0)
            return -1;
        if (h.type == type && (cmd < 0 || (h.len >= 4 && rd32(f->tx + off + 16) == (uint32_t)cmd)))
            c++;
        off += 16 + h.len;
    }
    return off == f->tx_len ? c : -1;
}

static void test_session(void)
{
    uint8_t stream[4096];
    size_t n = make_stream(stream);
    fake_t f;
    ckl_transport t;
    ckl_session s;
    ckl_callbacks cb;
    ev_t ev;
    uint64_t now = 1000;
    int i;

    memset(&f, 0, sizeof f);
    memset(&ev, 0, sizeof ev);
    memset(&cb, 0, sizeof cb);
    f.rx = stream;
    f.rx_len = n;
    t.ctx = &f; t.write = fake_write; t.read = fake_read;
    cb.on_video = ev_video; cb.on_plugged = ev_plugged; cb.on_command = ev_cmd;

    CHECK(ckl_session_init(&s, &t, NULL, &cb, &ev) == 0);
    CHECK(ckl_session_start(&s, now) == 0);
    CHECK(count_tx(&f, CKL_MSG_OPEN, -1) == 1);
    CHECK(count_tx(&f, CKL_MSG_SEND_FILE, -1) == 5);
    CHECK(count_tx(&f, CKL_MSG_BOX_SETTINGS, -1) == 1);
    CHECK(count_tx(&f, CKL_MSG_COMMAND, CKL_CMD_WIFI_ENABLE) == 1);

    /* 12 s simulados a pasos de 100 ms */
    for (i = 0; i < 120; i++) {
        now += 100;
        CHECK(ckl_session_poll(&s, now, 0) >= 0);
    }
    CHECK(ev.plugged == 1 && ev.videos == 1 && ev.vbytes == 1000 && ev.cmds == 1);
    CHECK(s.phone_type == CKL_PHONE_CARPLAY);
    CHECK(count_tx(&f, CKL_MSG_COMMAND, CKL_CMD_WIFI_CONNECT) == 1);
    CHECK(count_tx(&f, CKL_MSG_HEARTBEAT, -1) == 6);          /* cada 2 s */
    CHECK(count_tx(&f, CKL_MSG_COMMAND, CKL_CMD_FRAME) == 2);  /* cada 5 s con CarPlay */

    CHECK(ckl_session_send_command(&s, CKL_CMD_RIGHT) == 0);
    CHECK(count_tx(&f, CKL_MSG_COMMAND, CKL_CMD_RIGHT) == 1);
    ckl_session_free(&s);
}

int main(void)
{
    test_header();
    test_builders();
    test_parsers();
    test_reader();
    test_session();
    printf("%d comprobaciones correctas, %d fallos\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
