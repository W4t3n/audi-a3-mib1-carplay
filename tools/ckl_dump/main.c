/* SPDX-License-Identifier: GPL-3.0-or-later
 * ckl_dump — herramienta de PC para hablar con el adaptador Carlinkit.
 *
 *   ckl_dump [opciones]
 *     -o DIR      carpeta de salida (por defecto ./ckl_out)
 *     -w ANCHO    -h ALTO   -f FPS     resolución pedida (800x480@30)
 *     -t SEG      segundos de captura (0 = hasta Ctrl+C)
 *     -r FICHERO  no usar USB: reproducir una captura bruta (captura.bin)
 *
 * Salidas en DIR:
 *   video.h264   flujo H.264 Annex-B (se ve con: ffplay video.h264)
 *   audio_*.pcm  audio PCM 16 bits, uno por formato (ver log para rate/canales)
 *   captura.bin  todo lo recibido del adaptador, para reproducirlo luego con -r
 *   log.txt      eventos
 */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "ckl_session.h"
#include "ckl_transport_file.h"
#ifdef CKL_HAVE_LIBUSB
#include "ckl_transport_libusb.h"
#endif

typedef struct {
    FILE *video, *log, *capture;
    FILE *audio[8];
    char dir[512];
    unsigned long frames, audio_pkts;
    ckl_transport inner;
} app_t;

static volatile sig_atomic_t g_stop;
static void on_sig(int s) { (void)s; g_stop = 1; }

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static void lg(app_t *a, const char *fmt, const char *s)
{
    fprintf(stderr, fmt, s);
    if (a->log)
        fprintf(a->log, fmt, s), fflush(a->log);
}

static void cb_log(void *u, const char *m) { lg((app_t *)u, "%s\n", m); }

static void cb_video(void *u, const ckl_video *v)
{
    app_t *a = (app_t *)u;
    if (a->video)
        fwrite(v->h264, 1, v->h264_len, a->video);
    if (a->frames++ == 0) {
        char m[96];
        snprintf(m, sizeof m, "primer fotograma %ux%u flags=0x%x",
                 (unsigned)v->width, (unsigned)v->height, (unsigned)v->flags);
        cb_log(u, m);
    }
}

static void cb_audio(void *u, const ckl_audio *au)
{
    app_t *a = (app_t *)u;
    char m[768];
    if (au->command >= 0) {
        snprintf(m, sizeof m, "audio: comando %d (tipo %u)", au->command, (unsigned)au->audio_type);
        cb_log(u, m);
        return;
    }
    if (!au->pcm_len || au->decode_type >= 8)
        return;
    if (!a->audio[au->decode_type]) {
        char path[600];
        ckl_pcm_format f = { 0, 0 };
        ckl_audio_format(au->decode_type, &f);
        snprintf(path, sizeof path, "%s/audio_%u.pcm", a->dir, (unsigned)au->decode_type);
        a->audio[au->decode_type] = fopen(path, "wb");
        snprintf(m, sizeof m, "audio nuevo: decode_type=%u -> %u Hz, %u canales (%s)",
                 (unsigned)au->decode_type, (unsigned)f.rate, (unsigned)f.channels, path);
        cb_log(u, m);
    }
    if (a->audio[au->decode_type])
        fwrite(au->pcm_bytes, 1, au->pcm_len, a->audio[au->decode_type]);
    a->audio_pkts++;
}

static void cb_plugged(void *u, uint32_t type, int wifi)
{
    char m[96];
    snprintf(m, sizeof m, "PLUGGED: %s (wifi=%d)",
             type == CKL_PHONE_CARPLAY ? "CarPlay" :
             type == CKL_PHONE_ANDROID_AUTO ? "Android Auto" : "otro", wifi);
    cb_log(u, m);
}

static void cb_command(void *u, uint32_t c)
{
    char m[64];
    snprintf(m, sizeof m, "COMMAND del adaptador: %u", (unsigned)c);
    cb_log(u, m);
}

static void cb_other(void *u, const ckl_hdr *h, const uint8_t *p)
{
    char m[160];
    size_t i, n = h->len < 48 ? h->len : 48;
    int printable = 1;
    for (i = 0; i < n; i++)
        if (p[i] < 0x20 || p[i] > 0x7e) { printable = 0; break; }
    if (printable && n)
        snprintf(m, sizeof m, "%s (%u B): %.*s", ckl_msg_name(h->type),
                 (unsigned)h->len, (int)n, (const char *)p);
    else
        snprintf(m, sizeof m, "%s (0x%02x, %u B)", ckl_msg_name(h->type),
                 (unsigned)h->type, (unsigned)h->len);
    cb_log(u, m);
}

