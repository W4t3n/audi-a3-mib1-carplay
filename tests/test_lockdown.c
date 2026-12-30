/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - pruebas de plist + lockdown (PC, sin coche ni iPhone). */
#include "plist.h"
#include "lockdown.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fallos = 0;
#define OK(cond, msg) do { \
    if (cond) { printf("  ok   %s\n", msg); } \
    else      { printf("  FALLO %s\n", msg); fallos++; } } while (0)

static int tiene(const char *hay, const char *needle)
{ return hay && strstr(hay, needle) != NULL; }

int main(void)
{
    printf("== plist ==\n");

    /* 1. round-trip de un dict con varios tipos */
    {
        plist *d = pl_dict();
        plist *back; char *xml; size_t n;
        pl_dict_set(d, "Request", pl_string("GetValue"));
        pl_dict_set(d, "Key", pl_string("ProductVersion"));
        pl_dict_set(d, "Enable", pl_bool(1));
        pl_dict_set(d, "Num", pl_integer(-42));
        xml = pl_to_xml(d, &n);
        OK(xml && n == strlen(xml), "pl_to_xml length consistente");
        OK(tiene(xml, "<key>Request</key>"), "clave Request serializada");
        OK(tiene(xml, "<string>ProductVersion</string>"), "valor string serializado");
        OK(tiene(xml, "<true/>"), "bool true serializado");
        OK(tiene(xml, "<integer>-42</integer>"), "entero negativo serializado");
        back = pl_parse_xml(xml, n);
        OK(back != NULL, "re-parse del XML");
        OK(tiene(pl_as_string(pl_dict_get(back, "Request")), "GetValue"), "Request re-leido");
        OK(strcmp(pl_as_string(pl_dict_get(back, "Key")), "ProductVersion") == 0, "Key re-leido");
        OK(pl_as_bool(pl_dict_get(back, "Enable"), 0) == 1, "bool re-leido");
        OK(pl_as_integer(pl_dict_get(back, "Num"), 0) == -42, "entero re-leido");
        free(xml); pl_free(d); pl_free(back);
    }

    /* 2. escape de caracteres */
    {
        plist *s = pl_string("a < b & c > d");
        plist *back; char *xml; size_t n;
        xml = pl_to_xml(s, &n);
        OK(tiene(xml, "a &lt; b &amp; c &gt; d"), "escape <, &, >");
        back = pl_parse_xml(xml, n);
        OK(strcmp(pl_as_string(back), "a < b & c > d") == 0, "unescape al re-parsear");
        free(xml); pl_free(s); pl_free(back);
    }

    /* 3. data / base64 round-trip (incluye bytes nulos y longitudes 1,2,3) */
    {
        int i, ok = 1;
        for (i = 1; i <= 3; i++) {
            unsigned char in[3] = { 0x00, 0xff, 0x41 };
            plist *d = pl_data(in, (size_t)i);
            char *xml; size_t n, dn; const unsigned char *out; plist *back;
            xml = pl_to_xml(d, &n);
            back = pl_parse_xml(xml, n);
            out = pl_as_data(back, &dn);
            if (!(out && dn == (size_t)i && memcmp(out, in, (size_t)i) == 0)) ok = 0;
            free(xml); pl_free(d); pl_free(back);
        }
        OK(ok, "data base64 round-trip (1,2,3 bytes con 0x00)");
    }

    /* 4. array y dict anidado */
    {
        plist *root = pl_dict();
        plist *arr = pl_array();
        plist *sub = pl_dict();
        plist *back, *barr; char *xml; size_t n;
        pl_array_append(arr, pl_string("uno"));
        pl_array_append(arr, pl_integer(2));
        pl_dict_set(sub, "x", pl_bool(0));
        pl_dict_set(root, "lista", arr);
        pl_dict_set(root, "sub", sub);
        xml = pl_to_xml(root, &n);
        back = pl_parse_xml(xml, n);
        barr = pl_dict_get(back, "lista");
        OK(pl_array_count(barr) == 2, "array con 2 elementos");
        OK(strcmp(pl_as_string(pl_array_get(barr, 0)), "uno") == 0, "array[0] string");
        OK(pl_as_integer(pl_array_get(barr, 1), 0) == 2, "array[1] entero");
        OK(pl_as_bool(pl_dict_get(pl_dict_get(back, "sub"), "x"), 1) == 0, "dict anidado");
        free(xml); pl_free(root); pl_free(back);
    }

    printf("== lockdown ==\n");

    /* 5. QueryType: construir, enmarcar, desenmarcar */
    {
        plist *q = ld_query_type(NULL);
        size_t n = 0, consumed = 0;
        unsigned char *frame = ld_encode(q, &n);
        plist *back;
        size_t payload;
        OK(frame != NULL && n > 4, "ld_encode produce marco");
        payload = ((size_t)frame[0]<<24)|((size_t)frame[1]<<16)|((size_t)frame[2]<<8)|frame[3];
        OK(payload == n - 4, "prefijo BE32 = longitud del payload");
        back = ld_decode(frame, n, &consumed);
        OK(back != NULL && consumed == n, "ld_decode consume el marco entero");
        OK(tiene(ld_request(back), "QueryType"), "Request=QueryType");
        OK(tiene(pl_as_string(pl_dict_get(back, "Label")), "mib1-carplay"), "Label por defecto");
        free(frame); pl_free(q); pl_free(back);
    }

    /* 6. ld_decode con marco incompleto -> NULL y consumed 0 */
    {
        plist *q = ld_query_type(NULL);
        size_t n = 0, consumed = 99;
        unsigned char *frame = ld_encode(q, &n);
        plist *back = ld_decode(frame, 4 + 2, &consumed);   /* solo 2 bytes de payload */
        OK(back == NULL && consumed == 0, "marco incompleto: espera mas datos");
        free(frame); pl_free(q);
    }

    /* 7. GetValue con dominio y clave */
    {
        plist *g = ld_get_value("cli", "com.apple.disk_usage", "AmountDataAvailable");
        char *xml; size_t n;
        xml = pl_to_xml(g, &n);
        OK(tiene(xml, "<key>Domain</key>") && tiene(xml, "com.apple.disk_usage"), "GetValue Domain");
        OK(tiene(xml, "<key>Key</key>") && tiene(xml, "AmountDataAvailable"), "GetValue Key");
        free(xml); pl_free(g);
    }

    /* 8. respuesta StartSession simulada del iPhone */
    {
        const char *resp =
            "<?xml version=\"1.0\"?>"
            "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"x\">"
            "<plist version=\"1.0\"><dict>"
            "<key>Request</key><string>StartSession</string>"
            "<key>SessionID</key><string>0x1234</string>"
            "<key>EnableSessionSSL</key><true/>"
            "</dict></plist>";
        plist *p = pl_parse_xml(resp, strlen(resp));
        OK(p != NULL, "parse de respuesta real-ish");
        OK(ld_error(p) == NULL, "sin Error");
        OK(tiene(ld_request(p), "StartSession"), "Request=StartSession");
        OK(tiene(pl_as_string(pl_dict_get(p, "SessionID")), "0x1234"), "SessionID leido");
        OK(pl_as_bool(pl_dict_get(p, "EnableSessionSSL"), 0) == 1, "EnableSessionSSL=true");
        pl_free(p);
    }

    /* 9. respuesta de error */
    {
        const char *resp =
            "<plist version=\"1.0\"><dict>"
            "<key>Error</key><string>InvalidHostID</string>"
            "</dict></plist>";
        plist *p = pl_parse_xml(resp, strlen(resp));
        OK(tiene(ld_error(p), "InvalidHostID"), "ld_error devuelve el mensaje");
        pl_free(p);
    }

    /* 10. Pair incluye PairRecord con certificados en data */
    {
        unsigned char c1[4] = {1,2,3,4}, c2[2] = {9,8}, c3[1] = {7};
        plist *pr = ld_pair("cli", "HID-UUID", "BUID-UUID", c1, 4, c2, 2, c3, 1);
        char *xml; size_t n; plist *rec;
        xml = pl_to_xml(pr, &n);
        OK(tiene(xml, "<key>PairRecord</key>"), "Pair tiene PairRecord");
        OK(tiene(xml, "<key>DeviceCertificate</key>"), "PairRecord tiene DeviceCertificate");
        rec = pl_dict_get(pr, "PairRecord");
        OK(tiene(pl_as_string(pl_dict_get(rec, "HostID")), "HID-UUID"), "HostID en PairRecord");
        free(xml); pl_free(pr);
    }

    printf("\n%s (%d fallos)\n", fallos ? "HAY FALLOS" : "TODO OK", fallos);
    return fallos ? 1 : 0;
}
