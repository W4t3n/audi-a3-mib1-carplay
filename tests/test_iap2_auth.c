/* SPDX-License-Identifier: GPL-3.0-or-later
 * mib1-carplay - prueba del flujo de control de CarPlay sobre iAP2 (PC):
 * identificación + autenticación MFi, con un iPhone de mentira que pide el
 * certificado y manda un reto; comprobamos que lo firmamos correctamente. */
#include "iap2_carplay.h"
#include "iap2.h"
#include "mfi_identity.h"
#include "uECC.h"
#include <stdio.h>
#include <string.h>

static int fallos = 0;
#define OK(c, m) do { if (c) printf("  ok   %s\n", m); else { printf("  FALLO %s\n", m); fallos++; } } while (0)

static unsigned g16(const unsigned char *p){return (p[0]<<8)|p[1];}

struct peer {
    unsigned char q[20000]; unsigned qh, qt;
    unsigned char in[20000]; unsigned inn;
    long long clock; unsigned pseq;
    int synced, sent_id_follow, sent_aa0, sent_aa2, sent_aa5;
    unsigned char reto[32];
    unsigned char got_cert[4096]; unsigned got_cert_n;
    unsigned char got_sig[64]; int got_sig_n;
    int saw_1d01;
};

static void enq(struct peer *p, const unsigned char *b, unsigned n){ memcpy(p->q+p->qt,b,n); p->qt+=n; }

/* manda un mensaje de control (id+params) al coche, enmarcado */
static void peer_csm(struct peer *p, unsigned id, const unsigned char *par, unsigned pn)
{
    unsigned char m[4300], f[4400]; unsigned ml, fl;
    ml = iap2_csm_build(id, par, pn, m);
    fl = iap2_link_build(0x40, p->pseq++, 0, IAP2_CONTROL, m, ml, f);
    enq(p, f, fl);
}

static int pw(void *ctx, const unsigned char *d, unsigned n)
{
    struct peer *p = ctx;
    memcpy(p->in + p->inn, d, n); p->inn += n;
    for (;;) {
        unsigned skip = 0, len, control, session, pn, id;
        const unsigned char *csm;
        while (skip+1 < p->inn && !(p->in[skip]==0xff && p->in[skip+1]==0x5a)) {
            if (p->in[skip]==0xff && skip+6<=p->inn && p->in[skip+1]==0x55) { skip+=6; continue; }
            skip++;
        }
        if (skip) { memmove(p->in, p->in+skip, p->inn-skip); p->inn-=skip; }
        if (p->inn < 9) break;
        len = g16(p->in+2);
        if (len < 9 || p->inn < len) break;
        control = p->in[4]; session = p->in[7];
        if (control & 0x80) {                 /* SYN -> SYN del iPhone + StartIdentification */
            static const unsigned char par[19] = {1,4,0xff,0xff,0,0,0,0,0,0,10,0,2,11,2,1,12,1,2};
            unsigned char f[64]; unsigned fl;
            if (!p->synced) {
                p->synced = 1;
                fl = iap2_link_build(0x80, p->pseq++, p->in[5], 0, par, 19, f);
                enq(p, f, fl);
                peer_csm(p, 0x1d00, NULL, 0);
            }
        } else if ((control & 0x40) && session == IAP2_CONTROL && len > 10) {
            csm = p->in + 9;
            if (g16(csm) == 0x4040) {
                id = g16(csm + 4);
                pn = g16(csm + 2) >= 6 ? g16(csm + 2) - 6 : 0;
                if (id == 0x1d01) {           /* identificación -> aceptada + pide certificado */
                    p->saw_1d01 = 1;
                    if (!p->sent_id_follow) {
                        p->sent_id_follow = 1;
                        peer_csm(p, 0x1d02, NULL, 0);
                        peer_csm(p, 0xaa00, NULL, 0);
                    }
                } else if (id == 0xaa01) {     /* certificado -> guardarlo, mandar reto */
                    unsigned l = 0; const unsigned char *cert = iap2_prm_find(csm + 6, pn, 0, &l);
                    if (cert && l <= sizeof p->got_cert) { memcpy(p->got_cert, cert, l); p->got_cert_n = l; }
                    if (!p->sent_aa2) {
                        unsigned char par[40]; unsigned q; int i;
                        p->sent_aa2 = 1;
                        for (i = 0; i < 32; i++) p->reto[i] = (unsigned char)(0xA0 + i);
                        q = iap2_prm(par, 0, 0, p->reto, 32);
                        peer_csm(p, 0xaa02, par, q);
                    }
                } else if (id == 0xaa03) {     /* firma -> guardarla, mandar éxito + CarPlayAvailability */
                    unsigned l = 0; const unsigned char *sig = iap2_prm_find(csm + 6, pn, 0, &l);
                    if (sig && l == 64) { memcpy(p->got_sig, sig, 64); p->got_sig_n = 1; }
                    if (!p->sent_aa5) {
                        unsigned char par[16]; unsigned q;
                        unsigned char avail[8]; unsigned an;
                        p->sent_aa5 = 1;
                        peer_csm(p, 0xaa05, NULL, 0);
                        an = iap2_prm_u8(avail, 0, 0, 1);         /* CarPlay disponible por USB */
                        q = iap2_prm(par, 0, 0, avail, an);
                        peer_csm(p, 0x4300, par, q);
                    }
                }
            }
        }
        memmove(p->in, p->in+len, p->inn-len); p->inn-=len;
    }
    return 0;
}
static int pr(void *ctx, unsigned char *buf, unsigned cap, unsigned ms, unsigned *got)
{
    struct peer *p = ctx; unsigned avail = p->qt - p->qh, k;
    if (!avail) { p->clock += ms; *got = 0; return 0; }
    k = avail < cap ? avail : cap; memcpy(buf, p->q+p->qh, k); p->qh += k; p->clock += 1; *got = k; return 0;
}
static long long pnow(void *ctx){ return ((struct peer*)ctx)->clock; }

