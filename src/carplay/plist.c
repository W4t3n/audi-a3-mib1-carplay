/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - plist.c  (ver plist.h) */
#include "plist.h"

#ifdef MIB1_MMI
#include "mini_libc.h"
#else
#include <stdlib.h>
#include <string.h>
#endif

struct kv { char *key; plist *val; };

struct plist {
    pl_type type;
    /* string */
    char *s;
    /* integer */
    long long i;
    /* bool */
    int b;
    /* data */
    unsigned char *d; size_t dn;
    /* dict */
    struct kv *kv; size_t nkv, ckv;
    /* array */
    plist **it; size_t nit, cit;
};

/* ---------- utilidades de memoria ---------- */
static char *dup_n(const char *s, size_t n)
{
    char *r = (char *)malloc(n + 1);
    if (!r) return NULL;
    if (n) memcpy(r, s, n);
    r[n] = 0;
    return r;
}
static char *dup_s(const char *s) { return dup_n(s, s ? strlen(s) : 0); }

static plist *node(pl_type t)
{
    plist *p = (plist *)malloc(sizeof(*p));
    if (!p) return NULL;
    memset(p, 0, sizeof(*p));
    p->type = t;
    return p;
}

plist *pl_dict(void)  { return node(PL_DICT); }
plist *pl_array(void) { return node(PL_ARRAY); }
plist *pl_bool(int b) { plist *p = node(PL_BOOL); if (p) p->b = b ? 1 : 0; return p; }
plist *pl_integer(long long v) { plist *p = node(PL_INTEGER); if (p) p->i = v; return p; }

plist *pl_string(const char *s)
{
    plist *p = node(PL_STRING);
    if (!p) return NULL;
    p->s = dup_s(s ? s : "");
    if (!p->s) { free(p); return NULL; }
    return p;
}

plist *pl_data(const unsigned char *d, size_t n)
{
    plist *p = node(PL_DATA);
    if (!p) return NULL;
    p->d = (unsigned char *)malloc(n ? n : 1);
    if (!p->d) { free(p); return NULL; }
    if (n) memcpy(p->d, d, n);
    p->dn = n;
    return p;
}

int pl_dict_set(plist *dict, const char *key, plist *val)
{
    size_t i;
    if (!dict || dict->type != PL_DICT || !key || !val) return -1;
    /* reemplaza si ya existe */
    for (i = 0; i < dict->nkv; i++) {
        if (strcmp(dict->kv[i].key, key) == 0) {
            pl_free(dict->kv[i].val);
            dict->kv[i].val = val;
            return 0;
        }
    }
    if (dict->nkv == dict->ckv) {
        size_t nc = dict->ckv ? dict->ckv * 2 : 8;
        struct kv *nk = (struct kv *)realloc(dict->kv, nc * sizeof(struct kv));
        if (!nk) return -1;
        dict->kv = nk; dict->ckv = nc;
    }
    dict->kv[dict->nkv].key = dup_s(key);
    if (!dict->kv[dict->nkv].key) return -1;
    dict->kv[dict->nkv].val = val;
    dict->nkv++;
    return 0;
}

int pl_array_append(plist *arr, plist *val)
{
    if (!arr || arr->type != PL_ARRAY || !val) return -1;
    if (arr->nit == arr->cit) {
        size_t nc = arr->cit ? arr->cit * 2 : 8;
        plist **ni = (plist **)realloc(arr->it, nc * sizeof(plist *));
        if (!ni) return -1;
        arr->it = ni; arr->cit = nc;
    }
    arr->it[arr->nit++] = val;
    return 0;
}

pl_type pl_typeof(const plist *p) { return p->type; }

plist *pl_dict_get(const plist *dict, const char *key)
{
    size_t i;
    if (!dict || dict->type != PL_DICT || !key) return NULL;
    for (i = 0; i < dict->nkv; i++)
        if (strcmp(dict->kv[i].key, key) == 0) return dict->kv[i].val;
    return NULL;
}

const char *pl_as_string(const plist *p)
{ return (p && p->type == PL_STRING) ? p->s : NULL; }

int pl_as_bool(const plist *p, int def)
{ return (p && p->type == PL_BOOL) ? p->b : def; }

long long pl_as_integer(const plist *p, long long def)
{ return (p && p->type == PL_INTEGER) ? p->i : def; }

const unsigned char *pl_as_data(const plist *p, size_t *n)
{
    if (p && p->type == PL_DATA) { if (n) *n = p->dn; return p->d; }
    if (n) *n = 0;
    return NULL;
}

size_t pl_array_count(const plist *arr)
{ return (arr && arr->type == PL_ARRAY) ? arr->nit : 0; }