/* Envoltorio del transporte que guarda una copia de todo lo recibido. */
static int tap_write(void *c, const uint8_t *d, size_t n, int t)
{
    app_t *a = (app_t *)c;
    return a->inner.write(a->inner.ctx, d, n, t);
}

static int tap_read(void *c, uint8_t *d, size_t n, int t)
{
    app_t *a = (app_t *)c;
    int r = a->inner.read(a->inner.ctx, d, n, t);
    if (r > 0 && a->capture)
        fwrite(d, 1, (size_t)r, a->capture);
    return r;
}

static FILE *open_out(app_t *a, const char *name)
{
    char p[600];
    snprintf(p, sizeof p, "%s/%s", a->dir, name);
    return fopen(p, "wb");
}

int main(int argc, char **argv)
{
    app_t a;
    ckl_config cfg;
    ckl_callbacks cb;
    ckl_session s;
    ckl_transport t;
    ckl_file_transport ft;
    const char *replay = NULL;
    int opt, seconds = 0, rc = 0, i;
    uint64_t t0;
#ifdef CKL_HAVE_LIBUSB
    struct ckl_usb *usb = NULL;
#endif

    memset(&a, 0, sizeof a);
    snprintf(a.dir, sizeof a.dir, "ckl_out");
    ckl_config_defaults(&cfg);

    while ((opt = getopt(argc, argv, "o:w:h:f:t:r:")) != -1) {
        switch (opt) {
        case 'o': snprintf(a.dir, sizeof a.dir, "%s", optarg); break;
        case 'w': cfg.width = (uint32_t)atoi(optarg); break;
        case 'h': cfg.height = (uint32_t)atoi(optarg); break;
        case 'f': cfg.fps = (uint32_t)atoi(optarg); break;
        case 't': seconds = atoi(optarg); break;
        case 'r': replay = optarg; break;
        default:
            fprintf(stderr, "uso: %s [-o dir] [-w ancho] [-h alto] [-f fps] [-t seg] [-r captura.bin]\n", argv[0]);
            return 2;
        }
    }

    if (mkdir(a.dir, 0755) != 0 && errno != EEXIST) {
        perror(a.dir);
        return 1;
    }
    a.log = open_out(&a, "log.txt");
    a.video = open_out(&a, "video.h264");

    if (replay) {
        if (ckl_file_open(&ft, replay, NULL) != 0) {
            perror(replay);
            return 1;
        }
        ckl_file_transport_bind(&ft, &a.inner);
    } else {
#ifdef CKL_HAVE_LIBUSB
        char err[160];
        usb = ckl_usb_open(err, sizeof err);
        if (!usb) {
            fprintf(stderr, "%s\n", err);
            return 1;
        }
        ckl_usb_transport(usb, &a.inner);
        a.capture = open_out(&a, "captura.bin");
#else
        fprintf(stderr, "compilado sin libusb: solo se puede usar -r captura.bin\n");
        return 2;
#endif
    }

    t.ctx = &a;
    t.write = tap_write;
    t.read = tap_read;

    memset(&cb, 0, sizeof cb);
    cb.on_video = cb_video;
    cb.on_audio = cb_audio;
    cb.on_plugged = cb_plugged;
    cb.on_command = cb_command;
    cb.on_other = cb_other;
    cb.on_log = cb_log;

    if (ckl_session_init(&s, &t, &cfg, &cb, &a) != 0) {
        fprintf(stderr, "sin memoria\n");
        return 1;
    }
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);

    t0 = now_ms();
    if (ckl_session_start(&s, t0) != 0)
        cb_log(&a, "aviso: fallo enviando la secuencia de arranque");

    while (!g_stop) {
        uint64_t now = now_ms();
        int n;
        if (seconds > 0 && now - t0 >= (uint64_t)seconds * 1000u)
            break;
        n = ckl_session_poll(&s, now, 100);
        if (n < 0) {
            cb_log(&a, "error de transporte, salgo");
            rc = 1;
            break;
        }
        if (replay && ft.eof)
            break;
    }

    {
        char m[160];
        snprintf(m, sizeof m, "fin: %lu fotogramas, %lu paquetes de audio, %u cabeceras malas",
                 a.frames, a.audio_pkts, (unsigned)s.reader.errors);
        cb_log(&a, m);
    }

    ckl_session_free(&s);
    if (replay)
        ckl_file_close(&ft);
#ifdef CKL_HAVE_LIBUSB
    ckl_usb_close(usb);
#endif
    for (i = 0; i < 8; i++)
        if (a.audio[i])
            fclose(a.audio[i]);
    if (a.video) fclose(a.video);
    if (a.capture) fclose(a.capture);
    if (a.log) fclose(a.log);
    return rc;
}