/* RNG mínimo solo para uECC_make_key si hiciera falta (no se usa: clave fija) */

int main(void)
{
    static struct peer p;
    mfi_identity id;
    iap2_io io; iap2cp_cfg cfg; iap2cp *c;
    uint8_t priv[32], pub[64];
    int i, r;

    printf("== iap2 CarPlay: identificación + autenticación MFi ==\n");

    /* identidad de prueba: clave P-256 fija (válida) + su pública; certificado de pega */
    for (i = 0; i < 32; i++) priv[i] = (uint8_t)(i + 1);
    OK(uECC_compute_public_key(priv, pub, uECC_secp256r1()) == 1, "clave de prueba P-256");
    memset(&id, 0, sizeof id);
    memcpy(id.key, priv, 32);
    memcpy(id.pub, pub, 64);
    { static const unsigned char cert[] = {0x30, 0x06, 'c','e','r','t','0','1'};
      memcpy(id.cert, cert, sizeof cert); id.cert_len = sizeof cert; }

    memset(&p, 0, sizeof p);
    io.write = pw; io.read = pr; io.now_ms = pnow; io.ctx = &p;
    cfg.nombre = "Audi MMI"; cfg.ncm_interface = 4;
    c = iap2cp_new(&io, &id, &cfg);
    OK(c != NULL, "iap2cp_new");

    r = iap2cp_run(c, 8000);
    OK(r == 0, "iap2cp_run llega a autenticado");
    OK(p.saw_1d01, "el iPhone recibió la identificación (1d01)");
    OK(iap2cp_identified(c), "identificación aceptada (1d02)");
    OK(p.got_cert_n == id.cert_len && memcmp(p.got_cert, id.cert, id.cert_len) == 0,
       "el certificado enviado es el de la identidad");
    OK(p.got_sig_n == 1, "se envió una firma de 64 bytes (aa03)");
    OK(p.got_sig_n && mfi_identity_verify_digest(&id, p.reto, p.got_sig),
       "la firma del reto VERIFICA contra la pública del certificado");
    OK(iap2cp_authenticated(c), "autenticado (aa05)");

    /* un poco más para recibir CarPlayAvailability */
    for (i = 0; i < 6 && !iap2cp_carplay_available(c); i++) iap2cp_poll(c, 300);
    OK(iap2cp_carplay_available(c), "CarPlay disponible (4300)");

    iap2cp_free(c);
    mfi_identity_wipe(&id);
    printf("\n%s (%d fallos)\n", fallos ? "HAY FALLOS" : "TODO OK", fallos);
    return fallos ? 1 : 0;
}