plist *pl_array_get(const plist *arr, size_t i)
{ return (arr && arr->type == PL_ARRAY && i < arr->nit) ? arr->it[i] : NULL; }

void pl_free(plist *p)
{
    size_t i;
    if (!p) return;
    switch (p->type) {
    case PL_STRING: free(p->s); break;
    case PL_DATA:   free(p->d); break;
    case PL_DICT:
        for (i = 0; i < p->nkv; i++) { free(p->kv[i].key); pl_free(p->kv[i].val); }
        free(p->kv); break;
    case PL_ARRAY:
        for (i = 0; i < p->nit; i++) pl_free(p->it[i]);
        free(p->it); break;
    default: break;
    }
    free(p);
}

/* ---------- buffer de salida ---------- */
struct sb { char *b; size_t n, c; int err; };
static void sb_raw(struct sb *s, const char *t, size_t n)
{
    if (s->err) return;
    if (s->n + n + 1 > s->c) {
        size_t nc = s->c ? s->c : 256;
        char *nb;
        while (s->n + n + 1 > nc) nc *= 2;
        nb = (char *)realloc(s->b, nc);
        if (!nb) { s->err = 1; return; }
        s->b = nb; s->c = nc;
    }
    memcpy(s->b + s->n, t, n);
    s->n += n;
    s->b[s->n] = 0;
}
static void sb_str(struct sb *s, const char *t) { sb_raw(s, t, strlen(t)); }
static void sb_esc(struct sb *s, const char *t)
{
    const char *p = t;
    for (; *p; p++) {
        switch (*p) {
        case '<': sb_str(s, "&lt;"); break;
        case '>': sb_str(s, "&gt;"); break;
        case '&': sb_str(s, "&amp;"); break;
        default: sb_raw(s, p, 1); break;
        }
    }
}
static void sb_ll(struct sb *s, long long v)
{
    char tmp[24]; int i = 0; unsigned long long u;
    int neg = v < 0;
    u = neg ? (unsigned long long)(-(v + 1)) + 1ULL : (unsigned long long)v;
    if (u == 0) tmp[i++] = '0';
    while (u) { tmp[i++] = (char)('0' + (int)(u % 10)); u /= 10; }
    if (neg) sb_raw(s, "-", 1);
    while (i) sb_raw(s, &tmp[--i], 1);
}

