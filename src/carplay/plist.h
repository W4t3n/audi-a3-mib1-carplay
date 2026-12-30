/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - plist.h
 * Codec minimo de Apple plist en formato XML, sin dependencias externas.
 * Soporta el subconjunto que usa lockdown: dict, array, string, integer,
 * true/false y data (base64). Pensado para compilar tambien en la MMI
 * (solo usa malloc/free/memcpy/memset/strlen/strcmp). */
#ifndef MIB1_PLIST_H
#define MIB1_PLIST_H

#include <stddef.h>

typedef enum {
    PL_DICT, PL_ARRAY, PL_STRING, PL_INTEGER, PL_BOOL, PL_DATA
} pl_type;

typedef struct plist plist;

/* Construccion (cada _set/_append toma posesion del hijo). */
plist *pl_dict(void);
plist *pl_array(void);
plist *pl_string(const char *s);
plist *pl_integer(long long v);
plist *pl_bool(int b);
plist *pl_data(const unsigned char *d, size_t n);

int    pl_dict_set(plist *dict, const char *key, plist *val); /* 0 ok */
int    pl_array_append(plist *arr, plist *val);

/* Consulta (devuelven punteros internos; no liberar). */
pl_type        pl_typeof(const plist *p);
plist         *pl_dict_get(const plist *dict, const char *key);
const char    *pl_as_string(const plist *p);          /* NULL si no es string */
int            pl_as_bool(const plist *p, int def);
long long      pl_as_integer(const plist *p, long long def);
const unsigned char *pl_as_data(const plist *p, size_t *n); /* NULL si no es data */
size_t         pl_array_count(const plist *arr);
plist         *pl_array_get(const plist *arr, size_t i);

/* Serializacion. pl_to_xml devuelve un buffer malloc() terminado en '\0'
 * (el llamante lo libera con free); *len recibe la longitud sin el '\0'. */
char  *pl_to_xml(const plist *p, size_t *len);
/* pl_parse_xml devuelve NULL si el XML no es valido. */
plist *pl_parse_xml(const char *xml, size_t len);

void   pl_free(plist *p);

#endif
