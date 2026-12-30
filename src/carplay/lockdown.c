/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - lockdown.c  (ver lockdown.h) */
#include "lockdown.h"

#ifdef MIB1_MMI
#include "mini_libc.h"
#else
#include <stdlib.h>
#include <string.h>
#endif

#define LABEL_DEF "mib1-carplay"

static plist *base_req(const char *label, const char *request)
{
    plist *d = pl_dict();
    if (!d) return NULL;
    if (pl_dict_set(d, "Label", pl_string(label ? label : LABEL_DEF)) != 0 ||
        pl_dict_set(d, "Request", pl_string(request)) != 0) {
        pl_free(d); return NULL;
    }
    return d;
}

plist *ld_query_type(const char *label)
{
    return base_req(label, "QueryType");
}

plist *ld_get_value(const char *label, const char *domain, const char *key)
{
    plist *d = base_req(label, "GetValue");
    if (!d) return NULL;
    if (domain && pl_dict_set(d, "Domain", pl_string(domain)) != 0) { pl_free(d); return NULL; }
    if (key && pl_dict_set(d, "Key", pl_string(key)) != 0) { pl_free(d); return NULL; }
    return d;
}

plist *ld_start_session(const char *label, const char *host_id, const char *system_buid)
{
    plist *d = base_req(label, "StartSession");
    if (!d) return NULL;
    if (pl_dict_set(d, "HostID", pl_string(host_id ? host_id : "")) != 0 ||
        pl_dict_set(d, "SystemBUID", pl_string(system_buid ? system_buid : "")) != 0) {
        pl_free(d); return NULL;
    }
    return d;
}

plist *ld_pair(const char *label, const char *host_id, const char *system_buid,
               const unsigned char *device_cert, size_t device_cert_n,
               const unsigned char *host_cert, size_t host_cert_n,
               const unsigned char *root_cert, size_t root_cert_n)
{
    plist *d = base_req(label, "Pair");
    plist *rec, *opts;
    if (!d) return NULL;
    rec = pl_dict();
    if (!rec) { pl_free(d); return NULL; }
    if (pl_dict_set(rec, "HostID", pl_string(host_id ? host_id : "")) != 0 ||
        pl_dict_set(rec, "SystemBUID", pl_string(system_buid ? system_buid : "")) != 0 ||
        pl_dict_set(rec, "DeviceCertificate", pl_data(device_cert, device_cert_n)) != 0 ||
        pl_dict_set(rec, "HostCertificate", pl_data(host_cert, host_cert_n)) != 0 ||
        pl_dict_set(rec, "RootCertificate", pl_data(root_cert, root_cert_n)) != 0) {
        pl_free(rec); pl_free(d); return NULL;
    }
    if (pl_dict_set(d, "PairRecord", rec) != 0) { pl_free(d); return NULL; }
    opts = pl_dict();
    if (opts) {
        pl_dict_set(opts, "ExtendedPairingErrors", pl_bool(1));
        pl_dict_set(d, "PairingOptions", opts);
    }
    if (pl_dict_set(d, "ProtocolVersion", pl_string("2")) != 0) { pl_free(d); return NULL; }
    return d;
}

unsigned char *ld_encode(const plist *msg, size_t *out_n)
{
    size_t xn = 0;
    char *xml = pl_to_xml(msg, &xn);
    unsigned char *buf;
    if (!xml) return NULL;
    buf = (unsigned char *)malloc(4 + xn);
    if (!buf) { free(xml); return NULL; }
    buf[0] = (unsigned char)((xn >> 24) & 0xff);
    buf[1] = (unsigned char)((xn >> 16) & 0xff);
    buf[2] = (unsigned char)((xn >> 8) & 0xff);
    buf[3] = (unsigned char)(xn & 0xff);
    memcpy(buf + 4, xml, xn);
    free(xml);
    if (out_n) *out_n = 4 + xn;
    return buf;
}

plist *ld_decode(const unsigned char *buf, size_t len, size_t *consumed)
{
    size_t n;
    plist *p;
    if (consumed) *consumed = 0;
    if (len < 4) return NULL;
    n = ((size_t)buf[0] << 24) | ((size_t)buf[1] << 16) |
        ((size_t)buf[2] << 8) | (size_t)buf[3];
    if (len < 4 + n) return NULL;            /* mensaje incompleto */
    p = pl_parse_xml((const char *)(buf + 4), n);
    if (!p) return NULL;
    if (consumed) *consumed = 4 + n;
    return p;
}

const char *ld_error(const plist *resp)
{
    return pl_as_string(pl_dict_get(resp, "Error"));
}

const char *ld_request(const plist *resp)
{
    return pl_as_string(pl_dict_get(resp, "Request"));
}