/* ---------- base64 ---------- */
static const char B64[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static void sb_b64(struct sb *s, const unsigned char *d, size_t n)
{
    size_t i;
    for (i = 0; i + 2 < n; i += 3) {
        unsigned v = (d[i] << 16) | (d[i + 1] << 8) | d[i + 2];
        char o[4];
        o[0] = B64[(v >> 18) & 63]; o[1] = B64[(v >> 12) & 63];
        o[2] = B64[(v >> 6) & 63];  o[3] = B64[v & 63];
        sb_raw(s, o, 4);
    }
    if (n - i == 1) {
        unsigned v = d[i] << 16; char o[4];
        o[0] = B64[(v >> 18) & 63]; o[1] = B64[(v >> 12) & 63]; o[2] = '='; o[3] = '=';
        sb_raw(s, o, 4);
    } else if (n - i == 2) {
        unsigned v = (d[i] << 16) | (d[i + 1] << 8); char o[4];
        o[0] = B64[(v >> 18) & 63]; o[1] = B64[(v >> 12) & 63];
        o[2] = B64[(v >> 6) & 63];  o[3] = '=';
        sb_raw(s, o, 4);
    }
}
static int b64val(int c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}
/* decodifica (ignora espacios); devuelve buffer malloc y *out_n, o NULL */
static unsigned char *b64dec(const char *s, size_t n, size_t *out_n)
{
    unsigned char *out = (unsigned char *)malloc(n / 4 * 3 + 3);
    size_t o = 0; int quad[4], q = 0; size_t i;
    if (!out) return NULL;
    for (i = 0; i < n; i++) {
        int c = (unsigned char)s[i], v;
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') continue;
        if (c == '=') break;
        v = b64val(c);
        if (v < 0) { free(out); return NULL; }
        quad[q++] = v;
        if (q == 4) {
            out[o++] = (unsigned char)((quad[0] << 2) | (quad[1] >> 4));
            out[o++] = (unsigned char)((quad[1] << 4) | (quad[2] >> 2));
            out[o++] = (unsigned char)((quad[2] << 6) | quad[3]);
            q = 0;
        }
    }
    if (q == 2) out[o++] = (unsigned char)((quad[0] << 2) | (quad[1] >> 4));
    else if (q == 3) {
        out[o++] = (unsigned char)((quad[0] << 2) | (quad[1] >> 4));
        out[o++] = (unsigned char)((quad[1] << 4) | (quad[2] >> 2));
    }
    *out_n = o;
    return out;
}

/* ---------- serializar ---------- */
static void emit(struct sb *s, const plist *p, int ind)
{
    int k;
    size_t i;
    for (k = 0; k < ind; k++) sb_raw(s, "  ", 2);
    switch (p->type) {
    case PL_BOOL: sb_str(s, p->b ? "<true/>" : "<false/>"); break;
    case PL_INTEGER: sb_str(s, "<integer>"); sb_ll(s, p->i); sb_str(s, "</integer>"); break;
    case PL_STRING: sb_str(s, "<string>"); sb_esc(s, p->s); sb_str(s, "</string>"); break;
    case PL_DATA: sb_str(s, "<data>"); sb_b64(s, p->d, p->dn); sb_str(s, "</data>"); break;
    case PL_DICT:
        if (p->nkv == 0) { sb_str(s, "<dict/>"); break; }
        sb_str(s, "<dict>\n");
        for (i = 0; i < p->nkv; i++) {
            for (k = 0; k < ind + 1; k++) sb_raw(s, "  ", 2);
            sb_str(s, "<key>"); sb_esc(s, p->kv[i].key); sb_str(s, "</key>\n");
            emit(s, p->kv[i].val, ind + 1);
            sb_raw(s, "\n", 1);
        }
        for (k = 0; k < ind; k++) sb_raw(s, "  ", 2);
        sb_str(s, "</dict>");
        break;
    case PL_ARRAY:
        if (p->nit == 0) { sb_str(s, "<array/>"); break; }
        sb_str(s, "<array>\n");
        for (i = 0; i < p->nit; i++) { emit(s, p->it[i], ind + 1); sb_raw(s, "\n", 1); }
        for (k = 0; k < ind; k++) sb_raw(s, "  ", 2);
        sb_str(s, "</array>");
        break;
    }
}

char *pl_to_xml(const plist *p, size_t *len)
{
    struct sb s; memset(&s, 0, sizeof(s));
    if (!p) return NULL;
    sb_str(&s, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
    sb_str(&s, "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
               "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n");
    sb_str(&s, "<plist version=\"1.0\">\n");
    emit(&s, p, 0);
    sb_str(&s, "\n</plist>\n");
    if (s.err) { free(s.b); return NULL; }
    if (len) *len = s.n;
    return s.b;
}

/* ---------- parser ---------- */
typedef struct { const char *p, *e; } cur;

static void ws(cur *c) { while (c->p < c->e && (*c->p==' '||*c->p=='\t'||*c->p=='\n'||*c->p=='\r')) c->p++; }

/* lee una etiqueta <...>; name recibe el nombre; *close=1 si es </...>;
 * *self=1 si es <.../>. Devuelve -1 si no hay etiqueta. */
static int tag(cur *c, char *name, int cap, int *close, int *self)
{
    int n = 0;
    ws(c);
    if (c->p >= c->e || *c->p != '<') return -1;
    c->p++;
    *close = 0; *self = 0;
    if (c->p < c->e && *c->p == '/') { *close = 1; c->p++; }
    while (c->p < c->e && *c->p != '>' && *c->p != ' ' && *c->p != '/' && *c->p != '\t'
           && *c->p != '\n' && *c->p != '\r') {
        if (n < cap - 1) name[n++] = *c->p;
        c->p++;
    }
    name[n] = 0;
    while (c->p < c->e && *c->p != '>') { if (*c->p == '/') *self = 1; c->p++; }
    if (c->p < c->e) c->p++;    /* pasa '>' */
    return 0;
}

/* texto hasta el proximo '<', con unescape de &lt; &gt; &amp; &quot; &apos; */
static char *text(cur *c)
{
    const char *start = c->p;
    size_t cap, o = 0;
    char *r;
    while (c->p < c->e && *c->p != '<') c->p++;
    cap = (size_t)(c->p - start);
    r = (char *)malloc(cap + 1);
    if (!r) return NULL;
    {
        const char *q = start;
        while (q < c->p) {
            if (*q == '&') {
                if (q + 4 <= c->p && memcmp(q, "&lt;", 4) == 0)       { r[o++]='<'; q+=4; continue; }
                if (q + 4 <= c->p && memcmp(q, "&gt;", 4) == 0)       { r[o++]='>'; q+=4; continue; }
                if (q + 5 <= c->p && memcmp(q, "&amp;", 5) == 0)      { r[o++]='&'; q+=5; continue; }
                if (q + 6 <= c->p && memcmp(q, "&quot;", 6) == 0)     { r[o++]='"'; q+=6; continue; }
                if (q + 6 <= c->p && memcmp(q, "&apos;", 6) == 0)     { r[o++]='\''; q+=6; continue; }
            }
            r[o++] = *q++;
        }
    }
    r[o] = 0;
    return r;
}

static long long parse_ll(const char *s)
{
    long long v = 0; int neg = 0;
    while (*s==' '||*s=='\t') s++;
    if (*s=='-') { neg = 1; s++; } else if (*s=='+') s++;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
    return neg ? -v : v;
}

static plist *parse_val(cur *c);

/* ya se ha leido la etiqueta de apertura con nombre 'nm'; construye el valor */
static plist *parse_open(cur *c, const char *nm, int self)
{
    char t[32]; int cl, sf;
    if (strcmp(nm, "true") == 0)  return pl_bool(1);
    if (strcmp(nm, "false") == 0) return pl_bool(0);
    if (strcmp(nm, "string") == 0) {
        plist *r; char *tx;
        if (self) return pl_string("");
        tx = text(c); if (!tx) return NULL;
        r = pl_string(tx); free(tx);
        tag(c, t, sizeof t, &cl, &sf);        /* </string> */
        return r;
    }
    if (strcmp(nm, "integer") == 0) {
        plist *r; char *tx;
        if (self) return pl_integer(0);
        tx = text(c); if (!tx) return NULL;
        r = pl_integer(parse_ll(tx)); free(tx);
        tag(c, t, sizeof t, &cl, &sf);
        return r;
    }
    if (strcmp(nm, "data") == 0) {
        plist *r; char *tx; unsigned char *d; size_t dn;
        if (self) return pl_data((const unsigned char *)"", 0);
        tx = text(c); if (!tx) return NULL;
        d = b64dec(tx, strlen(tx), &dn); free(tx);
        if (!d) return NULL;
        r = pl_data(d, dn); free(d);
        tag(c, t, sizeof t, &cl, &sf);
        return r;
    }
    if (strcmp(nm, "dict") == 0) {
        plist *d = pl_dict();
        if (!d) return NULL;
        if (self) return d;
        for (;;) {
            char *key; plist *v;
            if (tag(c, t, sizeof t, &cl, &sf) < 0) { pl_free(d); return NULL; }
            if (cl && strcmp(t, "dict") == 0) break;
            if (strcmp(t, "key") != 0) { pl_free(d); return NULL; }
            key = text(c); if (!key) { pl_free(d); return NULL; }
            tag(c, t, sizeof t, &cl, &sf);        /* </key> */
            v = parse_val(c);
            if (!v) { free(key); pl_free(d); return NULL; }
            if (pl_dict_set(d, key, v) != 0) { free(key); pl_free(v); pl_free(d); return NULL; }
            free(key);
        }
        return d;
    }
    if (strcmp(nm, "array") == 0) {
        plist *a = pl_array();
        if (!a) return NULL;
        if (self) return a;
        for (;;) {
            cur save = *c; char nm2[32]; int cl2, sf2;
            if (tag(c, nm2, sizeof nm2, &cl2, &sf2) < 0) { pl_free(a); return NULL; }
            if (cl2 && strcmp(nm2, "array") == 0) break;
            *c = save;                           /* rebobina: parse_val relee la etiqueta */
            {
                plist *v = parse_val(c);
                if (!v) { pl_free(a); return NULL; }
                if (pl_array_append(a, v) != 0) { pl_free(v); pl_free(a); return NULL; }
            }
        }
        return a;
    }
    return NULL;        /* tipo no soportado */
}

static plist *parse_val(cur *c)
{
    char nm[32]; int cl, sf;
    if (tag(c, nm, sizeof nm, &cl, &sf) < 0) return NULL;
    if (cl) return NULL;
    return parse_open(c, nm, sf);
}

plist *pl_parse_xml(const char *xml, size_t len)
{
    cur c; char nm[32]; int cl, sf;
    c.p = xml; c.e = xml + len;
    /* salta <?xml?>, <!DOCTYPE> y <plist> hasta la primera etiqueta de valor */
    for (;;) {
        cur save = c;
        if (tag(&c, nm, sizeof nm, &cl, &sf) < 0) return NULL;
        if (nm[0] == '?' || nm[0] == '!') continue;      /* prolog / doctype */
        if (strcmp(nm, "plist") == 0) continue;          /* raiz */
        c = save;                                        /* la etiqueta es el valor */
        break;
    }
    return parse_val(&c);
}
